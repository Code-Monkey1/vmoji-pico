# Commands

Commands require `VMOJI_TELEMETRY 1` because replies use the telemetry stream.
Use `BOOT_BENCH` for USB testing. For a spinning display select the content
[at build time](bring-up.md#spin-test-without-a-cable).

The board accepts short ASCII command lines on USB and on UART0. Each line is one letter,
optionally followed by arguments, ending in `\n` (`\r` is ignored). The grammar is defined
in [`vmoji-fw/link/commands.h`](../vmoji-fw/link/commands.h), which wins if this page ever disagrees.

## Sending commands

Replies come back inside the binary telemetry stream, so a plain serial terminal shows
them mixed with binary noise. Use one of these instead:

```bash
cd tools/dashboard
.venv/bin/python verify_link.py --port /dev/ttyACM0 --command "?"      # one command
.venv/bin/python app.py                                                # the dashboard
```

The dashboard's control panel sends the common commands and logs every reply.

## Reference

| Command | Effect | Reply |
|---------|--------|-------|
| `S <0-9> <0-9>` | Show two score digits | `OK 2-3` |
| `H` | Heartbeat: blink the activity pixel | `OK heartbeat` |
| `G <id>` | Show a glyph (`id` from 0 to `GLYPH_COUNT`−1, in `matrix.h`) | `OK glyph 1` |
| `X <row> <col>` | Light one pixel alone (soldering check) | `OK pixel r3 c5 row=GP… col=GP…` |
| `D <us>` | Static-mode row dwell (`DWELL_MIN_US`–`DWELL_MAX_US`, in `commands.h`) | `OK dwell 400 us` |
| `B` | Blank the display | `OK blank` |
| `P` | Toggle pause: pausing blanks the display and stops scanning | `OK paused` / `OK running` |
| `Z` | Reset the telemetry counters | `OK counters cleared` |
| `M static\|pov\|sim` | Set the mode ([Architecture](architecture.md#modes)) | `OK mode pov` |
| `V <id>` | Pick a built-in volume for pov/sim (0 cube, 1 asymmetric L, 2 index bar); stops any animation | `OK volume 1 …` |
| `A <n>` or `A <name>` | Loop one embedded animation in pov/sim ([Animations](animations.md)) | `OK anim 2 heart` |
| `A all` | Play the playlist: each animation about `ANIM_PLAYLIST_SLOT_MS` (whole loops), skipping test patterns | `OK anim all (16)` |
| `A off` | Stop the animation: the built-in volume shows again | `OK anim off` |
| `A auto` | Hand the display back to auto-show (plays when the rotor spins up) | `OK anim auto: …` |
| `A` or `A ?` | List the animations, one `ANIM <n> <name>` line each | `OK 16 anims, playing …` |
| `?` | Report the current configuration (`anim` is −1 when none plays) | `CFG mode=… vol=… dwell=… paused=… rpm=… period=… anim=…` |
| `I` | Report firmware version and board id | `ID vmoji <version> sha=<git> board=<chip id>` |

A rejected command replies `ERR …` with the reason, for example `ERR dwell 50-5000`.
An unknown letter replies `ERR unknown`.

The **activity pixel** is the bottom-right LED (`ACTIVITY_PIXEL_ROW` and `ACTIVITY_PIXEL_COL`
in `matrix.c`). It blinks a few times after `H` or `S`, in static mode.

## Rules worth knowing

- **Display commands take over from the boot demo and from auto-show.** `S G X B P M V`
  and `A` (except its listing) stop the power-up animation and keep auto-show from switching
  modes, even if their arguments are rejected; `A auto` hands the display back. `H D Z ? I`
  and `A ?` leave both running, so a dashboard can connect and watch.
- **Animations need pov or sim mode.** `A` works in any mode, but only pov and sim scan the
  volume; in static mode the reply says so.
- **Lines are short.** A line longer than the firmware's buffer (`LINE_MAX` in
  `commands.c`) is rejected with `ERR line too long`.
- **Stale input is dropped.** A partial line followed by silence (`LINE_IDLE_RESET_US`) is
  discarded, so a stray byte cannot corrupt the next command.
- **Names match exactly.** `M pov` works; `M povx` and `M simulate` are rejected.
