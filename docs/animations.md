# Animations

The display can play animated volumes: a candle, a big fire, a beating heart, fireworks,
letters and more. They are made on the PC by **voxelgen** (`tools/voxelgen`) and saved as C
header files in [`vmoji-fw/animations/`](../vmoji-fw/animations), one per animation, which
the firmware compiles in. Select `BOOT_PLAYLIST` for cable-free playback.

```mermaid
flowchart LR
    src["Scene<br/>(Python, mesh, Blender, text)"] -->|"voxelgen: sample at the LEDs"| h["heart.h, candle.h, ...<br/>+ playlist.h"]
    h -->|"#include (animation_table.c)"| fw[Firmware image]
    fw --> player[Player]
    player -->|"frame changed: decode + bake"| scan[Core 1 scan]
```

## Quick start

Set up the tool once (Python 3.10 or newer):

```bash
cd tools/voxelgen
python3 -m venv .venv
.venv/bin/pip install -r requirements.txt
```

Then, from `tools/voxelgen`:

```bash
.venv/bin/python -m voxelgen list                 # the built-in animations
.venv/bin/python -m voxelgen preview heart        # GIF + contact sheet in tools/voxelgen/preview/
.venv/bin/python -m voxelgen build                # regenerate every built-in header
.venv/bin/python -m voxelgen check                # validate the playlist
```

To rebuild **all** shipped headers, including Suzanne, install Blender and run
[`tools/regenerate-animations.sh`](../tools/regenerate-animations.sh) from the repository
root. It exports the Blender demo in a temporary directory, runs voxelgen and checks
[`playlist.h`](../vmoji-fw/animations/playlist.h). The playlist itself stays hand-edited.
Run the helper after changing `ANGULAR_SLICES`, `GEOMETRY_SPIN_CCW` or `VMOJI_COL_WEIGHTS`,
then rebuild the firmware. Changing only the boot selection needs just a firmware rebuild.

### Playback

