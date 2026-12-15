# Animation work: status and open questions

The animation work on the `generate-3D-animations` branch is described in
[Animations](animations.md). This page only tracks what is verified and what is not, after the
first session with the hardware. Delete it once those checks are done.

## Verified off the board

- `scripts/check.sh` passes: firmware host tests (animation format, player, auto-show, scan
  schedule, the `A` command, every embedded asset parsed by the C reader), voxelgen tests and
  lint, the playlist check, doc links.
- The firmware builds with the playlist embedded.
- Previews of every built-in animation were inspected (`voxelgen preview`).

## First hardware session

The rotor spins, powers up and detects the IR beam. The original L appeared on the
right with a second copy roughly 10–15° away and was invisible from behind.
The next spin test confirmed the nearby duplicate was gone. The L appeared
upright on the left from both sides, exposing the need to mirror the rear pass.
Brightness remains uneven. No over-current problem was observed during these checks.

## Still to verify on the hardware

- One L fixed in space, left at the front and reversed on the right at the back ([spin test](bring-up.md#spin-test-without-a-cable)).
- Cable-free playback with `BOOT_PLAYLIST` after the LED resistor work.
- Spin direction and the +radius side: the `calib` still ([Animations](animations.md#first-time-on-the-real-display)).
- The new scan schedule on a real rotor: steps placed from the index edge's timestamp
  (`scan_timing.h`). Check the dots of `calib` are evenly spaced and the image does not
  wander from turn to turn.
- Auto-show thresholds (the `AUTOSHOW_*` values in `MAGIC_FLAGS.h`) against the real spin-up
  and IR signal, at full speed and near the 60 RPM floor (`ROT_EST_MAX_PERIOD_US`).
- Brightness and current with filled animations, after the LED resistor rework.
- The single-sided LED model in the preview (`view_exponent` in `preview.py`) against what
  the eye sees; tune it if the preview misleads.

## Leftovers

- Blender export: tested only with the demo scene (`voxelgen/blender/demo_scene.py`) on
  Blender 4.0.2, whose Python has no numpy (so the exporter uses the standard library only).
