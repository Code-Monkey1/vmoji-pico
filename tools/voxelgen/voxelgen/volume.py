"""Animations as voxel arrays, and the byte layout the firmware plays.

A *frame* is a boolean array of shape (slices, cols, rows): what the matrix
shows at each angular slice. Rows are indexed by height z, 0 at the bottom
(the firmware's content convention, see vmoji-fw/pov/geometry.h); columns are the
matrix columns 0..cols-1, left to right, column 0 at the most negative radius.

On the wire a frame is ``slices * cols`` bytes, slice-major: byte
``slice * cols + col`` holds that column, bit z = height z. This is the layout
of the firmware's VolumeFrame, so a frame decodes with no geometry knowledge.
"""

from __future__ import annotations

from dataclasses import dataclass, field

import numpy as np

from .geometry import DisplayGeometry, default_geometry

#: Longest animation name: it becomes a file name and C symbols (animfile.NAME_RE).
NAME_MAX = 15


@dataclass
class Animation:
    """A named sequence of frames, ready to be written as a C header (animfile.py)."""

    name: str
    #: bool array (frames, slices, cols, rows), z = 0 at the bottom.
    frames: np.ndarray
    #: How long each frame shows, milliseconds. Independent of the RPM.
    frame_ms: int = 50
    #: Fewest loops per playlist turn; the firmware plays each animation for about
    #: ANIM_PLAYLIST_SLOT_MS (MAGIC_FLAGS.h) in whole loops, and at least this many.
    loops: int = 1
    #: Free text for the CLI listing and the header's first comment line.
    title: str = field(default="", compare=False)
    #: Only played on request (`A <name>`), not by the firmware's auto playlist.
    manual: bool = False
    # Record the timing used for sampling, even if firmware flags change before export.
    geometry: DisplayGeometry | None = field(default_factory=default_geometry, compare=False)

    def __post_init__(self) -> None:
        self.frames = np.asarray(self.frames, dtype=bool)
        if self.frames.ndim == 3:
            self.frames = self.frames[None]
        if self.frames.ndim != 4:
            raise ValueError("frames must have shape (frames, slices, cols, rows)")
        if (not self.name or len(self.name) > NAME_MAX or not self.name.isascii()
                or not self.name.isprintable()):
            raise ValueError(f"name must be 1..{NAME_MAX} printable ASCII characters: "
                             f"{self.name!r}")
        if not 1 <= len(self.frames) <= 0xFFFF:
            raise ValueError("an animation has 1..65535 frames")
        if not 1 <= self.frame_ms <= 0xFFFF:
            raise ValueError("frame_ms must be 1..65535")
        if not 1 <= self.loops <= 0xFF:
            raise ValueError("loops must be 1..255")
        if self.frames.shape[3] > 8:
            raise ValueError("at most 8 rows: a column is one byte")

    @property
    def slices(self) -> int:
        return self.frames.shape[1]

    @property
    def cols(self) -> int:
        return self.frames.shape[2]

    @property
    def rows(self) -> int:
        return self.frames.shape[3]

    @property
    def duration_ms(self) -> int:
        return len(self.frames) * self.frame_ms

    def matches(self, geometry: DisplayGeometry) -> bool:
        return self.frames.shape[1:] == (geometry.slices, geometry.cols, geometry.rows)


def pack_frame(frame: np.ndarray) -> bytes:
    """(slices, cols, rows) bool -> slices * cols bytes, bit z = height z."""
    frame = np.asarray(frame, dtype=bool)
    weights = (1 << np.arange(frame.shape[-1])).astype(np.uint8)
    packed = (frame.astype(np.uint8) * weights).sum(axis=-1, dtype=np.uint8)
    return packed.tobytes()


def unpack_frame(data: bytes, slices: int, cols: int, rows: int) -> np.ndarray:
    """Inverse of pack_frame. Bits above ``rows`` must be zero."""
    raw = np.frombuffer(data, dtype=np.uint8)
    if raw.size != slices * cols:
        raise ValueError(f"frame is {raw.size} bytes, expected {slices * cols}")
    if rows < 8 and np.any(raw >> rows):
        raise ValueError("frame sets bits above the top row")
    bits = (raw[:, None] >> np.arange(rows)) & 1
    return bits.reshape(slices, cols, rows).astype(bool)


def neighbours_lit(frame: np.ndarray) -> np.ndarray:
    """Count of lit 6-neighbours of every voxel, on the display's own grid.

    Neighbours are the next and previous slice (wrapping around the turn), the
    radially adjacent column on the same side of the axis, and the rows above
    and below. The two centre columns are neighbours across the axis: they are
    half a turn apart but only one pitch apart in space.
    """
    f = np.asarray(frame, dtype=np.int16)
    count = np.roll(f, 1, axis=0) + np.roll(f, -1, axis=0)
    count[:, :, 1:] += f[:, :, :-1]
    count[:, :, :-1] += f[:, :, 1:]
    count[:, 1:, :] += f[:, :-1, :]
    count[:, :-1, :] += f[:, 1:, :]
    return count


def shell(frame: np.ndarray) -> np.ndarray:
    """Keep only the lit voxels that touch an unlit one (or the volume edge).

    A solid on an 8 x 8 display reads as a blob; its skin reads as a shape.
    """
    f = np.asarray(frame, dtype=bool)
    S, C, R = f.shape
    padded_rows = np.zeros((S, C, R + 2), dtype=bool)
    padded_rows[:, :, 1:-1] = f
    interior = f.copy()
    interior &= np.roll(f, 1, axis=0) & np.roll(f, -1, axis=0)
    interior &= padded_rows[:, :, :-2] & padded_rows[:, :, 2:]
    # Radially: the outer columns always touch the edge of the volume.
    radial = np.zeros_like(f)
    radial[:, 1:-1, :] = f[:, :-2, :] & f[:, 2:, :]
    interior &= radial
    return f & ~interior


def fill_ratio(frames: np.ndarray) -> np.ndarray:
    """Fraction of lit voxels in each frame."""
    frames = np.asarray(frames, dtype=bool)
    return frames.reshape(len(frames), -1).mean(axis=1)
