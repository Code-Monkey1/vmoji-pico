#include "pov_runtime.h"

#include "MAGIC_FLAGS.h"
#include "animation.h"
#include "animation_blobs.h"
#include "autoshow.h"
#include "core1_cmd.h"
#include "pio_scan.h"
#include "pov_service.h"
#include "rotation_sync.h"
#include "telemetry.h"
#include "telemetry_flags.h"

#include "pico/multicore.h"
#include "pico/stdlib.h"
#include "hardware/sync.h"

#include <stdio.h>
#include <string.h>

/* POV_MAX_CLIPS and AUTOSHOW_AT_BOOT live in MAGIC_FLAGS.h. */

static PovService g_svc;
static AnimClip g_clips[POV_MAX_CLIPS];
static uint8_t g_clip_count;
static unsigned g_clip_rejects;
static Autoshow g_autoshow;
static volatile uint32_t g_core1_period_us = ROTATION_SIM_PERIOD_US;
static volatile uint32_t g_core1_edge_us;
static volatile bool g_core1_stop = true;
static volatile bool g_display_active;
static volatile bool g_fifo_overflow;
static bool g_fifo_ovf_logged;

/* Returns false if the word was dropped. */
static bool fifo_try_push(uint32_t cmd)
{
    if (multicore_fifo_wready()) {
        multicore_fifo_push_blocking(cmd);
        return true;
    }
    /* FIFO full: still publish stop via flag; count overflow. */
    g_fifo_overflow = true;
    for (int i = 0; i < 64; i++) {
        if (multicore_fifo_wready()) {
            multicore_fifo_push_blocking(cmd);
            return true;
        }
        tight_loop_contents();
    }
    return false;
}

static void plat_copy(void *dst, const void *src, size_t n)
{
    pio_scan_dma_copy(dst, src, n);
}

static void plat_blank(void)
{
    pio_scan_blank();
}

static void plat_signal_start(const PovScanStart *start)
{
    g_core1_stop = false;
    /* Period and edge travel in shared variables: if a newer start overwrites
     * them mid-read, the scan's timing is off for one turn, nothing worse. The
     * slot and generation travel in the FIFO word itself (core1_cmd.h), so
     * core 1 never scans one slot while reporting another. */
    g_core1_period_us = start->period_us;
    g_core1_edge_us = start->edge_us;
    __dmb();
    if (!fifo_try_push(core1_start_word(start->slot, start->gen))) {
        /* Core 1 will never see this revolution: count it as skipped, or
         * core 0 would keep protecting a slot core 1 never received. */
        pov_service_release_scan(&g_svc, start->gen);
    }
}

static void plat_signal_stop(void)
{
    g_core1_stop = true;
    __dmb();
    (void)fifo_try_push(CORE1_CMD_STOP); /* g_core1_stop above still stops it */
}

static void plat_note_scan(void)
{
    telemetry_note_scan();
}

static void plat_sync_reset(void)
{
    rotation_sync_reset();
}

static void plat_sync_set_sim(bool enabled)
{
    rotation_sync_set_sim(enabled);
}

static void plat_sync_service(void)
{
    rotation_sync_service();
}

static bool plat_sync_take_rev(RotationSnapshot *out)
{
    return rotation_sync_take_rev(out);
}

static bool plat_sync_take_lost(void)
{
    return rotation_sync_take_sync_lost();
}

static RotationSnapshot plat_sync_snapshot(void)
{
    return rotation_sync_snapshot();
}

static uint32_t plat_now_ms(void)
{
    return to_ms_since_boot(get_absolute_time());
}

static const PovPlatform g_plat = {
    .copy = plat_copy,
    .blank = plat_blank,
    .signal_start = plat_signal_start,
    .signal_stop = plat_signal_stop,
    .note_scan = plat_note_scan,
    .sync_reset = plat_sync_reset,
    .sync_set_sim = plat_sync_set_sim,
    .sync_service = plat_sync_service,
    .sync_take_rev = plat_sync_take_rev,
    .sync_take_lost = plat_sync_take_lost,
    .sync_snapshot = plat_sync_snapshot,
    .now_ms = plat_now_ms,
};

static bool core1_abort_check(void)
{
    return core1_should_abort(g_core1_stop, multicore_fifo_rvalid());
}

static void core1_entry(void)
{
    while (true) {
        uint32_t word = multicore_fifo_pop_blocking();
        uint32_t cmd = core1_word_cmd(word);
        uint32_t gen = core1_word_gen(word);

        /* Every START popped is released exactly once, with its own
         * generation, whether it is scanned or skipped. STOP scans nothing,
         * so it releases nothing. */
        if (cmd == CORE1_CMD_STOP || g_core1_stop) {
            pio_scan_blank();
            g_display_active = false;
            if (cmd == CORE1_CMD_START) {
                pov_service_release_scan(&g_svc, gen);
            }
            continue;
        }

        if (cmd != CORE1_CMD_START) {
            continue;
        }

        uint32_t period_us = g_core1_period_us;
        uint32_t edge_us = g_core1_edge_us;
        const VolumeScanlist *list = pov_service_list(&g_svc, core1_word_slot(word));
        if (list == NULL || period_us == 0) {
            pov_service_release_scan(&g_svc, gen);
            continue;
        }

        g_display_active = true;
        bool finished = pio_scan_run_rev(list, period_us, edge_us, &core1_abort_check);
        g_display_active = false;
        pov_service_release_scan(&g_svc, gen);

        if (!finished) {
            /* Pending FIFO word (START/STOP) — loop to pop it. */
            continue;
        }
    }
}

