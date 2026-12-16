#include "pov_service.h"

#include "app_mode.h"
#include "core1_cmd.h"
#include "geometry.h"
#include "volumes_builtin.h"

#include <string.h>

/* Off-stack bake scratch: VolumeScanlist is ~3KB; Pico default stack is often 2KB. */
static VolumeScanlist g_bake_scratch;

/*
 * True when core 1 has finished every revolution except perhaps the newest.
 * Core 1 handles START words in order, so this means no older revolution's
 * slot is still being read: only busy_slot can be.
 */
static bool older_revolutions_released(const PovService *svc)
{
    uint32_t start = svc->start_gen;
    uint32_t done = svc->done_gen;
    return done == start || done == ((start - 1u) & CORE1_GEN_MASK);
}

static void bake_active_content(PovService *svc)
{
    /* Two STARTs in flight (core 1 still on revolution N-1 when N was
     * signalled): N-1's slot is busy_slot ^ 1, the one a bake would write.
     * Core 1 aborts N-1 within microseconds of N's START, so just try again on
     * the next pass rather than wait here. */
    if (!older_revolutions_released(svc)) {
        return;
    }
    VolumeFrame *frame = volume_inactive(&svc->volume);
    const AnimClip *clip = anim_player_clip(&svc->player);
    if (clip != NULL) {
        animation_decode_frame(clip, anim_player_frame(&svc->player), GEOMETRY_SPIN_CCW, frame);
    } else {
        volumes_builtin_draw(svc->volume_id, frame);
    }
    if (!clip && (svc->volume_id == 1 || svc->volume_id == 2)) {
        _Static_assert(ANGULAR_SLICES >= 4 && ANGULAR_SLICES % 2 == 0,
                       "Two-sided planes need an exact half turn");
        _Static_assert(POV_PLANE_REAR_TRIM_STEPS >= -CODEC_WEIGHT_SUM &&
                       POV_PLANE_REAR_TRIM_STEPS <= CODEC_WEIGHT_SUM, "Rear trim exceeds one slice");
        _Static_assert(POV_L_REAR_INSET_COLS == 0 || POV_L_REAR_INSET_COLS == 1,
                       "L inset must be zero or one column");
        volume_codec_bake_plane(frame, &g_bake_scratch, POV_PLANE_REAR_TRIM_STEPS,
                                svc->volume_id == 1 ? POV_L_REAR_INSET_COLS : 0);
    } else {
        volume_codec_bake(frame, &g_bake_scratch);
    }

    /* Never overwrite the slot core1 may still be scanning. */
    uint8_t slot;
    if (pov_service_scan_busy(svc)) {
        slot = (uint8_t)(svc->busy_slot ^ 1u);
    } else {
        slot = (uint8_t)(svc->display_list ^ 1u);
    }

    svc->plat->copy(&svc->lists[slot], &g_bake_scratch, sizeof(g_bake_scratch));
    volume_flip(&svc->volume);
    svc->display_list = slot;
    svc->rebake_needed = false;
}

static void stop_display(PovService *svc)
{
    svc->core_stop = true;
    svc->plat->signal_stop();
    svc->plat->blank();
    svc->display_active = false;
}

void pov_service_init(PovService *svc, const PovPlatform *plat)
{
    memset(svc, 0, sizeof(*svc));
    svc->plat = plat;
    volume_init(&svc->volume);
    svc->display_list = 0;
    svc->busy_slot = 0;
    svc->start_gen = 0;
    svc->done_gen = 0;
    svc->rebake_needed = true;
    svc->display_active = false;
    svc->core_stop = true;
    svc->mode = APP_MODE_STATIC;
    /* 0 wireframe cube, 1 asymmetric L, 2 index bar at θ=0 and half a turn later. */
    svc->volume_id = 1;
    anim_player_init(&svc->player, NULL, 0);
    bake_active_content(svc);
}

_Static_assert(VMOJI_BOOT_MODE >= BOOT_BENCH && VMOJI_BOOT_MODE <= BOOT_PLAYLIST,
               "Unknown VMOJI_BOOT_MODE");

void pov_service_boot(PovService *svc, int boot_mode)
{
    if (boot_mode == BOOT_BENCH) {
        return;
    }
    pov_service_set_mode(svc, APP_MODE_POV);
    /* Keep the L as a visible fallback if the selected clip is missing. */
    if (boot_mode == BOOT_PLAYLIST) {
        pov_service_play_all(svc);
    } else if (boot_mode == BOOT_CALIB) {
        for (int i = 0; i < svc->player.count; i++) {
            if (strcmp(svc->player.clips[i].name, "calib") == 0) {
                pov_service_play_anim(svc, i);
                break;
            }
        }
    } else if (boot_mode == BOOT_INDEX_BAR) {
        pov_service_set_volume(svc, 2);
    }
    /* Even an index arriving during startup must see the selected content. */
    bake_active_content(svc);
}

