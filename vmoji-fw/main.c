// vmoji: volumetric POV display on the RP2040.
//
// This file is only the wiring. Core 0 owns optional commands and telemetry, rotation sync
// and volume bake. The scan depends on the mode: in static mode (bench boot)
// core 0 scans the matrix itself, via matrix_refresh(); in pov and sim
// modes core 1 runs the timer-paced parallel GPIO scan. The loop below
// is deliberately short enough to read in one go — boot demo frame (if due),
// scan (or POV service), drain input, auto-show, report, kick the watchdog — because that
// shape is the timing contract the whole instrument is built to measure.

#include "MAGIC_FLAGS.h"
#include "boot_demo.h"
#include "host_link.h"
#include "hardware/watchdog.h"
#include "matrix.h"
#include "pico/stdlib.h"
#include "pico/time.h"
#include "pio_scan.h"
#include "pov_runtime.h"
#include "rotation_sync.h"
#include "app_mode.h"

/* Generous next to a ~3 ms scan: long enough that a slow interval is never
 * mistaken for a hang, short enough that a real lockup recovers on its own. */
#define WATCHDOG_TIMEOUT_MS 2000

/* On the bench, what the matrix plays from power-up until the host sends a display command:
 * VMOJI_BOOT_DEMO in MAGIC_FLAGS.h. */
static const BootDemoId kBootDemo = VMOJI_BOOT_DEMO;

static const BootDemoDisplay kBootDemoDisplay = {
    .draw_pixel = matrix_draw_pixel,
    .clear = matrix_clear,
};

/* Bench demo or host control can switch modes during a run. */
static void service_bench(void)
{
    /* Only touches the framebuffer, at most once per frame period: the
     * scan below keeps its timing. */
    if (VMOJI_BOOT_MODE == BOOT_BENCH) {
        boot_demo_service(time_us_64());
    }
    if (!host_link_paused()) {
        if (pov_runtime_mode() == APP_MODE_STATIC) {
            matrix_refresh();
            host_link_note_scan();
        } else {
            pov_runtime_service();
        }
    }

    host_link_poll();
    /* After the commands, so a host's display command wins this pass. */
    pov_runtime_autoshow_service();
    host_link_report();
}

int main(void)
{
    pio_scan_init();
    matrix_init();
    rotation_sync_init();
    pov_runtime_init();
    pov_runtime_start_core1();

    host_link_init();
    if (VMOJI_BOOT_MODE == BOOT_BENCH) {
        boot_demo_start(kBootDemo, &kBootDemoDisplay, time_us_64());
    }

    /* Pause while a debugger has the core halted, so single-stepping does not
     * look like a firmware hang and trigger a reset. */
    watchdog_enable(WATCHDOG_TIMEOUT_MS, true);

    while (true) {
        if (VMOJI_BOOT_MODE == BOOT_BENCH || VMOJI_TELEMETRY) {
            service_bench();
        } else {
            pov_runtime_service();
        }
        watchdog_update();
    }
}
