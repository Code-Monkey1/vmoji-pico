# Architecture

How vmoji turns a spinning LED matrix into a 3D image, from the motors to the dashboard.

## The big picture

```mermaid
flowchart LR
    subgraph base [Base: stationary]
        box[Electronics box<br/>12 V in, switch] --> motors[2 motors]
        box --> tx[TX coil]
        irled[IR LED]
    end
    subgraph rotor [Rotor: spinning]
        rx[RX coil] --> pico[Pico RP2040]
        irrx[IR receiver] -- "1 pulse per turn (GP13)" --> pico
        pico --> matrix[8x8 LED matrix]
    end
    motors -- gears --> rotor
    tx -. wireless power .-> rx
    irled -. once per turn .-> irrx
    pico <-- "USB or UART: commands, telemetry" --> host[PC dashboard]
```

- **Mechanics.** Two small motors drive the rotor through helical gears. The rotor turns
  on two 608 bearings. Details: [Mechanics](mechanics.md).
- **Power.** The rotor carries the Pico and the matrix. A TX coil in the base powers them
  wirelessly through an RX coil on the rotor, so there are no slip rings. That is also why
  no metal may sit in the gap between the coils.
- **Timing.** An IR LED on the base shines up at an IR receiver on the rotor once per turn.
  That pulse (the *index*) tells the firmware where "angle zero" is and how fast the rotor
  turns.
- **Optional bench link.** With `VMOJI_TELEMETRY` enabled a USB or UART cable carries commands to the board and telemetry back.
  There is no wireless data link, so the cable is for bench work with the rotor stopped.
  [Bring-up](bring-up.md) covers power isolation and cable-free tests.

## How a 3D image is drawn

The matrix stands upright on the rotor. Its columns sit on either side of the spin axis
(from −radius to +radius) and its rows are height. As it turns, the matrix sweeps out a
cylinder.

Each turn is divided into angular *slices* (`ANGULAR_SLICES` in
[`MAGIC_FLAGS.h`](../vmoji-fw/MAGIC_FLAGS.h)). For every slice the firmware lights the voxels that
belong at that angle. At around 1000 RPM a turn takes 60 ms, too fast for the eye, which
blends the slices into one solid image.

Outer columns sweep a longer path than inner ones, so they are lit longer to look equally
bright. The codec turns each slice into a fixed number of equal-length *mux steps* and gives
outer columns more of them ([`volume_codec.h`](../vmoji-fw/pov/volume_codec.h)). Every step lasts
the same time, so the scanner only has to know when each step starts:

```
step i starts at  index edge time + i × revolution period / steps per revolution
```

Each start is computed from the index edge, not by adding step lengths, so rounding and loop
overhead never add up over a turn ([`scan_timing.h`](../vmoji-fw/scan/scan_timing.h)).

## Firmware

### Modes

| Mode | What it shows | Who scans the matrix |
|------|---------------|----------------------|
| `static` (`BOOT_BENCH`) | Flat 8×8 content: glyphs, scores, the pixel walk | Core 0, row by row |
| `pov` | 3D volumes and animations, synchronised to the IR index | Core 1, timer-paced |
| `sim` | Same as `pov`, with a simulated index at a fixed rate (`ROTATION_SIM_RPM`) | Core 1, timer-paced |

`VMOJI_BOOT_MODE` selects a fixed POV test (default `BOOT_L`), the looping show
(`BOOT_PLAYLIST`) or the static bench demo (`BOOT_BENCH`). In bench mode a pixel
walk runs until a host or auto-show takes over. With the host link enabled, use
the [`M` command](commands.md) to switch modes.

### The two cores

**Core 0** runs the POV service and kicks the watchdog in a standalone rotor build
([`main.c`](../vmoji-fw/main.c)). For bench or host control the loop also handles mode changes.

1. Advance the boot demo if running.
2. Scan the matrix in static mode or service the POV state machine in pov/sim.
3. Read commands from USB and UART if enabled.
4. Let [auto-show](animations.md) respond to spin-up or stopping if enabled.
5. Send telemetry if enabled.
6. Feed the watchdog only when core 1 has advanced its heartbeat. A timed FIFO
   wait keeps the heartbeat running while idle. A stall on either core lets
   `WATCHDOG_TIMEOUT_MS` expire.

