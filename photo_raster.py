"""Generate a raster preview or a pixel-window PNG for Qt."""

import json
import sys
import warnings
from pathlib import Path

import cv2
import numpy as np
import rasterio
from rasterio.enums import ColorInterp, Resampling
from rasterio.errors import NotGeoreferencedWarning
from rasterio.windows import Window


def crs_name(crs):
    if not crs:
        return ""
    epsg = crs.to_epsg()
    if epsg is not None:
        return f"EPSG:{epsg}"
    return crs.to_wkt().split('"', 2)[1]


def write_png(src, path, window, width, height):
    colors = src.colorinterp
    bgr = (ColorInterp.blue, ColorInterp.green, ColorInterp.red)
    if all(c in colors for c in bgr):
        bands = [colors.index(c) + 1 for c in bgr]
    else:
        bands = [3, 2, 1] if src.count >= 3 else [1]

    data = src.read(bands, window=window, out_shape=(len(bands), height, width),
                    resampling=Resampling.bilinear)
    image = data[0] if len(bands) == 1 else np.moveaxis(data, 0, -1)
    # Use the same intensity scale for the preview and every tile.
    if image.dtype in (np.uint16, np.int16):
        offset = -int(np.iinfo(image.dtype).min)
        image = cv2.convertScaleAbs(image, alpha=1 / 257, beta=offset / 257)
    elif image.dtype != np.uint8:
        raise ValueError(f"Unsupported raster type: {image.dtype}")

    ok, png = cv2.imencode('.png', image)
    if not ok:
        raise RuntimeError('PNG encoding failed')
    Path(path).write_bytes(png.tobytes())


def main(args):
    match args:
        case ['info', source, output]:
            window = None
        case ['tile', source, output, *values] if len(values) == 6:
            x, y, w, h, width, height = map(int, values)
            if min(x, y) < 0 or min(w, h, width, height) <= 0:
                raise ValueError('Invalid window or output dimensions')
            window = Window(x, y, w, h)
        case _:
            raise ValueError('Usage: photo_raster.py info source preview.png\n'
                             '       photo_raster.py tile source tile.png x y w h outW outH')

    # GDAL reads world files and keeps the stored JPEG pixel orientation by default.
    with warnings.catch_warnings(record=True) as notices:
        warnings.simplefilter('always', NotGeoreferencedWarning)
        src = rasterio.open(source)
    with src:
        if window is None:
            scale = min(1, 3072 / max(src.width, src.height))
            width = max(1, round(src.width * scale))
            height = max(1, round(src.height * scale))
        elif x + w > src.width or y + h > src.height:
            raise ValueError('Window outside raster')

        write_png(src, output, window, width, height)
        if window is None:
            missing = any(issubclass(n.category, NotGeoreferencedWarning) for n in notices)
            info = dict(metric=bool(src.crs and src.crs.is_projected and src.crs.linear_units_factor[1] == 1),
                        width=src.width, height=src.height, crs=crs_name(src.crs),
                        transform=[] if missing else list(src.transform)[:6])
            sys.stdout.buffer.write(json.dumps(info, ensure_ascii=False).encode('utf-8'))


if __name__ == '__main__':
    try:
        main(sys.argv[1:])
    except Exception as error:
        print(error, file=sys.stderr)
        sys.exit(1)
