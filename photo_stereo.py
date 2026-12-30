"""Intersect original-image pixel pairs in a CC BlocksExchange ECEF block."""

import json
import sys
import xml.etree.ElementTree as ET
from dataclasses import dataclass
from pathlib import Path

import cv2
import numpy as np
from PIL import Image
from scipy.optimize import least_squares


@dataclass
class Camera:
    center: np.ndarray
    rotation: np.ndarray
    K: np.ndarray
    dist: np.ndarray
    size: tuple

    def ray(self, uv):
        if not ((uv >= 0).all() and (uv < self.size).all()):
            raise ValueError('pixel outside original image')
        xy = cv2.undistortPoints(uv.reshape(1, 1, 2), self.K, self.dist).ravel()
        direction = self.rotation.T @ np.r_[xy, 1.0]
        return direction / np.linalg.norm(direction)

    def project(self, delta):
        q = self.rotation @ delta
        if q[2] <= 0:
            raise ValueError('intersection behind camera')
        zero = np.zeros(3)
        return cv2.projectPoints(q, zero, zero, self.K, self.dist)[0].ravel()


def camera(root, path):
    name = Path(path).name.casefold()
    matches = [(b, g, p) for b in root.findall('Block')
               for g in b.findall('Photogroups/Photogroup') for p in g.findall('Photo')
               if Path(p.findtext('ImagePath', '')).name.casefold() == name]
    if len(matches) != 1:
        raise ValueError(f'{name}: expected one camera, found {len(matches)}')
    block, group, photo = matches[0]
    definitions = [s.findtext('Definition', '').strip().upper()
                   for s in root.findall('SpatialReferenceSystems/SRS')
                   if s.findtext('Id') == block.findtext('SRSId')]
    if definitions != ['EPSG:4978']:
        raise ValueError(f'{name}: camera block must use EPSG:4978')
    if photo.findtext('Component') == '0' or photo.find('Pose/Center') is None:
        raise ValueError(f'{name}: no adjusted camera pose')
    if (group.findtext('CameraModelType') != 'Perspective' or
            group.findtext('CameraOrientation') != 'XRightYDown' or
            float(group.findtext('AspectRatio', '1')) != 1 or float(group.findtext('Skew', '0')) != 0):
        raise ValueError(f'{name}: unsupported CC camera model or orientation')
    size = tuple(int(group.findtext('ImageDimensions/' + k)) for k in ('Width', 'Height'))
    with Image.open(path) as image:
        if image.size != size:
            raise ValueError(f'{name}: image size {image.size}, expected original {size}')

    # CC analyze_marks.py convention: P1/P2 are reversed relative to OpenCV.
    f = float(group.findtext('FocalLength')) / float(group.findtext('SensorSize')) * size[0]
    # Shift the CC principal point to the input's upper-left pixel center (0.5, 0.5).
    u, v = (float(group.findtext('PrincipalPoint/' + k)) + 0.5 for k in 'xy')
    K = np.array([[f, 0, u], [0, f, v], [0, 0, 1]])
    dist = np.array([float(group.findtext('Distortion/' + k, '0'))
                     for k in ('K1', 'K2', 'P2', 'P1', 'K3')])
    C = np.array([float(photo.findtext('Pose/Center/' + k)) for k in 'xyz'])
    R = np.array([[float(photo.findtext(f'Pose/Rotation/M_{i}{j}')) for j in range(3)]
                  for i in range(3)])
    return Camera(C, R, K, dist, size)


def intersect(a, b, point):
    uv, vw = np.array([point[k] for k in ('ax', 'ay', 'bx', 'by')], dtype=float).reshape(2, 2)
    da, db = a.ray(uv), b.ray(vw)
    sine = np.linalg.norm(np.cross(da, db))
    if sine <= max(1 / a.K[0, 0], 1 / b.K[0, 0]):
        raise ValueError('degenerate parallax: rays within one pixel of parallel')
    # Solve relative to A to avoid differencing large ECEF coordinates during fitting.
    baseline = b.center - a.center
    ta, tb = np.linalg.lstsq(np.column_stack((da, -db)), baseline, rcond=None)[0]
    if min(ta, tb) <= 0:
        raise ValueError('degenerate parallax: no forward intersection')
    midpoint = (ta * da + baseline + tb * db) / 2

    def residual(delta):
        return np.concatenate((a.project(delta) - uv, b.project(delta - baseline) - vw))

    fit = least_squares(residual, midpoint)
    if not fit.success:
        raise ValueError('reprojection fit did not converge')
    x, y, z = a.center + fit.x
    return dict(x=x, y=y, z=z, reproj=np.sqrt(fit.cost),
                angle=np.degrees(np.arctan2(sine, da @ db)))


def main(args):
    if len(args) != 4:
        raise ValueError('Usage: python photo_stereo.py block.xml imageA imageB points.json')
    xml, left, right, source = args
    root = ET.parse(xml).getroot()
    a, b = camera(root, left), camera(root, right)
    if np.linalg.norm(a.center - b.center) < 1e-6:
        raise ValueError('degenerate parallax: coincident camera centers')
    with open(source, encoding='utf-8-sig') as stream:
        points = json.load(stream)
    if not isinstance(points, list):
        raise ValueError('expected a JSON array of point pairs')
    results = []
    for i, point in enumerate(points, 1):
        try:
            results.append(intersect(a, b, point))
        except (KeyError, TypeError, ValueError) as error:
            raise ValueError(f'point {i}: {error}') from error
    print(json.dumps(results, allow_nan=False))


if __name__ == '__main__':
    try:
        main(sys.argv[1:])
    except Exception as error:
        print(f'photo_stereo: {error}', file=sys.stderr)
        sys.exit(1)