**Core 1** only scans in pov/sim mode. It waits for core 0 to signal a new turn, then plays
that turn's list of GPIO masks, each at its scheduled time on the microsecond timer. The
schedule starts from the index edge's timestamp, captured in the interrupt, so neither
command handling nor a bake on core 0 can shift the image: if core 1 hears about a turn late,
it skips the steps already past.

Core 0 keeps at most two START commands outstanding. Each has a separate edge
timestamp and period, selected by generation parity. Only core 1 releases a
generation after finishing or skipping its scan. A failed FIFO push leaves
the previous buffer protected until that release.

### The POV pipeline

```mermaid
flowchart LR
    vol["Volume<br/>(angle, column, height)"] -->|bake| steps["Scanlist<br/>GPIO masks for one turn"]
    steps -->|"FIFO + DMA"| core1[Core 1]
    core1 -->|"timed writes"| leds[LED matrix]
    ir[IR index] --> est[Rotation estimator] -->|"period, edge time"| core1
```

- **Volume** ([`volume.h`](../vmoji-fw/pov/volume.h)): the content, as on/off voxels per slice.
  It is double-buffered, so core 0 can prepare the next image while core 1 shows the
  current one. Built-in volumes live in `volumes_builtin.c`; animations are decoded into it
  frame by frame ([Animations](animations.md)).
- **Bake** ([`volume_codec.h`](../vmoji-fw/pov/volume_codec.h)): converts a volume into the list
  of GPIO masks for one turn.
- **Scan** ([`pio_scan.h`](../vmoji-fw/scan/pio_scan.h)): applies the masks on a schedule derived
  from the index edge and the measured period.
- **Rotation** ([`rotation_sync.h`](../vmoji-fw/rotation/rotation_sync.h)): the IR edge interrupt,
  a debounce that ignores contact noise ([`ir_debounce.h`](../vmoji-fw/rotation/ir_debounce.h)), and a
  smoothed period estimate ([`rotation_estimator.h`](../vmoji-fw/rotation/rotation_estimator.h)). Production waits for consistent periods and rejects off-phase edges. With
  no confirmed index pulse for a while, sync is declared lost and the display blanks.

### Talking to a host

[`host_link.c`](../vmoji-fw/link/host_link.c) handles bench input and reporting.
With `VMOJI_TELEMETRY` off, CMake omits command handling, telemetry and UART0.
`VMOJI_USB` enables USB CDC for automatic flashing. When both switches are on,
USB and UART0 carry the same traffic.

- **Commands** go to the board as short text lines, so you can type them by hand:
  [Commands](commands.md).
- **Telemetry** comes back as compact binary frames with a CRC (scan timing, rotor speed,
  temperature and more): [Telemetry](telemetry.md). The [dashboard](dashboard.md) plots it.

### Built to be tested on a PC

The logic (command parsing, the POV state machine, the codec, rotation estimation, the boot
demo) has no Pico SDK dependency, so [`tests/firmware/`](../tests/firmware) compiles the same
sources on your PC with fakes for the hardware. How that stays true:
[Firmware](firmware.md#conventions).

## Glossary

| Term | Meaning |
|------|---------|
| POV | Persistence of vision: the eye blends fast-changing images into one. |
| Voxel | A 3D pixel: one LED at one angle. |
| Slice | One angular sector of a turn; the matrix shows one slice at a time. |
| Volume | A full 3D image: every slice of one turn. |
| Index | The once-per-turn IR pulse that marks angle zero. |
| Sync loss | No index pulse for too long; the display blanks rather than smear. |
| Mux step | One time step of the scan: one column lit, with its rows' pattern. |
| Scanlist | The baked list of mux steps (GPIO masks) for one turn. |
| Row dwell | In static mode, how long each row stays lit (the `D` command). |
| Boot demo | The bench pixel walk until a host or auto-show takes over. |
| Activity pixel | The bottom-right LED, which blinks after `H` or `S` in static mode. |