- **Cable-free show.** Set `VMOJI_BOOT_MODE` to `BOOT_PLAYLIST` in
  [`MAGIC_FLAGS.h`](../vmoji-fw/MAGIC_FLAGS.h). Follow the [spin test](bring-up.md#spin-test-without-a-cable)
  to flash and switch power sources. The player starts at boot and loops in playlist
  order. Each clip plays whole loops for about `ANIM_PLAYLIST_SLOT_MS`. Manual patterns
  (`calib`, `rings`) are skipped. The display scans only on real IR pulses.
- **Bench auto-show.** With `BOOT_BENCH`, `AUTOSHOW_AT_BOOT` enabled and
  `ROTATION_HAND_SPIN` off, the static demo switches to the playlist after
  `AUTOSHOW_LOCK_REVS` steady revolutions or the slow-rotor time threshold
  `AUTOSHOW_LOCK_MS`. Stopping returns to static mode.
- **USB bench control.** With `VMOJI_TELEMETRY` enabled, use the
  [`A` command](commands.md). `A ?` lists clips, `A heart` loops one, `A all` plays
  the show, `A off` stops it and `A auto` re-enables auto-show. Try `M sim` with the
  rotor still to check movement. Display commands take over from auto-show.

## First time on the real display

The rotor has shown the built-in L. For the next orientation check, select `BOOT_CALIB`
and follow [Bring-up](bring-up.md). This shows the same still as `A calib` on the bench.

**Before you flash anything filled** (the heart, the morph, the fire), the LED series resistors must be
in place: several animations light up to half the volume, and up to 8 LEDs share a column pin
at once.

What `calib` should look like, standing in front of the tall bar:

| You see | It means |
|---------|----------|
| A tall bar, a spoke on the **top** row running from it to the axis, a short bar at the bottom a quarter turn to your **right**, and dots every 30° on the two bottom rows | All correct |
| The short bar on your **left** | The spin direction is the other way: toggle `GEOMETRY_SPIN_CCW`, regenerate all headers, then rebuild |
| The spoke at the bottom | Rows are upside down: `geometry_row_to_z()` in `geometry.h` |
| The dots unevenly spaced, or a gap or overlap near the tall bar | Scan timing drifts within a turn: compare with `BOOT_INDEX_BAR` |
| Everything doubled, two images a few degrees apart | Check `BOOT_L` first for repeated index triggers. If only 3D shapes double, check the spin axis between the centre columns (`axis_offset` in voxelgen’s `DisplayGeometry`) |

The tall bar marks scene angle zero at the IR index. A clockwise rotor plays the slices in reverse. To turn the
content, change where the index sensor triggers, or rotate the scenes in voxelgen.

## What looks good on this display

The volume is a cylinder of 8 rows, 4 radii on each side of the axis, and `ANGULAR_SLICES`
angles (48). A few properties of the hardware decide what reads well:

- **Detail goes around the axis.** Height and radius are coarse, angle is fine. Shapes that
  turn are seen by the whole room; the built-ins all move or turn.
- **The LEDs face one way.** They sit on one face of the matrix and light mostly forward. A
  3D point is sampled twice per turn, once facing each way. You see the pass that faces you.
  - Flat pictures belong on a *card*, a plane through the axis. The `alphabet`,
    `smiley`, `marquee` and CLI text use `scenes.card_frame` to sample a single
    cutout in space. Its reverse side looks mirrored. The built-in L follows
    the same rule. Turning 3D shapes and meshes already sample their positions
    in space on both passes, so they need no extra flip.
  - A sign that must read left to right from either side is an exception. Use
    `scenes.readable_card` or the text command's `--readable-both-sides` option.
    Asymmetric features then change physical position between passes.
  - To preview both faces of the scrolling sign, run
    `.venv/bin/python -m voxelgen preview marquee` with `--azimuth 90` and
    `--azimuth 270` in separate output directories.
  - Text wrapped around the outer surface (`scenes.wrap`) is always seen edge on. Avoid it.
  - Points on the line of sight through the axis are lit while the matrix is edge on to
    you, so the middle of a shape looks dimmer than its sides.
  - There is no view from above.
- **Brightness is per area, by design.** Outer columns are lit longer (`VMOJI_COL_WEIGHTS` in
  `MAGIC_FLAGS.h`), which makes a full ring equally bright at every radius. It assumes
  content of constant thickness in space: that is why a card is as thick at the axis as at
  the rim, and lights the inner columns over several slices.
- **Thin things vanish.** One LED pitch is 0.25 scene units. Lines read at a radius of 0.12 to
  0.15; anything under half a pitch falls between voxels (`check` warns about speckle).
- **Solids are blobs.** A filled shape lights everything behind its surface too. Thin
  shapes, shells (`volume.shell`, `--shell`) and wireframes read better. Fill also costs
  current.

The preview models these: the soft dots are the LED's size, the falloff is the single-sided
LED, and the top view (a map, not a real view) ignores the falloff.

## Making your own

Everything below runs from `tools/voxelgen`. A new animation is written to
`vmoji-fw/animations/<name>.h` by default; add it to `playlist.h` to compile it in
([below](#the-playlist-and-the-size-budget)). Names are lowercase C identifiers (`a-z`, `0-9`,
`_`, at most `NAME_MAX` characters, `volume.py`), since they name the file and its C symbols;
`playlist` is taken. voxelgen never overwrites a file in that folder it didn't write.

### Text

```bash
.venv/bin/python -m voxelgen text "HAPPY BIRTHDAY" --name birthday             # scrolls on a card
.venv/bin/python -m voxelgen text "VMOJI" --name vmoji --mode spin --hold-ms 800 # a letter at a time
.venv/bin/python -m voxelgen text "OPEN" --name sign --readable-both-sides     # two-sided sign
```

The font is 5×7 (`font.py`): A–Z, 0–9, some punctuation and a heart. The 8×8 sprites
(`font.SPRITES`) are drawn the same way.

### A mesh (OBJ or STL)

```bash
.venv/bin/python -m voxelgen mesh teapot.obj --name teapot --frames 48 --turns 1 --frame-ms 60
```

The model is scaled to fit the display, then each frame is voxelised on a fine grid by ray
parity along the three axes with a majority vote (`mesh.py`), which takes milliseconds per
frame and survives a missing face. `--exact` uses the generalised winding number instead:
more forgiving of badly broken meshes, but minutes per frame on a few thousand triangles. `--turns` spins a still model; `--shell` keeps only its skin; `--threshold` trades
fat for thin.

### Blender

Blender is used as an exporter only: it evaluates the scene frame by frame (modifiers,
armatures, shape keys, simulations that are baked) and writes the triangles; voxelgen does
the rest. No rendering, no GPU.

```bash
blender -b myscene.blend --python-exit-code 1 \
    --python voxelgen/blender/export_frames.py -- --out myscene.npz
.venv/bin/python -m voxelgen mesh myscene.npz --name myscene
```

- Objects: the selected ones, or `--objects A,B`, or `--collection NAME`.
- Frames: the scene range, or `--frames 1-48`, `--step 2`. The frame time comes from the
  scene's frame rate.
- Framing: without help, voxelgen scales the whole sequence into the display. To frame it
  yourself, add an Empty named `VoxelVolume`: its local space is the display (radius 1,
  height 2, around its Z axis), and the export keeps that size.
- Loops: make the last frame lead back into the first (frame N+1 equal to frame 1, exported
  up to N).

Try it without a `.blend` file: `voxelgen/blender/demo_scene.py` builds a turning Suzanne,
and the docstring there has the command line.

### Python scenes

Each built-in is a few lines in [`animations.py`](../tools/voxelgen/voxelgen/animations.py);
add yours there too (the CLI knows the animations that module registers).
A scene is a *field*: a function from points in scene space to lit / not lit (or a coverage
between 0 and 1). Scene space is a cylinder of radius 1 and height 2 around the z axis, z up,
angles counter-clockwise from the index seen from above.

```python
import numpy as np

from voxelgen import sdf
from voxelgen.animations import register
from voxelgen.scenes import Spec, from_field

@register
def bubble() -> Spec:
    def field(t):                       # t: seconds since the start
        r = 0.5 + 0.3 * abs(np.sin(np.pi * t))
        return lambda p, _t: sdf.surface(sdf.sphere(p, r), 0.25)
    return Spec("bubble", "A breathing bubble", frames=40, frame_ms=50,
                render=from_field(field, frame_ms=50))
```

`sdf.py` has spheres, boxes, tori, cylinders, capsules, a heart, unions, rotations;
`scenes.py` has cards and wrapped pictures. `voxelgen build bubble` writes `bubble.h`.

Each voxel is sampled at several points spread over what its LED really lights: the arc it
sweeps during its lit window, and the dot's size (`sample.py`). Columns are lit one after
another inside a slice, so each is sampled at its own angle, and the two halves of the matrix
fall out of the same rule.

## The playlist and the size budget

[`playlist.h`](../vmoji-fw/animations/playlist.h) is a short C file you edit by hand. To add an
animation, `#include "<name>.h"` there and add `&anim_<name>` to `VMOJI_PLAYLIST_ENTRIES`, in
play order; to remove one, delete both lines. `voxelgen check` tells you if the two disagree.
`A <n>` counts from 0 in that order, and `calib` stays first. A scene marked `manual=True` in
its `Spec` (a test pattern) is left out of the auto playlist. Standalone `BOOT_L` and
`BOOT_INDEX_BAR` builds with telemetry off omit the animation table entirely. A frame is
`ANIM_FRAME_BYTES` (`ANGULAR_SLICES` × `NB_COL`, 384 bytes) of flash, so a second at 20 frames per second is about 8 KB. The
whole playlist must stay under `MAX_TOTAL_BYTES` in `lint.py` (the Pico has 2 MB of flash);
`check` enforces it, and the firmware loads at most `POV_MAX_CLIPS` animations
(`MAGIC_FLAGS.h`).

Frame time is in milliseconds, not revolutions, so speed does not depend on the RPM. Frames
shorter than a turn are skipped, which is harmless.

## Checks

`scripts/check.sh` runs voxelgen's tests and lint, and `voxelgen check` on the playlist: every
included header must parse, match the firmware's slice count and matrix, be listed exactly
once, and fit the budget. Warnings
(not failures) flag empty frames, fills over `MAX_FILL`, and speckle.

The firmware side is covered by host tests: `test_animation` (sanity check, decode),
`test_anim_player` (timing), `test_autoshow`, `test_pov_anim`, and `test_animations_embedded`,
which compiles the real playlist and decodes every frame. That last one is where the
generator and the firmware meet.

After changing `ANGULAR_SLICES`, `GEOMETRY_SPIN_CCW` or `VMOJI_COL_WEIGHTS`,
regenerate the animations. Both the playlist check and firmware compilation flag
stale headers, including reordered weights with the same sum. Generated scenes
already sample column timing. The reversed rear scan order and trims apply only
to the built-in L and index bar.

## The animation files

Each animation is an ordinary C header, `vmoji-fw/animations/<name>.h`, written by voxelgen
([`animfile.py`](../tools/voxelgen/voxelgen/animfile.py)). It holds, in order:

- a comment: the name and title, frame count and duration, geometry, whether it is manual
  only, and the command that made it;
- compile-time checks for the slice count, matrix size, spin direction and ordered dwell weights,
- `anim_<name>_frames`, a `static const uint8_t` array, one row per frame: one byte per
  (slice, column), slice-major, bit z = height z (0 at the bottom), slices in scene order;
- `anim_<name>`, an `AnimClip` ([`animation.h`](../vmoji-fw/anim/animation.h)) with the name,
  frame count, frame time in ms, fewest loops per playlist turn and flags (bit 0: manual
  only).

Only [`animation_table.c`](../vmoji-fw/anim/animation_table.c) includes them, through
`playlist.h`, so the frames are compiled once. `animations/` is not on the include path, so
an animation named like a system header (`math`, `time`) can't shadow it. Don't edit them by hand: regenerate. voxelgen
can read them back (`preview`, `info`, `check`), as long as they keep the layout it writes.

## Troubleshooting

- **`animation N rejected: ...` in the log.** A hand-edited `AnimClip` with no frames, a zero
  frame time, zero loops or no name (`animation_check`); regenerate the header.
- **The build fails with "was generated for N slices".** Run `tools/regenerate-animations.sh`
  after changing `ANGULAR_SLICES`. Rebuild any extra custom meshes with the commands in their headers.
- **The build fails with "'anim_x' undeclared".** `playlist.h` lists an animation it doesn't
  include; `voxelgen check` says which.
- **Auto-show never starts.** For the cable-free loop, use `BOOT_PLAYLIST`. Bench auto-show
  needs steady index pulses and ignores sim mode. `A auto` restores it after a host takeover.
- **Text looks mirrored from behind.** This is expected for a cutout. For a sign, use
  `--readable-both-sides`. If the front is mirrored too, check the `calib` table above.
