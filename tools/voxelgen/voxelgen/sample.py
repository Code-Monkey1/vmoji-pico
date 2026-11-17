"""Turn a scene into voxels by sampling it where the LEDs really are.

A *field* is any function ``field(points, t) -> values`` where ``points`` has
shape (..., 3) in scene space (see geometry.py) and ``t`` is the time in
seconds. It returns, for every point, either a bool (inside / outside) or a
float in [0, 1] (how much light there should be). Each voxel is sampled at
several points spread over what its LED really lights (the swept arc, the dot
size), and it is lit when the average reaches ``threshold``.

That one rule covers the subtle parts of this display: the two halves of the
matrix, the per-column timing inside a slice, and thin features that fall
between voxel centres.
"""

from __future__ import annotations

from collections.abc import Callable
from dataclasses import dataclass

import numpy as np

from .geometry import DisplayGeometry

Field = Callable[[np.ndarray, float], np.ndarray]


@dataclass(frozen=True)
class Quality:
    """Sub-samples per voxel along the arc, across the dot, and up the dot."""

    n_arc: int = 3
    n_radial: int = 2
    n_height: int = 2

    @property
    def count(self) -> int:
        return self.n_arc * self.n_radial * self.n_height


DRAFT = Quality(1, 1, 1)
NORMAL = Quality()
FINE = Quality(5, 3, 3)


class Sampler:
    """Caches the sample positions for one geometry and quality."""

    def __init__(self, geometry: DisplayGeometry, quality: Quality = NORMAL):
        self.geometry = geometry
        self.quality = quality
        self.points = geometry.led_positions(quality.n_arc, quality.n_radial,
                                             quality.n_height)

    def coverage(self, field: Field, t: float = 0.0) -> np.ndarray:
        """Average field value per voxel, float array (slices, cols, rows)."""
        values = np.asarray(field(self.points, t), dtype=float)
        if values.shape != self.points.shape[:-1]:
            raise ValueError(
                f"field returned shape {values.shape}, expected {self.points.shape[:-1]}")
        return values.mean(axis=-1)

    def frame(self, field: Field, t: float = 0.0, threshold: float = 0.5) -> np.ndarray:
        """Bool frame (slices, cols, rows): voxels whose coverage reaches threshold."""
        return self.coverage(field, t) >= threshold


def cylindrical(points: np.ndarray) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """(r, phi, z) of scene points; phi in [0, 2*pi), counter-clockwise from +x."""
    x, y, z = points[..., 0], points[..., 1], points[..., 2]
    return np.hypot(x, y), np.mod(np.arctan2(y, x), 2.0 * np.pi), z


def voxel_cylindrical(geometry: DisplayGeometry) -> tuple[np.ndarray, np.ndarray,
                                                          np.ndarray]:
    """(r, phi, z) of every voxel centre, each of shape (slices, cols, rows)."""
    return cylindrical(geometry.voxel_centres())
