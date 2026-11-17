# Animation work: status and open questions

The animation work on the `generate-3D-animations` branch is described in
[Animations](animations.md). This page only tracks what is verified and what is not, for the
first session with the hardware. Delete it once those checks are done.

## Verified off the board

- `scripts/check.sh` passes: firmware host tests (animation format, player, auto-show, scan
  schedule, the `A` command, every embedded asset parsed by the C reader), voxelgen tests and
  lint, the playlist check, doc links.
- The firmware builds with the playlist embedded.
- Previews of every built-in animation were inspected (`voxelgen preview`).

## Not verified: needs the hardware

- Spin direction and the +radius side: the `calib` still ([Animations](animations.md#first-time-on-the-real-display)).
- The new scan schedule on a real rotor: steps placed from the index edge's timestamp
  (`scan_timing.h`). Check the dots of `calib` are evenly spaced and the image does not
  wander from turn to turn.
- Auto-show thresholds (`AUTOSHOW_LOCK_REVS`, `AUTOSHOW_STEADY_SIXTEENTHS`,
  `AUTOSHOW_STOP_US` in `autoshow.h`) against the real spin-up and IR signal.
- Brightness and current with filled animations, after the LED resistor rework.
- The single-sided LED model in the preview (`view_exponent` in `preview.py`) against what
  the eye sees; tune it if the preview misleads.

## Leftovers

- `vmoji-fw/pio_scan.pio` is no longer built; delete it (`git rm`) when you agree.
- Blender export: tested only with the demo scene (`voxelgen/blender/demo_scene.py`) on
  Blender 4.0.2, whose Python has no numpy (so the exporter uses the standard library only).
