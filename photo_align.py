"""Match raster photos or warp A onto B's pixel grid."""

import json
import os
import shutil
import sys
import tempfile
import warnings
from pathlib import Path

import cv2
import numpy as np
import rasterio
from rasterio.enums import ColorInterp, Resampling
from rasterio.errors import NotGeoreferencedWarning


def features(path):
    with rasterio.open(path) as src:
        scale = min(1, 2048 / max(src.shape))
        h, w = [max(1, round(n * scale)) for n in src.shape]
        bands = [1, 2, 3] if src.count >= 3 else [1]
        data = src.read(bands, out_shape=(len(bands), h, w),
                        resampling=Resampling.bilinear, out_dtype='float32')
        gray = data.mean(axis=0)
        mask = src.dataset_mask(out_shape=(h, w))
        gray = cv2.normalize(gray, None, 0, 255, cv2.NORM_MINMAX, cv2.CV_8U, mask)
        keys, desc = cv2.SIFT_create(nfeatures=5000).detectAndCompute(gray, mask)
        if len(keys) < 4:
            raise ValueError(f'Not enough SIFT features in {path}')
        return np.array([k.pt for k in keys]), desc, (src.width / w, src.height / h)


def ratio_matches(a, b):
    pairs = cv2.BFMatcher().knnMatch(a, b, k=2)
    return {m.queryIdx: m.trainIdx for m, n in pairs if m.distance < 0.75 * n.distance}


def match_images(a, b):
    pa, da, scale_a = features(a)
    pb, db, scale_b = features(b)
    reverse = ratio_matches(db, da)
    pairs = [(i, j) for i, j in ratio_matches(da, db).items() if reverse.get(j) == i]
    if len(pairs) < 4:
        raise ValueError('Fewer than four mutual SIFT matches')
    i, j = np.array(pairs).T
    p, q = pa[i], pb[j]
    model, mask = cv2.findHomography(p, q, cv2.RANSAC, 3.0)
    if model is None:
        raise ValueError('RANSAC could not fit a homography')
    keep = mask.ravel().astype(bool)
    p, q = p[keep], q[keep]
    # Start near the overlap center, then maximize spacing in both images.
    i = np.argmin(np.linalg.norm(p - p.mean(axis=0), axis=1))
    distance = np.full(len(p), np.inf)
    points = []
    while len(points) < 24 and distance[i] >= 4:
        ax, ay = (p[i] + 0.5) * scale_a
        bx, by = (q[i] + 0.5) * scale_b
        points.append(dict(ax=ax, ay=ay, bx=bx, by=by, check=False))
        for xy in (p, q):
            distance = np.minimum(distance, np.linalg.norm(xy - xy[i], axis=1))
        i = distance.argmax()
    if len(points) < 4:
        raise ValueError('Too few distinct RANSAC inliers')
    return points


TILE = 512


