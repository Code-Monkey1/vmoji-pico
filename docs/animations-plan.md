# Volumetric animations: plan and status

Work in progress on the `generate-3D-animations` branch. The session that started it ran out
of usage after the research and design, so this page records the requirements, the decisions
and what is left, for whoever picks it up. Delete it once `docs/animations.md` exists.

## Status

- Done: baseline checked (`scripts/check.sh` green, firmware builds), research, design, and
  the first module of the generator, `tools/voxelgen/voxelgen/geometry.py` (LED positions in
  scene space, read from the firmware sources). It imports and runs; it has no tests yet.
- Not started: everything else below. No firmware file has been changed.
- A venv exists at `tools/voxelgen/.venv` (numpy, pillow, pytest, ruff), git-ignored.

## Requirements

1. A reusable generator (`tools/voxelgen`, Python) that turns a scene into data the firmware
   plays. Sources: procedural scenes, meshes, Blender scenes, text, 8x8 sprites.
2. Firmware playback of animated volumes, with host tests, selectable by command, and playing
   on its own when the rotor spins (there is no data link while spinning).
3. A shortlist of animations designed for 8 rows, 4 radii and many angular slices.
4. Sanity checks along the way: previews of what the eye would see, lint of the assets,
   golden vectors shared by the Python writer and the C reader, all in `scripts/check.sh`.
5. Documentation good enough to author new content from Blender or from Python.
6. Genuine firmware bugs found on the way are fixed, with tests.

## Decisions

**Content model.** A frame is what the matrix shows at each slice: `slices * 8` bytes, one
byte per (slice, column), bit z = height z (0 is the bottom). This is the layout of
`VolumeFrame`, so any mount (centred or offset) is expressible. The generator samples the scene
at each LED's real position, so the two halves of the matrix agree on their own.

**Scene space.** A cylinder of radius 1 and height 2, z up. Slice k covers the angles
[k, k+1) * 2π / slices, counter-clockwise seen from above. Each column is sampled at the angle
the rotor has when that column is lit inside the slice (`kColWeight` order), which removes the
slight spiral mitxela describes. Spin direction and index angle belong in `geometry.h`
(planned `GEOMETRY_SPIN_CCW`, `GEOMETRY_INDEX_SLICE`); the firmware reverses or rotates the
slice order when it decodes a frame.

**File format `.vma`** (little-endian, one animation per file, under `vmoji-fw/animations/`):

| Offset | Size | Field |
|--------|------|-------|
| 0 | 4 | magic `VMA1` |
| 4 | 1 | version (1) |
| 5 | 1 | header size (36); frames start there, so the header can grow |
| 6 | 1 | slices |
| 7 | 1 | cols |
| 8 | 1 | rows |
| 9 | 1 | encoding (0 = raw 1-bit column bytes) |
| 10 | 2 | frame count |
| 12 | 2 | frame duration, ms |
| 14 | 1 | loops per playlist turn |
| 15 | 1 | flags (0) |
| 16 | 16 | name, ASCII, NUL padded |
| 32 | 4 | CRC-32 (zlib) of bytes 0..31 and the frame data |

Frame time is in milliseconds, not revolutions, so playback speed does not depend on RPM. Raw
frames are small enough (384 bytes at 48 slices) that compression is not needed on a 2 MB Pico.

**Embedding.** A stdlib-only script (`vmoji-fw/scripts/embed_animations.py`) run by CMake
turns the `.vma` files listed in `vmoji-fw/animations/playlist.txt` into a C table, with a
`_Static_assert` that their slice count equals `ANGULAR_SLICES`. Host tests use the same script.

**Firmware modules** (all SDK-free, host-tested): `animation.c` (parse, validate, decode a
frame into a `VolumeFrame`), a player (frame from elapsed time, playlist), and an auto-show
state machine: after about a dozen consecutive plausible index periods with no host in
control, switch to `pov` and play the playlist; fall back to `static` when the rotor stops.
New command `A <id>|auto`. Telemetry layout untouched.

**Angular resolution.** Raise `ANGULAR_SLICES` from 24 to 48. The LED dot is about 13° wide at
the outer radius, so more than about 48 slices buys little, and 48 divides by 2, 3, 4, 6, 8.

**Scan pacing: to verify before raising the slice count.** My reading of `pio_scan_run_rev`
and `scan_timing.c`, not yet confirmed by an independent audit or on hardware:

- `scan_timing_step_us` floors the step to whole microseconds, so the scan ends early by up to
  1 µs per step (about 0.5 % of a turn at 1536 steps and 1400 RPM).
- The per-step software overhead is only compensated by a fixed 32 cycles, so the scan also
  runs long and its tail is cut when the next revolution starts.
- The revolution starts when core 0's main loop notices the index edge, so loop time becomes
  angular jitter of the whole image.
- The matrix is blanked for `MATRIX_BLANK_SETTLE_US` before every step, even when the word
  does not change (a column word repeats up to 7 times).

Proposed fix: pass the edge timestamp to core 1 and schedule every step against an absolute
time base (edge + i * period / steps), and blank only when the word changes. The schedule math
is pure and host-testable.

**Animations shortlist.** Candle flame, beating heart, text marquee around the cylinder,
alphabet or digits on a turning plane, winking smiley, fireworks, DNA double helix, water
ripple, tumbling wireframe cube, sphere-to-torus morph. From Blender: Suzanne turning, and a
Mantaflow flame if the grids can be read headless.

## Research notes

- **mitxela's candle**: 8 x 10 LEDs, axis centred between columns, 24 slices, dwell weights
  7:5:3:1, one animation frame per revolution. Data comes from Blender renders: a thin Boolean
  slab and an orthographic camera turn together, the animation is rendered once per angle, and
  a script thresholds the 8 x 10 images. His repository has **no licence**: ideas only, no code
  or data copied.
- **Blender 4.0 API**: `BVHTree.FromObject(object, depsgraph)`, `ray_cast` and `find_nearest`
  return `(location, normal, index, distance)`, all `None` on a miss. `FluidDomainSettings`
  has read-only `density_grid`, `flame_grid`, `heat_grid`; whether they fill in a headless run
  is unverified. Planned split: Blender only exports triangles (or grids) per frame; voxelgen
  does all the sampling, so no rendering and no GPU are involved.
- **trimesh** (MIT) needs only numpy to load meshes, but `contains` needs rtree or embreex. A
  small numpy scan-conversion voxeliser avoids the dependency.
- **Font**: dhepper/font8x8 is marked "License: Public Domain" in its README and header (no
  formal dedication). One byte per row, top row first, LSB is the leftmost pixel.
- **MagicaVoxel `.vox`**: open spec, simple chunks (`SIZE`, `XYZI`); a 40-line reader is enough.

## Before the hardware

- POV mode at full speed is marked "not tried yet" in the bring-up page. Spin direction and
  the +radius side are unverified, so the first animation to flash should be an asymmetric
  calibration shape.
- The LED series-resistor rework comes before any filled shape is flashed.
- The PC froze hard one minute into the first research run; the only local processes were two
  tiny headless Blender probes, and the kernel log shows nothing. Cause unknown. Keep Blender
  work last, one process at a time, without rendering.
