# AGENTS.md

Linux-only project. Human documentation lives in [`docs/`](docs); read the relevant guide
before changing an area. Start with [`docs/architecture.md`](docs/architecture.md).

## Layout

- `vmoji-fw/`: RP2040 firmware (C/C++, Pico SDK). Core 0 handles commands, telemetry, rotation
  sync and volume bake, and scans the matrix in static mode. Core 1 runs the timer-paced scan in
  pov/sim mode. See `docs/firmware.md`.
- `tests/firmware/`: host-side (PC) tests for the firmware logic, no SDK or board needed.
- `tools/dashboard/`: PySide6 telemetry dashboard. See `docs/dashboard.md`.
- `tools/voxelgen/`: animation generator (numpy, Pillow) writing the animation headers in
  `vmoji-fw/animations/`. See `docs/animations.md`.
- `3D/`: OpenSCAD mechanics. See `docs/mechanics.md`, `docs/printing.md`, `docs/assembly.md`.
- `.devcontainer/`: ready-made environment for Zed. Keep its apt list in step with
  `docs/getting-started.md`.
- `scripts/`: repo-wide helpers. `vmoji-fw/scripts/` and `3D/scripts/` hold area-specific ones.
  Every script has `--help`.

## Commands

- Everything before a commit: `scripts/check.sh` (firmware host tests, dashboard pytest + ruff,
  voxelgen pytest + ruff and playlist check, doc links, collision-check verdicts). Add `--cad`
  for the slow real collision check.
- Setup problems: `scripts/doctor.sh`.
- One host test: `ctest --test-dir build-host-tests -R <test_name>` (after `scripts/check.sh`
  has configured `build-host-tests`).
- Firmware: `vmoji-fw/scripts/build.sh` builds `vmoji-fw/build/vmoji.uf2` from the CLI;
  `vmoji-fw/scripts/flash.sh` flashes it (needs a board, and the picotool that
  `vmoji-fw/scripts/setup-sdk.sh` builds). VS Code is optional.
- CAD: `3D/scripts/check-collisions.sh [check ...]` (slow, minutes);
  `3D/scripts/export-stl.sh [part ...]` regenerates the gitignored `3D/stl/`.

## Invariants that span files

- Keep logic that must be testable free of the Pico SDK, behind injected hooks, and keep
  hardware-touching code thin. New sources and host tests are registered in
  `vmoji-fw/CMakeLists.txt` and `tests/firmware/CMakeLists.txt` (see `docs/firmware.md`).
- The telemetry wire format has two implementations (C++ and Python). Change them together,
  following the steps in `docs/telemetry.md`. Layouts are append-only: every shipped size stays
  decodable.
- The animation headers in `vmoji-fw/animations/` have two sides: voxelgen's `animfile.py`
  writes (and reads back) them, `vmoji-fw/anim/animation.c` decodes the frames. Change them
  together; `test_animations_embedded` compiles and decodes the real playlist. Animations are
  generated for one `ANGULAR_SLICES`: change it, regenerate them.
- OpenSCAD parts all derive from one shared params file. The layout asserts and the collision
  script are the safety net: don't weaken or bypass them to make a build pass.
- Coil-safe rule: no metal in the TX-RX coil gap.
- Versions (SDK, toolchain, picotool) are set only in `vmoji-fw/CMakeLists.txt`; scripts read them
  from there. The toolchain pin applies only with the Pico VS Code extension; without it, builds
  use the system's `arm-none-eabi-gcc`.

## Conventions

- Values that get tuned or calibrated (geometry, timing, thresholds, the bring-up switch)
  belong in `vmoji-fw/MAGIC_FLAGS.h`, not in the module that uses them: it is the one file the
  owner edits when tuning.

- Never delete or strip comments unless explicitly asked. They record design intent, timing
  contracts and past pitfalls. Move them with the code and update them in place when behavior
  changes.
- When behavior changes, update the matching page in `docs/` in the same change. In docs, name
  the parameter, constant or file that holds a value instead of copying the value, so the docs
  can't drift from the code.
- Mechanical parts are printed in PLA; fit tolerances are tuned with the fit-test coupons, not
  guessed.
- The dashboard has one dark theme. Every color lives in `tools/dashboard/theme.py`.
