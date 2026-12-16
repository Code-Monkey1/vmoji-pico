"""Sanity checks on animations before they go on the board.

``lint`` returns findings, each an error (the firmware would reject or
misplay it) or a warning (it plays, but probably not as intended). The CLI's
``check`` command runs it over every file in the playlist; scripts/check.sh
runs that, so a broken asset fails the repo's checks.
"""

from __future__ import annotations

from dataclasses import dataclass

import numpy as np

from .animfile import NAME_RE, RESERVED_FILES
from .geometry import DisplayGeometry
from .volume import Animation, fill_ratio, neighbours_lit

#: Fill above this is a warning: a mostly-lit volume is a glowing blob, and
#: it draws the most current (see docs/animations.md).
MAX_FILL = 0.6
#: Frames shorter than a revolution are skipped (a turn is ~43 ms at 1400
#: RPM, so even the built-ins skip some); below this most of them would be.
MIN_FRAME_MS = 20
#: Isolated voxels (no lit neighbour) above this share of the lit ones read as
#: speckle: usually a feature thinner than the voxel grid.
MAX_ISOLATED = 0.25
#: The firmware embeds every playlist file in flash; keep well under its 2 MB.
MAX_TOTAL_BYTES = 768 * 1024
#: Most animations the firmware loads (POV_MAX_CLIPS in vmoji-fw/MAGIC_FLAGS.h).
MAX_CLIPS = 32
#: Names the `A` command reads as keywords, so a clip with one can't be chosen by name.
RESERVED_NAMES = {"all", "auto", "off"}


@dataclass(frozen=True)
class Finding:
    level: str  # "error" or "warning"
    message: str

    def __str__(self) -> str:
        return f"{self.level}: {self.message}"


def lint(anim: Animation, geometry: DisplayGeometry) -> list[Finding]:
    found: list[Finding] = []

    def error(msg: str) -> None:
        found.append(Finding("error", msg))

    def warn(msg: str) -> None:
        found.append(Finding("warning", msg))

    if not NAME_RE.match(anim.name):
        error(f"name {anim.name!r} must be a lowercase C identifier (a-z, 0-9, _): "
              "it names the header and its C symbols")
    elif anim.name in RESERVED_NAMES:
        error(f"name {anim.name!r} can't be picked by name with the A command "
              "(it is one of its keywords)")
    elif anim.name in RESERVED_FILES:
        error(f"name {anim.name!r} is taken: {anim.name}.h is not an animation")
    if not anim.matches(geometry):
        error(f"shape {anim.frames.shape[1:]} (slices, cols, rows) does not match the "
              f"firmware's {(geometry.slices, geometry.cols, geometry.rows)}")
        return found
    if (anim.geometry is None or anim.geometry.spin_ccw != geometry.spin_ccw
            or anim.geometry.col_weights != geometry.col_weights):
        error("stale or missing spin direction / column weights: regenerate the animation")
    if anim.frame_ms < MIN_FRAME_MS:
        warn(f"frame_ms {anim.frame_ms} is under {MIN_FRAME_MS}: frames will be skipped")

    fill = fill_ratio(anim.frames)
    empty = np.flatnonzero(fill == 0)
    if len(empty) == len(anim.frames):
        error("every frame is empty")
    elif len(empty) > len(anim.frames) // 4:
        warn(f"{len(empty)} of {len(anim.frames)} frames are empty")
    if fill.max() > MAX_FILL:
        warn(f"frame {int(fill.argmax())} lights {fill.max():.0%} of the voxels "
             f"(over {MAX_FILL:.0%}): a blob, and the most current")

    lit = anim.frames.sum()
    if lit:
        isolated = sum(int((f & (neighbours_lit(f) == 0)).sum()) for f in anim.frames)
        if isolated / lit > MAX_ISOLATED:
            warn(f"{isolated / lit:.0%} of lit voxels have no lit neighbour: "
                 "features may be thinner than the voxel grid")
    return found


def summary(anim: Animation) -> str:
    fill = fill_ratio(anim.frames)
    size = anim.slices * anim.cols * len(anim.frames)
    return (f"{anim.name}{' (manual)' if anim.manual else ''}: "
            f"{len(anim.frames)} frames x {anim.frame_ms} ms "
            f"({anim.duration_ms / 1000:.1f} s), {anim.slices} slices, "
            f"fill {fill.min():.0%}..{fill.max():.0%}, {size} bytes of frames")
