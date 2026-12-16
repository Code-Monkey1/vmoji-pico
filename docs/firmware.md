# Firmware

The firmware in [`vmoji-fw/`](../vmoji-fw) targets a Raspberry Pi Pico (RP2040, `PICO_BOARD
pico`) and builds with the Pico SDK. For how it works, read [Architecture](architecture.md)
first. Setup: [Getting started](getting-started.md).

## Build

```bash
vmoji-fw/scripts/build.sh            # configure (first time) and build
vmoji-fw/scripts/build.sh --clean    # start from scratch
```

The output is `vmoji-fw/build/vmoji.uf2`. The SDK, toolchain and picotool versions are pinned
in [`vmoji-fw/CMakeLists.txt`](../vmoji-fw/CMakeLists.txt) (`sdkVersion`, `toolchainVersion`,
`picotoolVersion`). The scripts read them from there.

Without the script, it is plain CMake (the [VS Code extension](getting-started.md#optional-vs-code)
changes which SDK it uses):

```bash
cmake -S vmoji-fw -B vmoji-fw/build -G Ninja -DPICO_SDK_PATH=$HOME/.pico-sdk/sdk/<version>
cmake --build vmoji-fw/build
```

## Flash

Stop the rotor and isolate the RX power output before plugging in USB. Follow
[Bring-up](bring-up.md#spin-test-without-a-cable) for the power sequence.

```bash
vmoji-fw/scripts/flash.sh
```

This loads the UF2 with the `picotool` from `setup-sdk.sh` and starts it. A board that is
running the default build can reboot into its bootloader automatically.
`VMOJI_USB` keeps this available even with telemetry off. Disable it to omit
the USB stack entirely. Telemetry then uses UART0 only if enabled.
**Hold BOOTSEL while plugging in USB** if the installed firmware has `VMOJI_USB`
off or the board is blank or crashed. Without picotool, hold BOOTSEL while plugging in and
copy `vmoji-fw/build/vmoji.uf2` onto the `RPI-RP2` drive that appears. That drive only shows up for
the button: the reboot `flash.sh` triggers hides it, so the desktop doesn't try to mount it.

On a telemetry build, send `I` to confirm the firmware revision. The `sha=` field
identifies the commit the firmware was built from
([Commands](commands.md)).

After flashing, check the board with the [Bring-up](bring-up.md) checklist.

## Test

The logic runs on your PC, no board needed:

```bash
scripts/check.sh                  # everything: firmware, dashboard, docs
```

Or the firmware tests alone:

```bash
cmake -S tests/firmware -B build-host-tests
cmake --build build-host-tests
ctest --test-dir build-host-tests --output-on-failure
ctest --test-dir build-host-tests -N                     # list the test names
ctest --test-dir build-host-tests -R pov_service         # only tests matching a regex
```

## Tuning: MAGIC_FLAGS.h

Edit [`vmoji-fw/MAGIC_FLAGS.h`](../vmoji-fw/MAGIC_FLAGS.h) and rebuild. The default
`BOOT_L` needs no cable. For a looping show change only `VMOJI_BOOT_MODE` to
`BOOT_PLAYLIST`. For the dashboard choose `BOOT_BENCH` and set `VMOJI_TELEMETRY` to
`1`. The [spin test](bring-up.md#spin-test-without-a-cable) lists all choices.

CMake also accepts `-DVMOJI_BOOT_MODE=...`, `-DVMOJI_TELEMETRY=0` or `1`,
`-DVMOJI_USB=0` or `1`, and
`-DROTATION_HAND_SPIN=...`. These overrides persist in that build directory and
take precedence over the header. CMake reads both switches on configuration
and reconfigures when the header changes.

The same header holds the bring-up versus production switch
(`ROTATION_HAND_SPIN`), auto-show at boot, the geometry (`ANGULAR_SLICES`,
`GEOMETRY_SPIN_CCW`, the column weights), LED timing, rotation-tracking limits, auto-show
thresholds and the playlist slot. Each entry says what it does; any of them can also be set
with a compiler definition. The animation generator reads the geometry from there
too, so after changing it, regenerate the animations ([Animations](animations.md)).

The [spin test](bring-up.md#spin-test-without-a-cable) covers
`ROT_EST_LOCK_INTERVALS`, `ROT_EST_PHASE_SIXTEENTHS` and the built-in plane trims.
Core 1 checks in every `CORE1_IDLE_POLL_US` while idle and between scans while
running. Keep `WATCHDOG_TIMEOUT_MS` longer than the slowest scan plus an idle wait.

## Code map

Sources live in one folder per area under [`vmoji-fw/`](../vmoji-fw); every folder is on the
include path, so headers are included by bare name.

| Folder | Files | Notes |
|--------|-------|-------|
| `vmoji-fw/` | `main.c`, `MAGIC_FLAGS.h` | Wiring and the core-0 loop; the tuning and calibration flags |
| `board/` | `board_pins.h`, `led-matrix.h` | The single source of truth for GPIO assignments |
| `display/` | `matrix.c`, `boot_demo.c` | Static mode: row scan, glyphs, scores, boot animation |
| `pov/` | `geometry.h`, `volume.c`, `volume_codec.c`, `volumes_builtin.c` | Voxels, voxel → matrix mapping, bake, built-in shapes |
| `scan/` | `pio_scan.c`, `scan_timing.c`, `pov_service.c`, `pov_runtime.c`, `core1_cmd.h`, `app_mode.h` | Core-1 timed output and its schedule, the core-0 state machine, multicore glue |
| `anim/` | `animation.c`, `anim_player.c`, `autoshow.c`, `animation_table.c` | Frame decoder, frame timing, auto-show, the compiled-in playlist ([Animations](animations.md)) |
| `rotation/` | `rotation_sync.c`, `rotation_estimator.c`, `ir_debounce.c` | IR index, period estimate, debounce |
| `link/` | `host_link.c`, `commands.c`, `uart_link.c`, `telemetry.cpp`, `telemetry_frame.h`, `telemetry_flags.h` | [Commands](commands.md), [Telemetry](telemetry.md) |
| `animations/`, `scripts/` | `playlist.h` and one generated header per animation; build helpers | The animations compiled in; build and setup scripts |

## Conventions

- **Testable logic stays free of the Pico SDK.** It receives hardware access through
  injected structs (for example `CommandsDeps` in `commands.h`, `PovPlatform` in
  `pov_service.h`). SDK-only includes and code in a shared file sit behind
  `#ifndef VMOJI_HOST_TEST`.
- **Hardware code stays thin**: `main.c`, `pov_runtime.c`, `pio_scan.c`, `matrix.c`,
  `host_link.c`, `uart_link.c` and `rotation_sync.c` are not compiled for the host.

### Adding a source file

1. Put it in the folder of its area and add it to `VMOJI_SOURCES` in
   [`vmoji-fw/CMakeLists.txt`](../vmoji-fw/CMakeLists.txt) (that list also gets the warning
   flags). A new folder also goes in `VMOJI_INCLUDE_DIRS` there and `VMOJI_FW_DIRS` in the
   tests' CMake file.
2. If it is SDK-free logic, also add it to `vmoji_host_core` in
   [`tests/firmware/CMakeLists.txt`](../tests/firmware/CMakeLists.txt), then add a test
   with `vmoji_add_test(<name> unit/<file>.c)`.

### Changing the telemetry format

Follow [Telemetry: changing the format](telemetry.md#changing-the-format).
