"""Reusable scene builders: pictures wrapped around the cylinder or shown on
a turning card, and the glue that turns a field into an Animation.

Two ways to show a flat picture (text, a sprite) on this display:

* ``wrap``: on the outer surface of the cylinder, like a shop-window marquee.
  Left to right in the picture is counter-clockwise seen from above, which
  reads left to right for someone standing outside.
* ``card``: on a vertical plane through the axis, the matrix's own shape (8
  columns across the diameter, 8 rows). It is crisp because each column of the
  picture is one column of LEDs, but only lit while the rotor passes the card's
  angle, so turn it (``angle`` over time) for people standing around. Use
  ``card_frame`` for a physical cutout, or ``readable_card`` to print the
  picture in reading order on both faces.
"""

from __future__ import annotations

from collections.abc import Callable
from dataclasses import dataclass
from functools import lru_cache

import numpy as np

from .geometry import DisplayGeometry
from .sample import FINE, NORMAL, Field, Quality, Sampler, cylindrical
from .volume import Animation

TAU = 2.0 * np.pi


def image_lookup(image: np.ndarray, u: np.ndarray, v: np.ndarray, tile: bool = False
                 ) -> np.ndarray:
    """Sample a bool image (rows, cols) at continuous pixel coordinates.

    ``u`` counts columns from the left edge, ``v`` rows from the top edge; the
    pixel (i, j) covers u in [j, j + 1) and v in [i, i + 1). Outside is unlit,
    unless ``tile`` repeats the image horizontally.
    """
    h, w = image.shape
    j = np.floor(u).astype(int)
    i = np.floor(v).astype(int)
    if tile:
        j = np.mod(j, w)
    ok = (i >= 0) & (i < h) & (j >= 0) & (j < w)
    out = np.zeros(np.broadcast(u, v).shape, dtype=bool)
    out[ok] = image[i[ok], j[ok]]
    return out


def wrap(image: np.ndarray, geometry: DisplayGeometry, pixel_deg: float = 15.0,
         start_deg: float = 0.0, top_row: int = 0, min_radius: float | None = None,
         tile: bool = True, scroll: float = 0.0) -> Field:
    """A field that shows ``image`` on the outer surface of the cylinder.

    One picture column spans ``pixel_deg`` degrees (15 makes a pixel about as
    wide as the LED pitch at the outer radius). The picture's left edge is at
    ``start_deg``; ``top_row`` is the matrix row (0 = top) of its first row.
    Only the outer columns light up (radius above ``min_radius``).

    ``scroll`` shifts the picture left by that many columns while the seam
    (where the picture's ends meet) stays at ``start_deg``: increase it over
    time for a ticker. Pictures wider than the circumference scroll through.
    """
    if min_radius is None:
        min_radius = geometry.max_radius - geometry.pitch
    pitch = geometry.pitch
    top = geometry.rows * pitch / 2.0

    def field(p: np.ndarray, t: float) -> np.ndarray:
        r, phi, z = cylindrical(p)
        u = np.mod(phi - np.radians(start_deg), TAU) / np.radians(pixel_deg) + scroll
        v = (top - z) / pitch - top_row
        return image_lookup(image, u, v, tile=tile) & (r >= min_radius)

    return field