/* Parse every embedded animation once; a bad one is skipped (and counted). */
static void load_animations(void)
{
    g_clip_count = 0;
    g_clip_rejects = 0;
    for (unsigned i = 0; i < kAnimBlobCount; i++) {
        if (g_clip_count >= POV_MAX_CLIPS) {
            g_clip_rejects += kAnimBlobCount - i;
            break;
        }
        if (animation_parse(kAnimBlobs[i].data, kAnimBlobs[i].size,
                            &g_clips[g_clip_count]) == ANIM_OK) {
            g_clip_count++;
        } else {
            g_clip_rejects++;
        }
    }
}

void pov_runtime_init(void)
{
    pov_service_init(&g_svc, &g_plat);
    load_animations();
    pov_service_set_clips(&g_svc, g_clips, g_clip_count);
    /* Never in a hand-spin bring-up build: a steady pencil rhythm would
     * otherwise start the show and switch modes under the bring-up steps. */
    autoshow_init(&g_autoshow, AUTOSHOW_AT_BOOT != 0 && ROTATION_HAND_SPIN == 0);
    g_core1_period_us = ROTATION_SIM_PERIOD_US;
    g_core1_stop = true;
    g_display_active = false;
    g_fifo_overflow = false;
    g_fifo_ovf_logged = false;
}

void pov_runtime_start_core1(void)
{
    multicore_launch_core1(core1_entry);
}

void pov_runtime_set_mode(AppMode mode)
{
    pov_service_set_mode(&g_svc, mode);
}

AppMode pov_runtime_mode(void)
{
    return pov_service_mode(&g_svc);
}

void pov_runtime_set_volume(int volume_id)
{
    pov_service_set_volume(&g_svc, volume_id);
}

int pov_runtime_volume_id(void)
{
    return pov_service_volume_id(&g_svc);
}

void pov_runtime_request_rebake(void)
{
    pov_service_request_rebake(&g_svc);
}

void pov_runtime_service(void)
{
    if (g_fifo_overflow && !g_fifo_ovf_logged) {
        g_fifo_ovf_logged = true;
        telemetry_set_flag(VMOJI_FLAG_FIFO_OVF, true);
        telemetry_log("core1 FIFO overflow");
    }
    pov_service_service(&g_svc);
}

void pov_runtime_report_animations(void)
{
    char line[64];
    snprintf(line, sizeof(line), "animations: %u loaded, %u rejected", (unsigned)g_clip_count,
             g_clip_rejects);
    telemetry_log(line);
    /* Say why, for each reject: parsing again is cheap next to a boot. */
    for (unsigned i = 0; g_clip_rejects > 0 && i < kAnimBlobCount; i++) {
        AnimClip probe;
        AnimStatus st = animation_parse(kAnimBlobs[i].data, kAnimBlobs[i].size, &probe);
        if (st != ANIM_OK) {
            snprintf(line, sizeof(line), "animation %u rejected: %s", i, animation_status_str(st));
            telemetry_log(line);
        } else if (i >= POV_MAX_CLIPS) {
            snprintf(line, sizeof(line), "animation %u skipped: over POV_MAX_CLIPS", i);
            telemetry_log(line);
        }
    }
}

void pov_runtime_autoshow_service(void)
{
    if (autoshow_state(&g_autoshow) == AUTOSHOW_OFF) {
        return;
    }
    if (pov_service_mode(&g_svc) == APP_MODE_STATIC) {
        /* Nothing else reads the index in static mode; keep the estimator fed
         * so the snapshot below sees each revolution. */
        RotationSnapshot ignored;
        (void)rotation_sync_take_rev(&ignored);
    }
    RotationSnapshot rot = rotation_sync_snapshot();
    switch (autoshow_update(&g_autoshow, &rot, time_us_32())) {
    case AUTOSHOW_START:
        pov_service_set_mode(&g_svc, APP_MODE_POV);
        pov_service_play_all(&g_svc);
        telemetry_log("autoshow: rotor spinning, playing the animations");
        break;
    case AUTOSHOW_STOP:
        pov_service_stop_anim(&g_svc);
        pov_service_set_mode(&g_svc, APP_MODE_STATIC);
        telemetry_log("autoshow: rotor stopped");
        break;
    case AUTOSHOW_NONE:
        break;
    }
}

void pov_runtime_autoshow_off(void)
{
    autoshow_host_takeover(&g_autoshow);
}

void pov_runtime_autoshow_enable(void)
{
    autoshow_enable(&g_autoshow);
}

int pov_runtime_anim_count(void)
{
    return g_clip_count;
}

const char *pov_runtime_anim_name(int index)
{
    return (index >= 0 && index < g_clip_count) ? g_clips[index].name : NULL;
}

bool pov_runtime_play_anim(int index)
{
    return pov_service_play_anim(&g_svc, index);
}

bool pov_runtime_play_all(void)
{
    return pov_service_play_all(&g_svc);
}

void pov_runtime_stop_anim(void)
{
    pov_service_stop_anim(&g_svc);
}

int pov_runtime_anim_index(void)
{
    return pov_service_anim_index(&g_svc);
}

RotationSnapshot pov_runtime_rotation(void)
{
    return pov_service_rotation(&g_svc);
}

bool pov_runtime_display_active(void)
{
    return g_display_active || pov_service_display_active(&g_svc);
}
