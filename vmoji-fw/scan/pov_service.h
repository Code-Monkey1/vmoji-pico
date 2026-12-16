// Core-0 POV service FSM, injectable for host tests.
//
// Multicore and the scanner live in pov_runtime.c behind PovPlatform hooks.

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

/** One revolution handed to core 1. */
typedef struct {
    uint32_t period_us;
    /** The index edge's timestamp (RotationSnapshot.edge_us): the scan is
     * scheduled from it, not from when the start is signalled. */
    uint32_t edge_us;
    /** Slot of svc->lists to scan, and that slot's address. */
    uint8_t slot;
    const VolumeScanlist *list;
    /** Revolution number (masked by CORE1_GEN_MASK); core 1 hands it back to
     * pov_service_release_scan when it is done with this revolution. */
    uint32_t gen;
} PovScanStart;

typedef struct {
    void (*copy)(void *dst, const void *src, size_t n);
    void (*blank)(void);
    /** Hand a revolution to core 1; false if dropped. The list must outlive an accepted revolution. */
    bool (*signal_start)(const PovScanStart *start);
    void (*signal_stop)(void);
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
    /* Core 1 is busy while the last revolution started (start_gen, written by
     * core 0 only) is not the last one it finished (done_gen, written by core
     * 1 only). One writer each, so a late release for an older revolution can
     * never mark a newer one finished (it used to clear a shared flag). */
    volatile uint32_t start_gen;
    volatile uint32_t done_gen;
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

/** Select VMOJI_BOOT_MODE after registering the clips, before core 1 starts. */
void pov_service_boot(PovService *svc, int boot_mode);

void pov_service_set_mode(PovService *svc, AppMode mode);
AppMode pov_service_mode(const PovService *svc);

void pov_service_set_volume(PovService *svc, int volume_id);
int pov_service_volume_id(const PovService *svc);

void pov_service_request_rebake(PovService *svc);

/** The animations to choose from (checked at boot); they must outlive the service. */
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
 * Core 1 finished, aborted or skipped revolution `gen` (PovScanStart.gen):
 * once it is the latest one started, busy_slot is free for the next bake.
 * Safe to call from core 1.
 */
void pov_service_release_scan(PovService *svc, uint32_t gen);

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
