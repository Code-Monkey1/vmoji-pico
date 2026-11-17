"""Signed distance functions: the building blocks of procedural scenes.

Every function takes points of shape (..., 3) in scene space and returns the
signed distance to a surface (negative inside). Turn a distance into a field
with ``solid`` (inside) or ``surface`` (a skin of some thickness), then sample
it with voxelgen.sample.

Sizes to keep in mind: the display is a cylinder of radius 1 and height 2, and
one LED pitch is 0.25. Anything thinner than about half a pitch disappears
between voxels; lines read well at a radius of 0.12 to 0.15.
"""

from __future__ import annotations

import numpy as np


def solid(d: np.ndarray) -> np.ndarray:
    return d <= 0.0


def surface(d: np.ndarray, thickness: float = 0.25) -> np.ndarray:
    return np.abs(d) <= thickness / 2.0


# -- primitives ------------------------------------------------------------------


def sphere(p: np.ndarray, radius: float, centre=(0.0, 0.0, 0.0)) -> np.ndarray:
    return np.linalg.norm(p - np.asarray(centre, dtype=float), axis=-1) - radius


def box(p: np.ndarray, half: tuple[float, float, float]) -> np.ndarray:
    q = np.abs(p) - np.asarray(half, dtype=float)
    outside = np.linalg.norm(np.maximum(q, 0.0), axis=-1)
    inside = np.minimum(np.max(q, axis=-1), 0.0)
    return outside + inside


def torus(p: np.ndarray, major: float, minor: float) -> np.ndarray:
    """Torus around the z axis."""
    ring = np.hypot(p[..., 0], p[..., 1]) - major
    return np.hypot(ring, p[..., 2]) - minor


def cylinder(p: np.ndarray, radius: float, half_height: float) -> np.ndarray:
    """Capped cylinder around the z axis."""
    d = np.stack([np.hypot(p[..., 0], p[..., 1]) - radius,
                  np.abs(p[..., 2]) - half_height], axis=-1)
    return np.minimum(np.max(d, axis=-1), 0.0) + np.linalg.norm(np.maximum(d, 0.0), axis=-1)


def segment(p: np.ndarray, a, b, radius: float) -> np.ndarray:
    """Capsule around the segment a-b."""
    a = np.asarray(a, dtype=float)
    b = np.asarray(b, dtype=float)
    ab = b - a
    h = np.clip(((p - a) @ ab) / max(float(ab @ ab), 1e-12), 0.0, 1.0)
    return np.linalg.norm(p - a - h[..., None] * ab, axis=-1) - radius


def segments(p: np.ndarray, starts: np.ndarray, ends: np.ndarray, radius: float) -> np.ndarray:
    """Union of capsules; starts and ends have shape (n, 3)."""
    d = np.full(p.shape[:-1], np.inf)
    for a, b in zip(starts, ends, strict=True):
        d = np.minimum(d, segment(p, a, b, radius))
    return d


def heart(p: np.ndarray, size: float = 1.0) -> np.ndarray:
    """The classic heart surface (Taubin), facing +x/-x, pointy end down.

    Not a true distance: the implicit function is scaled so that its zero set
    is right, which is all ``solid`` needs. Size 1 is about 1.2 wide.
    """
    q = p / size
    # Heart in the y-z plane, thin along x.
    x, y, z = q[..., 1], q[..., 0], q[..., 2] + 0.1
    a = x * x + 2.25 * y * y + z * z - 1.0
    return a * a * a - x * x * z ** 3 - 0.1125 * y * y * z ** 3


# -- operations -----------------------------------------------------------------


def union(*ds: np.ndarray) -> np.ndarray:
    return np.minimum.reduce(ds)


def intersect(*ds: np.ndarray) -> np.ndarray:
    return np.maximum.reduce(ds)


def subtract(d: np.ndarray, cut: np.ndarray) -> np.ndarray:
    return np.maximum(d, -cut)


def smooth_union(a: np.ndarray, b: np.ndarray, k: float = 0.2) -> np.ndarray:
    h = np.clip(0.5 + 0.5 * (b - a) / k, 0.0, 1.0)
    return b * (1 - h) + a * h - k * h * (1 - h)


# -- transforms (apply the inverse to the points) ----------------------------------


def rot_x(a: float) -> np.ndarray:
    c, s = np.cos(a), np.sin(a)
    return np.array([[1, 0, 0], [0, c, -s], [0, s, c]])


def rot_y(a: float) -> np.ndarray:
    c, s = np.cos(a), np.sin(a)
    return np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]])


def rot_z(a: float) -> np.ndarray:
    c, s = np.cos(a), np.sin(a)
    return np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]])


def rotate(p: np.ndarray, matrix: np.ndarray) -> np.ndarray:
    """Points in the frame of an object rotated by ``matrix``."""
    return p @ np.asarray(matrix)  # p @ R == (R^T p^T)^T, the inverse rotation


def translate(p: np.ndarray, offset) -> np.ndarray:
    """Points in the frame of an object moved by ``offset``."""
    return p - np.asarray(offset, dtype=float)