void pov_service_set_mode(PovService *svc, AppMode mode)
{
    if (mode == svc->mode) {
        return;
    }
    svc->mode = mode;
    svc->plat->sync_reset();

    if (mode == APP_MODE_STATIC) {
        stop_display(svc);
        svc->plat->sync_set_sim(false);
    } else if (mode == APP_MODE_SIM) {
        svc->core_stop = false;
        svc->plat->sync_set_sim(true);
    } else {
        svc->core_stop = false;
        svc->plat->sync_set_sim(false);
    }
    svc->rebake_needed = true;
}

AppMode pov_service_mode(const PovService *svc)
{
    return svc->mode;
}

void pov_service_set_volume(PovService *svc, int volume_id)
{
    if (volume_id < 0 || volume_id >= BUILTIN_VOLUME_COUNT) {
        return;
    }
    svc->volume_id = volume_id;
    anim_player_stop(&svc->player);
    svc->rebake_needed = true;
}

int pov_service_volume_id(const PovService *svc)
{
    return svc->volume_id;
}

void pov_service_request_rebake(PovService *svc)
{
    svc->rebake_needed = true;
}

static uint32_t now_ms(const PovService *svc)
{
    return svc->plat->now_ms != NULL ? svc->plat->now_ms() : 0u;
}

void pov_service_set_clips(PovService *svc, const AnimClip *clips, uint8_t count)
{
    anim_player_init(&svc->player, clips, count);
    svc->rebake_needed = true;
}

bool pov_service_play_anim(PovService *svc, int index)
{
    if (!anim_player_play(&svc->player, index, now_ms(svc))) {
        return false;
    }
    svc->rebake_needed = true;
    return true;
}

bool pov_service_play_all(PovService *svc)
{
    if (!anim_player_play_all(&svc->player, now_ms(svc))) {
        return false;
    }
    svc->rebake_needed = true;
    return true;
}

void pov_service_stop_anim(PovService *svc)
{
    if (anim_player_active(&svc->player)) {
        anim_player_stop(&svc->player);
        svc->rebake_needed = true;
    }
}

int pov_service_anim_index(const PovService *svc)
{
    return anim_player_clip_index(&svc->player);
}

const AnimPlayer *pov_service_player(const PovService *svc)
{
    return &svc->player;
}

void pov_service_release_scan(PovService *svc, uint32_t gen)
{
    svc->done_gen = gen & CORE1_GEN_MASK;
}

void pov_service_service(PovService *svc)
{
    if (svc->mode == APP_MODE_STATIC) {
        return;
    }

    if (svc->mode == APP_MODE_SIM) {
        svc->plat->sync_service();
    }

    /* IR timeout: must blank even when no new edge arrives. */
    if (svc->mode == APP_MODE_POV && svc->plat->sync_take_lost &&
        svc->plat->sync_take_lost()) {
        stop_display(svc);
        return;
    }

    /* Start the revolution before baking: a bake takes a while, and every
     * microsecond of delay here is steps core 1 has to skip (it schedules from
     * the edge time). The new bake shows from the next revolution. */
    RotationSnapshot snap;
    /* At most two outstanding STARTs, each with its own timing record.
     * A dropped command must never acknowledge another core's work. */
    if (svc->plat->sync_take_rev(&snap) && older_revolutions_released(svc)) {
        PovScanStart start = {
            .period_us = snap.period_us,
            .edge_us = snap.edge_us,
            .slot = svc->display_list,
            .list = &svc->lists[svc->display_list],
            .gen = (svc->start_gen + 1u) & CORE1_GEN_MASK,
        };
        if (svc->plat->signal_start(&start)) {
            svc->core_stop = false;
            svc->display_active = true;
            svc->busy_slot = start.slot;
            svc->start_gen = start.gen;
        }
    }

    /* A new animation frame is due: bake it (after the revolution start). */
    if (anim_player_update(&svc->player, now_ms(svc))) {
        svc->rebake_needed = true;
    }

    if (svc->rebake_needed) {
        bake_active_content(svc);
    }
}

RotationSnapshot pov_service_rotation(const PovService *svc)
{
    /* Always the live state: a snapshot kept from the last index pulse would report
     * sync_ok long after the pulses stopped. */
    return svc->plat->sync_snapshot();
}

bool pov_service_display_active(const PovService *svc)
{
    return svc->display_active;
}

uint8_t pov_service_display_list(const PovService *svc)
{
    return svc->display_list;
}

uint8_t pov_service_busy_slot(const PovService *svc)
{
    return svc->busy_slot;
}

bool pov_service_scan_busy(const PovService *svc)
{
    return svc->done_gen != svc->start_gen;
}

const VolumeScanlist *pov_service_list(const PovService *svc, uint8_t index)
{
    if (index > 1u) {
        return NULL;
    }
    return &svc->lists[index];
}
