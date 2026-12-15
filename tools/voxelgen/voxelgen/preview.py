"""Pictures of what the eye should see, to check content without the board.

The display is emissive and see-through, so a view is a sum of light: each
lit voxel adds a soft dot (the LED's own size, ``dot_diameter``) where its LED
is during its lit window, weighted by how long it is lit (``col_weights``).
Nothing occludes anything. This is close to what a camera with a long exposure
records, which is also what the eye integrates.

The LEDs are on one face of the matrix, and they light mostly straight ahead.
So you see a voxel well when the matrix faces you as it passes it, poorly when
the matrix is edge on, and not at all from behind (the other half of the turn
lights 3D points facing the other way). ``single_sided`` models that with
a cosine falloff (``view_exponent``). Its consequences shape good content:

* Points on the line of sight through the axis are lit only while the matrix
  is edge on to you: they look dim. Shapes read at their left and right sides.
* Flat pictures read best on a plane through the axis (``scenes.card``),
  where the LEDs face the viewer, and poorly on the outer surface, which the
  LEDs always see edge on.
* There is no top view on the real display (the LEDs never face up); the top
  view here ignores the falloff and is a map for checking content.

Which face carries the LEDs determines which pass you see. The physical
column order fixes that choice: looking at the LEDs, column zero is on the
left. This matters for signs with different artwork on the two passes.

Outputs: one view as a PIL image, a GIF of an animation, a contact sheet of a
few frames from several angles, and a "slices" sheet that shows the raw 8 x 8
pattern of every slice (the data exactly as the firmware will scan it).
"""

from __future__ import annotations

from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

from .geometry import DisplayGeometry
from .volume import Animation

BACKGROUND = (10, 8, 12)
GUIDE = (48, 44, 56)
LED = np.array([255.0, 40.0, 24.0])  # the matrix is red
LED_CORE = np.array([255.0, 190.0, 160.0])  # saturated spots turn whitish, like a photo


class Viewer:
    """Renders frames of one geometry from one viewpoint."""

    def __init__(self, geometry: DisplayGeometry, azimuth: float = 0.0,
                 elevation: float = 20.0, size: int = 240, single_sided: bool | None = None,
                 view_exponent: float = 1.5):
        self.geometry = geometry
        self.size = size
        if single_sided is None:
            single_sided = elevation < 60.0  # a top view is a map, see the module doc
        a = np.radians(azimuth)
        e = np.radians(elevation)
        # The viewer sits in direction (cos a, sin a) and looks at the axis.
        right = np.array([-np.sin(a), np.cos(a), 0.0])
        towards = np.array([np.cos(a), np.sin(a), 0.0])
        up = np.array([0.0, 0.0, np.cos(e)]) - towards * np.sin(e)
        to_viewer = towards * np.cos(e) + np.array([0.0, 0.0, np.sin(e)])
        self._basis = np.stack([right, up], axis=1)  # (3, 2)
        extent = max(1.0, np.cos(e) + np.sin(e)) * 1.15
        self.scale = size / (2.0 * extent)  # pixels per scene unit

        # One splat per voxel at the middle of its lit arc, weighted by lit time.
        arc = geometry.col_arc()
        mid = arc.mean(axis=1)
        k = np.arange(geometry.slices)
        theta = geometry.slice_angle(k[:, None] + mid[None, :])  # (S, C)
        r = geometry.col_radius[None, :]
        x = np.broadcast_to(r * np.cos(theta), theta.shape)
        y = np.broadcast_to(r * np.sin(theta), theta.shape)
        shape = (geometry.slices, geometry.cols, geometry.rows)
        pts = np.stack([np.broadcast_to(x[:, :, None], shape),
                        np.broadcast_to(y[:, :, None], shape),
                        np.broadcast_to(geometry.row_z[None, None, :], shape)], axis=-1)
        screen = pts @ self._basis
        self._px = size / 2.0 + screen[..., 0] * self.scale
        self._py = size / 2.0 - screen[..., 1] * self.scale
        weights = np.asarray(geometry.col_weights, dtype=float)
        energy = np.broadcast_to(weights[None, :, None], shape)
        self._gain = 0.55
        if single_sided:
            # The matrix normal at rotor angle theta, the same for every column.
            # At theta zero column 7 is at +x, on the right as seen from -y.
            nx, ny = np.sin(theta), -np.cos(theta)
            facing = np.maximum(nx * to_viewer[0] + ny * to_viewer[1], 0.0) ** view_exponent
            energy = energy * facing[:, :, None]
            self._gain *= 2.0  # each point is seen on one pass instead of two
        self._energy = np.broadcast_to(energy, shape)

        sigma_px = geometry.dot_diameter * geometry.pitch / 2.355 * self.scale
        self._kernel = _gaussian_kernel(max(sigma_px, 0.6))
        # Energy per pixel of one fully lit surface seen face on: the reference
        # for "normal brightness". Each column's voxels tile its ring.
        d_theta = 2.0 * np.pi / geometry.slices
        outer = int(np.argmax(np.abs(geometry.col_radius)))
        per_area = weights[outer] / (abs(geometry.col_radius[outer]) * d_theta
                                     * geometry.pitch)
        self._e0 = per_area / self.scale ** 2
        self._guides = self._guide_layer()

    def render(self, frame: np.ndarray) -> Image.Image:
        frame = np.asarray(frame, dtype=bool)
        acc = np.zeros((self.size, self.size))
        px, py, en = self._px[frame], self._py[frame], self._energy[frame]
        _splat_bilinear(acc, px, py, en)
        acc = _blur(acc, self._kernel)
        b = 1.0 - np.exp(-self._gain * acc / self._e0)
        core = np.clip((b - 0.85) / 0.15, 0.0, 1.0)[..., None]
        rgb = b[..., None] * (LED * (1 - core) + LED_CORE * core)
        base = self._guides.astype(float)
        out = np.clip(base + rgb, 0, 255).astype(np.uint8)
        return Image.fromarray(out, "RGB")

    def _guide_layer(self) -> np.ndarray:
        img = Image.new("RGB", (self.size, self.size), BACKGROUND)
        draw = ImageDraw.Draw(img)
        t = np.linspace(0, 2 * np.pi, 97)
        r = self.geometry.max_radius
        for z in (-1.0, 1.0):
            pts = np.stack([r * np.cos(t), r * np.sin(t), np.full_like(t, z)], axis=-1)
            s = pts @ self._basis
            xy = [(self.size / 2 + u * self.scale, self.size / 2 - v * self.scale)
                  for u, v in s]
            draw.line(xy, fill=GUIDE, width=1)
        # A tick on the bottom ring at angle 0, where slice 0 starts.
        tick = np.array([[r, 0.0, -1.0], [r * 1.12, 0.0, -1.0]]) @ self._basis
        draw.line([(self.size / 2 + u * self.scale, self.size / 2 - v * self.scale)
                   for u, v in tick], fill=(90, 160, 90), width=2)
        return np.asarray(img)


