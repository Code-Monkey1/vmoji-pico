"""Where every LED is during a revolution.

The matrix stands upright on the rotor: its columns lie along a diameter and
its rows are height. Content is authored in *scene space*, a cylinder of
radius 1 and height 2 centred on the origin (z is up, the spin axis). This
module turns "slice k, column c, row z" into a position in that space, which is
all a scene needs to decide whether that voxel is lit.

Two details matter for a sharp image:

* The two halves of the matrix trace the same circles, half a turn apart, so a
  point in space is lit twice per revolution. Sampling by position makes the
  two passes agree without special cases.
* Inside one slice the firmware lights the columns one after the other, outer
  columns for longer (`kColWeight` in vmoji-fw/volume_codec.c). Each column is
  therefore sampled at the angle the rotor has when *that column* is lit, not
  at the slice centre.

The numbers come from the firmware sources (`from_firmware`), so the tool can
not drift from the board.
"""

from __future__ import annotations

import re
from dataclasses import dataclass, replace
from pathlib import Path

import numpy as np

REPO_ROOT = Path(__file__).resolve().parents[3]
FIRMWARE_DIR = REPO_ROOT / "vmoji-fw"


@dataclass(frozen=True)
class DisplayGeometry:
    """The physical display, in the terms the generator needs."""

    slices: int = 48
    cols: int = 8
    rows: int = 8
    #: Relative lit time of each column inside a slice, in scan order.
    col_weights: tuple[int, ...] = (7, 5, 3, 1, 1, 3, 5, 7)
    #: True if the rotor turns counter-clockwise seen from above.
    spin_ccw: bool = True
    #: Lit diameter of one LED, in pitches. Only used to supersample and to
    #: draw previews; measure it on the matrix if the preview looks off.
    dot_diameter: float = 0.75
    #: Spin axis position relative to the middle of the matrix, in pitches.
    #: 0 means the axis passes between the two centre columns.
    axis_offset: float = 0.0

    def __post_init__(self) -> None:
        if len(self.col_weights) != self.cols:
            raise ValueError("col_weights needs one entry per column")
        if self.slices < 1 or self.rows < 1 or self.cols < 1:
            raise ValueError("slices, rows and cols must be positive")
        if self.rows > 8:
            raise ValueError("a column is packed in one byte: at most 8 rows")

    # -- scene-space coordinates ------------------------------------------------

    @property
    def pitch(self) -> float:
        """LED pitch in scene units: the matrix is 2 units tall."""
        return 2.0 / self.rows

    @property
    def col_radius(self) -> np.ndarray:
        """Signed radius of each column, scene units. Negative is the left half."""
        idx = np.arange(self.cols) - (self.cols - 1) / 2.0 - self.axis_offset
        return idx * self.pitch

    @property
    def row_z(self) -> np.ndarray:
        """Height of each row, scene units, indexed by z (0 is the bottom)."""
        return (np.arange(self.rows) - (self.rows - 1) / 2.0) * self.pitch

    @property
    def max_radius(self) -> float:
        """Outer edge of the outermost LED: the radius of the lit cylinder."""
        return float(np.max(np.abs(self.col_radius)) + self.pitch / 2.0)

    # -- timing inside one slice ------------------------------------------------

    @property
    def col_window(self) -> np.ndarray:
        """Start and end of each column's lit window, as fractions of a slice."""
        w = np.asarray(self.col_weights, dtype=float)
        edges = np.concatenate(([0.0], np.cumsum(w))) / w.sum()
        return np.stack([edges[:-1], edges[1:]], axis=1)

    def slice_angle(self, slice_pos: np.ndarray | float) -> np.ndarray:
        """Rotor angle (radians, scene space) at a fractional slice position.

        Slices are stored in scene order: slice k covers the angles
        [k, k + 1) * 2*pi / slices, counter-clockwise seen from above. A rotor
        that turns clockwise plays them in reverse, which the firmware does
        (`GEOMETRY_SPIN_CCW`); here it only mirrors the timing inside a slice.
        """
        return np.asarray(slice_pos, dtype=float) * (2.0 * np.pi / self.slices)

    def col_arc(self) -> np.ndarray:
        """Start and end of each column's lit arc, as fractions of a slice.

        In scene order. With a clockwise rotor a slice is swept backwards, so
        the windows are mirrored.
        """
        win = self.col_window
        if self.spin_ccw:
            return win
        return 1.0 - win[:, ::-1]

    # -- sample positions -------------------------------------------------------

    def led_positions(self, n_arc: int = 1, n_radial: int = 1,
                      n_height: int = 1) -> np.ndarray:
        """Scene-space sample points for every voxel.

        Returns an array of shape (slices, cols, rows, n, 3) with
        n = n_arc * n_radial * n_height sub-samples per voxel. The sub-samples
        cover what one LED really lights during its window: the arc it sweeps,
        and its own width and height (`dot_diameter`).
        """
        if min(n_arc, n_radial, n_height) < 1:
            raise ValueError("sample counts must be at least 1")
        arc = self.col_arc()                                    # (cols, 2)
        frac = (np.arange(n_arc) + 0.5) / n_arc                 # midpoints
        col_pos = arc[:, :1] + (arc[:, 1:] - arc[:, :1]) * frac  # (cols, n_arc)
        k = np.arange(self.slices)
        theta = self.slice_angle(k[:, None, None] + col_pos[None])  # (S, C, n_arc)

        half = self.dot_diameter * self.pitch / 2.0
        d_rad = _spread(n_radial) * half                        # (n_radial,)
        d_z = _spread(n_height) * half                          # (n_height,)

        radius = self.col_radius[None, :, None, None] + d_rad[None, None, None, :]
        ang = theta[:, :, :, None]                              # (S, C, n_arc, 1)
        x = radius * np.cos(ang)                                # (S, C, n_arc, n_radial)
        y = radius * np.sin(ang)

        shape = (self.slices, self.cols, self.rows, n_arc, n_radial, n_height)
        px = np.broadcast_to(x[:, :, None, :, :, None], shape)
        py = np.broadcast_to(y[:, :, None, :, :, None], shape)
        z = self.row_z[None, None, :, None, None, None] + d_z[None, None, None, None, None, :]
        pz = np.broadcast_to(z, shape)
        pts = np.stack([px, py, pz], axis=-1)
        return pts.reshape(self.slices, self.cols, self.rows, -1, 3)

    def voxel_centres(self) -> np.ndarray:
        """One point per voxel, shape (slices, cols, rows, 3)."""
        return self.led_positions()[:, :, :, 0, :]

    def with_(self, **changes) -> "DisplayGeometry":
        return replace(self, **changes)

    # -- the firmware as the source of truth -----------------------------------

    @classmethod
    def from_firmware(cls, firmware_dir: Path | str = FIRMWARE_DIR) -> "DisplayGeometry":
        """Read the geometry the firmware was written for."""
        fw = Path(firmware_dir)
        geometry_h = (fw / "geometry.h").read_text()
        matrix_h = (fw / "led-matrix.h").read_text()
        codec_c = (fw / "volume_codec.c").read_text()

        weights = re.search(r"kColWeight\[[^\]]*\]\s*=\s*\{([^}]*)\}", codec_c)
        if weights is None:
            raise ValueError("kColWeight not found in volume_codec.c")
        return cls(
            slices=_define(geometry_h, "ANGULAR_SLICES"),
            cols=_define(matrix_h, "NB_COL"),
            rows=_define(matrix_h, "NB_ROW"),
            col_weights=tuple(int(v) for v in weights.group(1).split(",") if v.strip()),
            # Planned firmware constant (docs/animations-plan.md); until it
            # exists the rotor is taken to turn counter-clockwise.
            spin_ccw=bool(_define(geometry_h, "GEOMETRY_SPIN_CCW", default=1)),
        )


def default_geometry() -> DisplayGeometry:
    """The firmware's geometry when the tool runs from the repository."""
    if (FIRMWARE_DIR / "geometry.h").is_file():
        return DisplayGeometry.from_firmware()
    return DisplayGeometry()


def _define(text: str, name: str, default: int | None = None) -> int:
    match = re.search(rf"^\s*#\s*define\s+{name}\s+(\d+)", text, re.MULTILINE)
    if match is None:
        if default is not None:
            return default
        raise ValueError(f"#define {name} not found")
    return int(match.group(1))


def _spread(n: int) -> np.ndarray:
    """n offsets in (-1, 1): the midpoints of n equal parts. One sample sits at 0."""
    return (np.arange(n) + 0.5) / n * 2.0 - 1.0
