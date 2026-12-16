# Bring-up

The assembled display powers up, spins, detects the IR beam and has shown the L while
spinning. The first test showed two copies on the right and none from behind.
After the pulse filter change, the extra image disappeared and both views showed a
clear L on the left. The mirrored pass then showed an angular and radial offset,
and the L occasionally switched sides. The revised timing and lock filter below
still need a spin test.
Brightness is uneven and the LED resistor work is pending.
No over-current issue was reported in the initial checks.

## Spin test without a cable

**Use one power source at a time.** The Pico routes USB power to VSYS. If the RX
module is directly connected there, even an unpowered transmitter leaves a possible
path back into the receiver. Disabling telemetry cannot isolate that path. See the
[Pico datasheet, §4.5](https://datasheets.raspberrypi.com/pico/pico-datasheet.pdf#page=21).

1. With the rotor stopped and base off, isolate the RX power output from the Pico
   before connecting USB. Keep it isolated throughout flashing and any bench tests.
2. In [`MAGIC_FLAGS.h`](../vmoji-fw/MAGIC_FLAGS.h) leave `ROTATION_HAND_SPIN` and
   `VMOJI_TELEMETRY` at `0`. Pick **one** `VMOJI_BOOT_MODE` from the table below.
3. [Build and flash](firmware.md#flash) over USB. If the installed firmware has
   telemetry disabled, hold BOOTSEL while connecting USB.
   `VMOJI_USB` disabled, hold BOOTSEL while connecting USB.
4. Unplug USB and remove all cables from the rotor. Reconnect RX power with the
   base still off. Run on induction alone. The selected content survives this power
   cycle because it is compiled into the firmware.
5. Stop and power down before changing builds. Repeat from step 1 for each pattern.

| `VMOJI_BOOT_MODE` | What to check |
|---|---|
| `BOOT_L` (default) | From the front, the stem is on your left and the foot points right. From behind, the stem is on your right and the foot points left. The marker stays at the top. |
| `BOOT_INDEX_BAR` | Look for a single plane across the diameter from either side. A second plane suggests a repeat trigger or phase jitter. |
| `BOOT_CALIB` | Check direction and spacing against the [calibration table](animations.md#first-time-on-the-real-display). |
| `BOOT_PLAYLIST` | After the LED resistor work, check that the show advances and wraps. Manual test patterns stay out of the loop. |

All four start in real POV, so a stationary display can be dark. After startup or
loss of sync the motor must produce `ROT_EST_LOCK_INTERVALS` consistent intervals
before the first scan. Each confirmed IR index then starts one scan. Without pulses the scan ends and the LEDs go dark. The playlist clock
continues while stopped. No command or auto-show lock is required.

The LEDs face one way. The L and index bar each use two slices half a turn apart,
one per viewing side. Half a turn later the opposite column passes through each
radius, so the firmware reverses the columns to keep the L in the same place.
The rear scan now also reverses the order of column dwells. Each LED and its
opposite partner light at matching times half a turn apart. The letter can
still fade when viewed edge-on.

Check at steady speed with both trims at zero first. Use the marker and stem
as separate references. If both are still rotated by the same angle, adjust
`POV_PLANE_REAR_TRIM_STEPS` in `MAGIC_FLAGS.h` for the L and index bar.
Positive delays the rear pass in the direction of spin. Negative advances it.
One step spans 360° divided by `CODEC_STEPS_PER_REV`. Rebuild and repeat the
cable-free test after each change. Neither trim requires regeneration.

If the rear stem is farther from the pivot, check that the spin axis bisects the
two middle columns. For an offset of one LED pitch, try `POV_L_REAR_INSET_COLS`
set to 1. This moves only the rear L inward and clips the foot at the axis.
It cannot correct a height difference, tilt or a fractional pitch offset.
Check the mount if the marker and foot differ in height between views.

Two nearby copies **from the same viewpoint** are a different issue. Check
`BOOT_INDEX_BAR` too. If only the alignment between the front and back looks
wrong, check the matrix centring and the [calibration still](animations.md#first-time-on-the-real-display).
Check for multiple beam crossings or an unstable trigger position. The production
filter rejects edges closer than `ROT_EST_MIN_PERIOD_US` and, once a turn has been
measured, within `ROT_EST_GUARD_SIXTEENTHS` sixteenths of the last accepted index.
Once locked, the index must also be within `ROT_EST_PHASE_SIXTEENTHS`
sixteenths of a turn of a predicted whole revolution. A rejected edge leaves the
scan and its timing reference alone. If the L still swaps sides, check for two
beam crossings per turn. Two evenly spaced pulses on every turn from startup
are indistinguishable from a rotor spinning twice as fast with a single index.

## Optional USB bench checks

Use `VMOJI_BOOT_MODE BOOT_BENCH` and `VMOJI_TELEMETRY 1`. Keep the motor off
and the RX output isolated as above. These checks are independent of the spin test.

Send commands with `verify_link.py` from `tools/dashboard` (see [Commands](commands.md)).
Throughout the bench checks, `send X` means running the following command.

```bash
.venv/bin/python verify_link.py --port /dev/ttyACM0 --command "X"
```

If the board isn't `/dev/ttyACM0`, `.venv/bin/python app.py --list-ports` shows its name.

## 0. Link

1. Power the Pico over USB. Before sending display commands, the **boot demo** walks every LED
   alone, row by row, and loops. That shows the board is alive.
2. `verify_link.py --port /dev/ttyACM0` (no command) must print `PASS`. If not, see
   [Troubleshooting](troubleshooting.md).

## 1. Static display

1. `send "G 1"`: the boot demo stops and the heart glyph appears, upright.
2. `send "S 2 3"`: the score digits appear and the activity pixel (bottom right) blinks.
3. `send "P"`: the display blanks and stays blank. The board must **not** reset (that
   would mean the watchdog fired). `send "P"` again resumes.
4. **Orientation:** run the pixel walk (dashboard *Pixel walk* panel, or
   `walk_pixels.py --port /dev/ttyACM0 --step`). The first LED (`r0 c0`) must be the
   physical top-left, then left to right and row by row downwards. If not, fix the order in
   [`vmoji-fw/board/board_pins.h`](../vmoji-fw/board/board_pins.h): `board_row_pins()` if it's upside down,
   `board_col_pins()` if it's mirrored.

## 2. Simulated POV (no spinning needed)

1. `send "M sim"`, then `send "V 1"` (the asymmetric L).
2. `send "?"`: expect `mode=sim`, with `rpm` and `period` at the fixed simulated rate
   (`ROTATION_SIM_RPM` in [`vmoji-fw/MAGIC_FLAGS.h`](../vmoji-fw/MAGIC_FLAGS.h)).
3. On a stationary board the two passes overlap in time. Expect an L on the left
   and its reflection on the right, with both feet near the bottom and both
   markers on the top row. Upside down means the row/height
   flip, `geometry_row_to_z()` in [`vmoji-fw/pov/geometry.h`](../vmoji-fw/pov/geometry.h), is wrong for this
   mount.
4. Optional, with a logic analyzer on a column GPIO: blank, settle
   (`MATRIX_BLANK_SETTLE_US`), then lit dwell, repeating once per mux step. A step lasts
   one turn divided by the steps per turn (`CODEC_WEIGHT_SUM` × `ANGULAR_SLICES`), to within
   a microsecond, and the steps of one turn add up to the turn exactly.

## 3. Real IR sync by hand

The cable carries the data, so the rotor can't spin at speed during these steps. You make the
index pulses by hand instead, and watch the *Flags* and *Rotor speed* readouts in the dashboard.

Hand pulses are irregular. Production firmware filters early repeats, rejects
off-phase pulses and reacquires after a sustained loss of sync (see
[`rotation_estimator.h`](../vmoji-fw/rotation/rotation_estimator.h)). For this section build with
`ROTATION_HAND_SPIN` set to 1 (in [`MAGIC_FLAGS.h`](../vmoji-fw/MAGIC_FLAGS.h), or
`-DROTATION_HAND_SPIN=1`), and set it back to 0 before spinning the rotor for real. Auto-show
stays off in that build, so the pulses never switch the mode on their own.
Send the commands first, then open the dashboard: two programs reading one port take bytes from
each other, and the mode stays set when `send` exits.

1. Wire the IR receiver to **GP13** (`INDEX_IR_GPIO`). The input has an internal pull-up and
   triggers on the falling edge. Power the IR LED only if you can keep the motor off and RX isolated.
2. `send "M pov"`, `send "V 1"`.
3. Pass a pencil through the IR beam in a steady rhythm. Each pulse should light
   `SYNC OK` for a moment and flash the display, whose image means nothing at this speed. No flash at all points to the wiring or
   the beam's alignment. Contact bounce shorter than `IR_REFRACTORY_US` is ignored.
4. Read the rotor speed, knowing how the firmware treats slow pulses:
   - a pause of more than `ROT_EST_LOSS_PERIODS` periods (at least `ROT_EST_LOSS_MIN_US`)
     drops sync, so an uneven rhythm makes `SYNC OK` flicker and the display blank between
     pulses;
   - gaps longer than `ROT_EST_MAX_PERIOD_US` (the 60 RPM floor) don't count towards the
     speed, so it stays at its starting value, `ROTATION_SIM_RPM`. The readout flashes that
     number between "no sync" warnings, and the plot draws it. **It is not a measurement.**

   The limits are in [`vmoji-fw/MAGIC_FLAGS.h`](../vmoji-fw/MAGIC_FLAGS.h). For a real rpm, keep
   a steady rhythm faster than one pulse a second.
5. Stop the pulses: within a few periods the display blanks and `SYNC OK` goes out.
6. The dashboard's *Flags* readout must not show `FIFO OVF` during normal operation.

## 4. Regression checks

- `send "M static"` returns to the static display.
- `send "V 0"` and `send "V 2"` switch to the cube and index-bar volumes (pov/sim).
- Bad input is rejected with an `ERR …` reply: `M nope`, `V 9`, `M simulate`.