def slices_image(frame: np.ndarray, cell: int = 4) -> Image.Image:
    """Every slice's raw 8 x 8 pattern, as the matrix would show it, in a grid.

    Columns left to right as in the firmware, the top row at the top. Slices
    run left to right, then down, 12 per line.
    """
    frame = np.asarray(frame, dtype=bool)
    S, C, R = frame.shape
    per_line = 12
    lines = (S + per_line - 1) // per_line
    gap = cell
    w = per_line * (C * cell + gap) + gap
    h = lines * (R * cell + gap) + gap
    img = np.zeros((h, w, 3), dtype=np.uint8)
    img[:] = BACKGROUND
    for k in range(S):
        ox = gap + (k % per_line) * (C * cell + gap)
        oy = gap + (k // per_line) * (R * cell + gap)
        tile = np.full((R, C, 3), GUIDE, dtype=np.uint8)
        tile[frame[k].T[::-1]] = LED.astype(np.uint8)  # (rows top-first, cols)
        tile = tile.repeat(cell, 0).repeat(cell, 1)
        img[oy:oy + R * cell, ox:ox + C * cell] = tile
    return Image.fromarray(img, "RGB")


def contact_sheet(anim: Animation, geometry: DisplayGeometry, frames: int = 6,
                  views: tuple[tuple[float, float], ...] = ((0, 15), (90, 15), (225, 35),
                                                            (0, 90)),
                  size: int = 180) -> Image.Image:
    """A grid: rows are frames spread over the animation, columns are viewpoints
    (azimuth, elevation) in degrees."""
    n = min(frames, len(anim.frames))
    picks = np.linspace(0, len(anim.frames) - 1, n).round().astype(int)
    viewers = [Viewer(geometry, a, e, size) for a, e in views]
    sheet = Image.new("RGB", (size * len(viewers), size * n), BACKGROUND)
    for row, i in enumerate(picks):
        for col, v in enumerate(viewers):
            sheet.paste(v.render(anim.frames[i]), (col * size, row * size))
    return sheet


def animation_gif(anim: Animation, geometry: DisplayGeometry, path: Path | str,
                  azimuth: float = 0.0, elevation: float = 20.0, size: int = 240,
                  orbit_deg: float = 0.0, max_frames: int = 400) -> Path:
    """Write the animation as a GIF at its real frame rate. ``orbit_deg`` turns
    the viewpoint by that many degrees over the animation, to show depth."""
    n = min(len(anim.frames), max_frames)
    fixed = Viewer(geometry, azimuth, elevation, size)
    images = []
    for i in range(n):
        v = (Viewer(geometry, azimuth + orbit_deg * i / n, elevation, size)
             if orbit_deg else fixed)
        images.append(v.render(anim.frames[i]))
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    images[0].save(path, save_all=True, append_images=images[1:],
                   duration=max(anim.frame_ms, 20), loop=0, optimize=False)
    return path


# -- small image helpers ------------------------------------------------------------


def _gaussian_kernel(sigma: float) -> np.ndarray:
    radius = int(np.ceil(3 * sigma))
    x = np.arange(-radius, radius + 1)
    k = np.exp(-0.5 * (x / sigma) ** 2)
    return k / k.sum()


def _blur(img: np.ndarray, kernel: np.ndarray) -> np.ndarray:
    img = np.apply_along_axis(np.convolve, 0, img, kernel, mode="same")
    return np.apply_along_axis(np.convolve, 1, img, kernel, mode="same")


def _splat_bilinear(acc: np.ndarray, x: np.ndarray, y: np.ndarray, w: np.ndarray) -> None:
    h, wd = acc.shape
    x0 = np.floor(x).astype(int)
    y0 = np.floor(y).astype(int)
    fx = x - x0
    fy = y - y0
    for dx, dy, f in ((0, 0, (1 - fx) * (1 - fy)), (1, 0, fx * (1 - fy)),
                      (0, 1, (1 - fx) * fy), (1, 1, fx * fy)):
        xi = x0 + dx
        yi = y0 + dy
        ok = (xi >= 0) & (xi < wd) & (yi >= 0) & (yi < h)
        np.add.at(acc, (yi[ok], xi[ok]), (w * f)[ok])