def warp_tile(src, dst, win, inv):
    # Inverse map B pixel centers in edge coordinates, including perspective.
    y, x = np.ogrid[win.row_off:win.row_off + win.height, win.col_off:win.col_off + win.width]
    x, y = x + 0.5, y + 0.5
    u, v, z = (a * x + b * y + c for a, b, c in inv)
    with np.errstate(divide='ignore', invalid='ignore'):
        u /= z
        v /= z
    inside = (u >= 0) & (u < src.width) & (v >= 0) & (v < src.height)
    alpha = ColorInterp.alpha in src.colorinterp
    if not inside.any():
        if not alpha:
            dst.write_mask(np.zeros(inside.shape, np.uint8), window=win)
        return

    # Include the bilinear halo. Split again if perspective spans too much of A.
    left = max(0, int(u[inside].min()) - 1)
    top = max(0, int(v[inside].min()) - 1)
    right = min(src.width, int(u[inside].max()) + 2)
    bottom = min(src.height, int(v[inside].max()) + 2)
    if max(right - left, bottom - top) > 2048:
        axis = int(win.width >= win.height)
        for part in rasterio.windows.subdivide(win, win.height if axis else win.height // 2,
                                               win.width // 2 if axis else win.width):
            warp_tile(src, dst, part, inv)
        return

    window = rasterio.windows.Window(left, top, right - left, bottom - top)
    mx = np.where(inside, u - left - 0.5, -2).astype('float32')
    my = np.where(inside, v - top - 0.5, -2).astype('float32')
    weights = src.dataset_mask(window=window).astype('float32') / 255
    nearest = ColorInterp.palette in src.colorinterp
    mode = cv2.INTER_NEAREST if nearest else cv2.INTER_LINEAR
    total = cv2.remap(weights, mx, my, mode)
    if not alpha:
        dst.write_mask(cv2.remap(weights, mx, my, cv2.INTER_NEAREST) > 0, window=win)
    for band, color in zip(src.indexes, src.colorinterp):
        data = src.read(band, window=window, out_dtype='float32')
        if color != ColorInterp.alpha:
            # Normalize by valid coverage so NoData (including NaN) cannot bleed in.
            data[weights == 0] = 0
            data *= weights
        out = cv2.remap(data, mx, my, mode)
        if color != ColorInterp.alpha:
            np.divide(out, total, out=out, where=total > 0)
        if np.issubdtype(dst.dtypes[0], np.integer):
            np.rint(out, out=out)
        dst.write(out, band, window=win)


def warp(a, b, output, matrix):
    target = Path(output)
    for source in (Path(a), Path(b)):
        if target.resolve() == source.resolve() or (target.exists() and target.samefile(source)):
            raise ValueError('Output must not overwrite either input')
    values = json.loads(matrix)
    if not isinstance(values, list) or len(values) != 9 or not all(type(v) in (int, float) for v in values):
        raise ValueError('Expected a JSON array of nine numbers')
    H = np.array(values, dtype=float).reshape(3, 3)
    if not np.isfinite(H).all() or np.linalg.matrix_rank(H) < 3:
        raise ValueError('Homography must be finite and invertible')
    inv = np.linalg.inv(H)

    with rasterio.open(a) as src, rasterio.open(b) as ref:
        # Budget full padded tiles plus one mask byte/pixel, even for sparse output.
        rows, cols = [(n + TILE - 1) // TILE for n in ref.shape]
        budget = rows * cols * TILE**2 * (src.count * np.dtype(src.dtypes[0]).itemsize + 1)
        if budget > 8 * 1024**3:
            raise ValueError('Estimated output exceeds 8 GiB (including tiles and mask)')
        if shutil.disk_usage(target.parent).free < budget + 256 * 1024**2:
            raise OSError('Insufficient disk space for output plus 256 MiB reserve')
        with tempfile.TemporaryDirectory(dir=target.parent) as folder:
            tmp = Path(folder) / 'warp.tif'
            with rasterio.open(tmp, 'w', driver='GTiff', width=ref.width, height=ref.height,
                               transform=ref.transform, crs=ref.crs, count=src.count,
                               dtype=src.dtypes[0], tiled=True, blockxsize=TILE, blockysize=TILE,
                               BIGTIFF='IF_SAFER', SPARSE_OK=True) as dst:
                dst.colorinterp = src.colorinterp
                if ColorInterp.palette in src.colorinterp:
                    dst.write_colormap(1, src.colormap(1))
                for _, win in dst.block_windows(1):
                    warp_tile(src, dst, win, inv)
            os.replace(tmp, target)


def main(args):
    match args:
        case ['match', a, b]:
            print(json.dumps(match_images(a, b), allow_nan=False))
        case ['warp', a, b, output, matrix]:
            warp(a, b, output, matrix)
        case _:
            raise ValueError('Usage: photo_align.py match A B | warp A B out.tif "[h00,...,h22]"')


if __name__ == '__main__':
    warnings.simplefilter('ignore', NotGeoreferencedWarning)
    try:
        with rasterio.Env(GDAL_TIFF_INTERNAL_MASK=True, GDAL_CACHEMAX=64 * 1024**2):
            main(sys.argv[1:])
    except Exception as error:
        sys.exit(f'photo_align: {error}')
