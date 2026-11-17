// Pure rotation period estimator — no GPIO or IRQ.
//
// rotation_sync.c wraps this with IR edges / sim ticks and a wall clock.
//
// Two behaviours, chosen at build time by ROTATION_HAND_SPIN:
//
// * Production (0, the default): built for a motor. A sample more than a
//   quarter away from the estimate is a glitch (a missed or doubled IR pulse:
//   a rotor can't change speed that much in one turn) and is ignored, unless
//   ROT_EST_OUTLIERS_TO_ADOPT of them come in a row, which means the estimate
//   is what is wrong. Normal samples are averaged half and half, so a motor
//   speeding up or slowing down is tracked within a turn or two. After a sync
//   loss the last edge is forgotten, so the dropout gap is never taken for a
//   period, and the next real period replaces the estimate.
// * Bring-up (1): for a rotor turned by hand or a pencil through the beam
//   (docs/bring-up.md). Gaps up to ROT_EST_MAX_PERIOD_US count, even across a
//   sync loss, and everything is averaged 3/4 old, 1/4 new.

#ifndef VMOJI_ROTATION_ESTIMATOR_H
#define VMOJI_ROTATION_ESTIMATOR_H

#include <stdbool.h>
#include <stdint.h>

#include "rotation_sync.h"

#ifdef __cplusplus
extern "C" {
#endif

/** 1 only for bring-up by hand (see above); never for a spinning display. */
#ifndef ROTATION_HAND_SPIN
#define ROTATION_HAND_SPIN 0
#endif

/* Bring-up averaging: 3/4 old, 1/4 new. */
#define ROT_EST_EMA_NUM 3u
#define ROT_EST_EMA_DEN 4u
/** Shortest period accepted: 12000 RPM. Contact bounce is shorter. */
#define ROT_EST_MIN_PERIOD_US 5000u
/** Longest period accepted in bring-up (120 RPM). In production the limit is
 * ROT_EST_SYNC_LOSS_US (240 RPM): anything slower has already lost sync. */
#define ROT_EST_MAX_PERIOD_US 500000u
#define ROT_EST_SYNC_LOSS_US 250000u
/** Production: consecutive outliers that replace the estimate. */
#define ROT_EST_OUTLIERS_TO_ADOPT 3u

typedef struct {
    uint64_t last_edge_us;
    uint32_t period_us;
    uint32_t rev_count;
    bool sync_ok;
    bool sim;
    /* False until the first measured period since init/reset: that sample
     * replaces the default outright instead of being averaged with it. */
    bool seeded;
    /* ROTATION_HAND_SPIN at init; a field so host tests can run both. */
    bool hand_spin;
    uint8_t outliers; /* production: glitch samples in a row */
} RotationEstimator;

void rotation_estimator_init(RotationEstimator *e, uint32_t default_period_us);

void rotation_estimator_reset(RotationEstimator *e, uint32_t default_period_us);

void rotation_estimator_set_sim(RotationEstimator *e, bool sim,
                               uint32_t default_period_us);

/** Record an index edge at now_us. Updates EMA when the sample is in range. */
void rotation_estimator_note_edge(RotationEstimator *e, uint64_t now_us);

/**
 * If sync was ok and now_us is past the loss window since last edge, clear
 * sync_ok. Returns true if sync was just lost.
 */
bool rotation_estimator_check_loss(RotationEstimator *e, uint64_t now_us);

uint16_t rotation_estimator_rpm(const RotationEstimator *e);

RotationSnapshot rotation_estimator_snapshot(const RotationEstimator *e);

#ifdef __cplusplus
}
#endif

#endif  // VMOJI_ROTATION_ESTIMATOR_H
