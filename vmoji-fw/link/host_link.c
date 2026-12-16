#include "host_link.h"

#include <stdio.h>

#include "animation_table.h"
#include "commands.h"
#include "matrix.h"
#include "pico/stdio.h"
#include "pico/stdlib.h"
#include "pov_runtime.h"
#include "telemetry.h"
#include "uart_link.h"

/** Bytes taken from USB per pass, so a flood cannot monopolise the loop. */
#define STDIO_DRAIN_LIMIT 128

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

#if VMOJI_USB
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
#endif

static void update_pov_telemetry(void)
{
    RotationSnapshot rot = pov_runtime_rotation();
    AppMode mode = pov_runtime_mode();
    telemetry_set_pov(rot.rpm, rot.period_us, (uint8_t)mode,
                      (uint8_t)pov_runtime_volume_id());
    telemetry_set_flag(VMOJI_FLAG_SYNC_OK, rot.sync_ok);
    telemetry_set_flag(VMOJI_FLAG_SIM, mode == APP_MODE_SIM);
}

/** Log how many compiled-in animations loaded (call once telemetry is up). */
static void report_animations(void)
{
    unsigned loaded = (unsigned)pov_runtime_anim_count();
    unsigned rejected = kAnimTableCount - loaded;
    char line[64];
    snprintf(line, sizeof(line), "animations: %u loaded, %u rejected", loaded, rejected);
    telemetry_log(line);
    /* Say why, for each reject. */
    for (unsigned i = 0; rejected > 0 && i < kAnimTableCount; i++) {
        const char *why = animation_check(kAnimTable[i]);
        if (why != NULL) {
            snprintf(line, sizeof(line), "animation %u rejected: %s", i, why);
            telemetry_log(line);
        } else if (i >= POV_MAX_CLIPS) {
            snprintf(line, sizeof(line), "animation %u skipped: over POV_MAX_CLIPS", i);
            telemetry_log(line);
        }
    }
}

static bool fifo_overflow;
static bool fifo_ovf_logged;

void host_link_init(void)
{
    uart_link_init();
    telemetry_init();
    commands_init_default();
    telemetry_log("vmoji POV telemetry online");
    telemetry_send_identity();
    report_animations();
}

bool host_link_paused(void)
{
    return commands_scan_paused();
}

void host_link_poll(void)
{
    drain_uart_input();
#if VMOJI_USB
    drain_stdio_input();
#endif
}

void host_link_note_scan(void)
{
    telemetry_note_scan();
}

void host_link_fifo_overflow(void)
{
    fifo_overflow = true;
}

void host_link_autoshow(bool playing)
{
    telemetry_log(playing ? "autoshow: rotor spinning, playing the animations"
                          : "autoshow: rotor stopped");
}

void host_link_report(void)
{
    if (fifo_overflow && !fifo_ovf_logged) {
        fifo_ovf_logged = true;
        telemetry_set_flag(VMOJI_FLAG_FIFO_OVF, true);
        telemetry_log("core1 FIFO overflow");
    }
    update_pov_telemetry();
    telemetry_set_flag(VMOJI_FLAG_ACTIVITY, matrix_activity_pending());
    telemetry_set_framebuffer(matrix_framebuffer());
    telemetry_service();
}