def card(image: np.ndarray, geometry: DisplayGeometry, angle_deg: float = 0.0,
         thickness: float | None = None, top_row: int = 0) -> Field:
    """A field that shows ``image`` on a vertical plane through the axis.

    The plane contains the direction ``angle_deg``. The picture is centred
    across the diameter and reads correctly from angle_deg + 90 degrees
    (mirrored from the other side, like a transparent sheet).

    ``thickness`` is the card's thickness in scene units, the same at every
    radius. The default is the arc of one slice at the outer column. A
    constant *angle* would look wrong: the inner columns are lit for a fraction
    of the outer columns' time per slice (``col_weights``), so a one-slice card
    has a dim middle. A constant thickness lights the inner columns for more
    slices, which is exactly what the dwell weights assume.
    """
    pitch = geometry.pitch
    if thickness is None:
        thickness = (geometry.max_radius - pitch / 2.0) * TAU / geometry.slices
    a = np.radians(angle_deg)
    along = np.array([np.cos(a), np.sin(a), 0.0])
    normal = np.array([-np.sin(a), np.cos(a), 0.0])
    w = image.shape[1]
    top = geometry.rows * pitch / 2.0
    edge = geometry.cols * pitch / 2.0

    def field(p: np.ndarray, t: float) -> np.ndarray:
        s = p @ along  # signed position along the card
        on_card = np.abs(p @ normal) <= thickness / 2.0
        # Centred to a whole column, so picture pixels land on LED columns.
        u = (edge - s) / pitch - (geometry.cols - w) // 2
        v = (top - p[..., 2]) / pitch - top_row
        return image_lookup(image, u, v) & on_card

    return field


@lru_cache(maxsize=4)
def _card_sampler(geometry: DisplayGeometry) -> Sampler:
    return Sampler(geometry, FINE)


def card_frame(image: np.ndarray, geometry: DisplayGeometry, angle_deg: float = 0.0,
               top_row: int = 0) -> np.ndarray:
    """Sample one cutout in space. At angle zero its front faces the index viewer.

    The matrix faces -y at the index, with column zero at -x. The spatial
    card field reads from +y at zero, so turn it around to match the matrix.
    Sampling both passes independently accounts for their different LED timings.
    """
    field = card(image, geometry, angle_deg + 180.0, top_row=top_row)
    return _card_sampler(geometry).frame(field)


def readable_card(image: np.ndarray, geometry: DisplayGeometry, angle_deg: float = 0.0,
                  top_row: int = 0) -> np.ndarray:
    """A frame with the same left-to-right image for both opposing viewers.

    Sample the plane for thickness and column timing. Apply the artwork in
    physical LED order instead of world coordinates: when the matrix turns
    around, column zero is on the new viewer's left again. A 3D field alone
    cannot distinguish two visits to the same point from opposite directions.
    """
    solid = np.ones((geometry.rows, geometry.cols), dtype=bool)
    plane = _card_sampler(geometry).frame(card(solid, geometry, angle_deg))
    col, z = np.indices((geometry.cols, geometry.rows))
    u = col - (geometry.cols - image.shape[1]) // 2
    v = geometry.rows - 1 - z - top_row
    return plane & image_lookup(image, u, v)


@dataclass
class Spec:
    """A named animation recipe: how many frames, and how to draw frame i."""

    name: str
    title: str
    frames: int
    frame_ms: int
    #: render(geometry, i) -> bool (slices, cols, rows)
    render: Callable[[DisplayGeometry, int], np.ndarray]
    loops: int = 1
    #: A test pattern: left out of the firmware's auto playlist (`A` still plays it).
    manual: bool = False

    def build(self, geometry: DisplayGeometry) -> Animation:
        frames = np.stack([self.render(geometry, i) for i in range(self.frames)])
        return Animation(self.name, frames, self.frame_ms, self.loops, title=self.title,
                         manual=self.manual, geometry=geometry)


def from_field(make_field: Callable[[float], Field], quality: Quality = NORMAL,
               threshold: float = 0.5, frame_ms: int = 50,
               post: Callable[[np.ndarray], np.ndarray] | None = None
               ) -> Callable[[DisplayGeometry, int], np.ndarray]:
    """A Spec renderer from ``make_field(t)``; t is frame i's start time in s.

    ``post`` runs on each sampled frame (for example voxelgen.volume.shell).
    """
    cache: dict[DisplayGeometry, Sampler] = {}

    def render(geometry: DisplayGeometry, i: int) -> np.ndarray:
        sampler = cache.get(geometry)
        if sampler is None:
            sampler = cache[geometry] = Sampler(geometry, quality)
        t = i * frame_ms / 1000.0
        frame = sampler.frame(make_field(t), t, threshold)
        return post(frame) if post else frame

    return render
