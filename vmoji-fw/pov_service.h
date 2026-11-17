// Core-0 POV service FSM, injectable for host tests.
//
// Multicore / PIO live in pov_runtime.c behind PovPlatform hooks.

#ifndef VMOJI_POV_SERVICE_H
#define VMOJI_POV_SERVICE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "anim_player.h"
#include "animation.h"
#include "app_mode.h"
#include "rotation_sync.h"
#include "volume.h"
#include "volume_codec.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    void (*copy)(void *dst, const void *src, size_t n);
    void (*blank)(void);
    /**
     * Publish a stable scanlist pointer for core1; must outlive the rev.
     * edge_us is the index edge's timestamp (RotationSnapshot.edge_us): the
     * scan is scheduled from it, not from when this call happens.
     */
    void (*signal_start)(uint32_t period_us, uint32_t edge_us, const VolumeScanlist *list);
    void (*signal_stop)(void);
    void (*note_scan)(void);
    void (*sync_reset)(void);
    void (*sync_set_sim)(bool enabled);
    void (*sync_service)(void);
    bool (*sync_take_rev)(RotationSnapshot *out);
    /** Edge-triggered: true once after IR lock timeout. */
    bool (*sync_take_lost)(void);
    RotationSnapshot (*sync_snapshot)(void);
    /** Millisecond clock for animation timing; may be NULL (animations then freeze). */
    uint32_t (*now_ms)(void);
} PovPlatform;

typedef struct {
    VolumeBuffer volume;
    VolumeScanlist lists[2];
    uint8_t display_list;   /* latest complete bake */
    uint8_t busy_slot;      /* slot core1 may be reading */
    bool scan_busy;
    bool rebake_needed;
    bool display_active;
    bool core_stop;
    AppMode mode;
    int volume_id;
    /* What is shown: the animation player's frame when it is playing,
     * otherwise built-in volume `volume_id`. */
    AnimPlayer player;
    const PovPlatform *plat;
} PovService;

void pov_service_init(PovService *svc, const PovPlatform *plat);

void pov_service_set_mode(PovService *svc, AppMode mode);
AppMode pov_service_mode(const PovService *svc);

void pov_service_set_volume(PovService *svc, int volume_id);
int pov_service_volume_id(const PovService *svc);

void pov_service_request_rebake(PovService *svc);

/** The animations to choose from (parsed at boot); they must outlive the service. */
void pov_service_set_clips(PovService *svc, const AnimClip *clips, uint8_t count);

/** Loop animation `index` instead of the built-in volume. False if out of range. */
bool pov_service_play_anim(PovService *svc, int index);

/** Play every animation in turn. False if there are none. */
bool pov_service_play_all(PovService *svc);

/** Back to the built-in volume (pov_service_set_volume also does this). */
void pov_service_stop_anim(PovService *svc);

/** Index of the animation playing, or -1 when the built-in volume shows. */
int pov_service_anim_index(const PovService *svc);
const AnimPlayer *pov_service_player(const PovService *svc);

/** Core-0 tick: sync, bake, signal start or blank on sync loss. */
void pov_service_service(PovService *svc);

/**
 * Core1 finished or aborted a rev — free busy_slot for the next bake.
 * Safe to call from core1.
 */
void pov_service_release_scan(PovService *svc);

RotationSnapshot pov_service_rotation(const PovService *svc);
bool pov_service_display_active(const PovService *svc);
uint8_t pov_service_display_list(const PovService *svc);
uint8_t pov_service_busy_slot(const PovService *svc);
bool pov_service_scan_busy(const PovService *svc);
const VolumeScanlist *pov_service_list(const PovService *svc, uint8_t index);

#ifdef __cplusplus
}
#endif

#endif  // VMOJI_POV_SERVICE_H
