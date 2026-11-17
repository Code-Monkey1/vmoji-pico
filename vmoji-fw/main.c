// vmoji: volumetric POV display on the RP2040.
//
// This file is only the wiring. Core 0 owns commands, telemetry, rotation sync
// and volume bake. The scan depends on the mode: in static mode (the boot
// default) core 0 scans the matrix itself, via matrix_refresh(); in pov and sim
// modes core 1 runs the timer-paced parallel GPIO scan. The loop below
// is deliberately short enough to read in one go — boot demo frame (if due),
// scan (or POV service), drain input, auto-show, report, kick the watchdog — because that
// shape is the timing contract the whole instrument is built to measure.

#include <stdio.h>

#include "MAGIC_FLAGS.h"
#include "boot_demo.h"
#include "commands.h"
#include "hardware/watchdog.h"
#include "matrix.h"
#include "pico/stdio.h"
#include "pico/stdlib.h"
#include "pico/time.h"
#include "pio_scan.h"
#include "pov_runtime.h"
#include "rotation_sync.h"
#include "telemetry.h"
#include "uart_link.h"
#include "app_mode.h"

/* Generous next to a ~3 ms scan: long enough that a slow interval is never
 * mistaken for a hang, short enough that a real lockup recovers on its own. */
#define WATCHDOG_TIMEOUT_MS 2000

/** Bytes taken from USB per pass, so a flood cannot monopolise the loop. */
#define STDIO_DRAIN_LIMIT 128

/* What the matrix plays from power-up until the host sends a display command:
 * VMOJI_BOOT_DEMO in MAGIC_FLAGS.h. */
static const BootDemoId kBootDemo = VMOJI_BOOT_DEMO;

static const BootDemoDisplay kBootDemoDisplay = {
    .draw_pixel = matrix_draw_pixel,
    .clear = matrix_clear,
};

static void drain_uart_input(void)
{
    uint8_t ch;
    while (uart_link_pop(&ch)) {
        commands_feed_byte(ch);
    }

    /* Move the interrupt handler's observations into telemetry from here, so
     * the ISR itself never reaches into the emitter. */
    bool overrun = false;
    uint32_t new_bytes = 0;
    uart_link_drain_stats(&overrun, &new_bytes);
    if (overrun) {
        telemetry_set_flag(VMOJI_FLAG_OVERRUN, true);
    }
    if (new_bytes > 0) {
        telemetry_note_rx_bytes(new_bytes);
    }
}

/** USB CDC (/dev/ttyACM0): the same command lines as UART0. */
static void drain_stdio_input(void)
{
    for (int n = 0; n < STDIO_DRAIN_LIMIT; n++) {
        int c = getchar_timeout_us(0);
        if (c == PICO_ERROR_TIMEOUT) {
            break;
        }
        if (c < 0 || c > 255) {
            continue;
        }
        telemetry_note_rx_bytes(1);
        commands_feed_byte((uint8_t)c);
    }
}

static void update_pov_telemetry(void)
{
    RotationSnapshot rot = pov_runtime_rotation();
    AppMode mode = pov_runtime_mode();
    telemetry_set_pov(rot.rpm, rot.period_us, (uint8_t)mode,
                      (uint8_t)pov_runtime_volume_id());
    telemetry_set_flag(VMOJI_FLAG_SYNC_OK, rot.sync_ok);
    telemetry_set_flag(VMOJI_FLAG_SIM, mode == APP_MODE_SIM);
}

int main(void)
{
    stdio_init_all();
    uart_link_init();

    pio_scan_init();
    matrix_init();
    rotation_sync_init();
    pov_runtime_init();
    pov_runtime_start_core1();

    telemetry_init();
    commands_init_default();
    telemetry_log("vmoji POV telemetry online");
    telemetry_send_identity();
    pov_runtime_report_animations();

    boot_demo_start(kBootDemo, &kBootDemoDisplay, time_us_64());

    /* Pause while a debugger has the core halted, so single-stepping does not
     * look like a firmware hang and trigger a reset. */
    watchdog_enable(WATCHDOG_TIMEOUT_MS, true);

    while (true) {
        AppMode mode = pov_runtime_mode();

        /* Only touches the framebuffer, at most once per frame period: the
         * scan below keeps its timing. */
        boot_demo_service(time_us_64());

        if (!commands_scan_paused()) {
            if (mode == APP_MODE_STATIC) {
                matrix_refresh();
                telemetry_note_scan();
            } else {
                pov_runtime_service();
            }
        }

        drain_uart_input();
        drain_stdio_input();
        /* After the commands, so a host's display command wins this pass. */
        pov_runtime_autoshow_service();
        update_pov_telemetry();
        telemetry_set_flag(VMOJI_FLAG_ACTIVITY, matrix_activity_pending());
        telemetry_set_framebuffer(matrix_framebuffer());
        telemetry_service();
        watchdog_update();
    }
}
