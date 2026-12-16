// Pure rotation period estimator — no GPIO or IRQ.
//
// rotation_sync.c wraps this with IR edges / sim ticks and a wall clock.
//
// Both builds accept turns from ROT_EST_MIN_PERIOD_US to ROT_EST_MAX_PERIOD_US
// (12000 down to 60 RPM) and declare sync lost after ROT_EST_LOSS_PERIODS
// periods without a pulse (rotation_estimator_loss_timeout_us), so the loss
// delay follows the speed instead of a fixed time.
//
// Two behaviours, chosen at build time by ROTATION_HAND_SPIN (MAGIC_FLAGS.h):
//
// * Production (0, the default): built for a motor. Require consistent
//   intervals before publishing an index. Discard early repeats and edges
//   outside a window around whole turns, including for phase and revolution
//   count. Average missed turns over the gap. In the underlying period
//   update a sample more than a quarter away from the estimate
//   is a glitch (a missed or doubled IR pulse: a rotor can't change speed
//   that much in one turn) and ignored for period estimation unless
//   ROT_EST_OUTLIERS_TO_ADOPT of them come in a row, which means the estimate
//   is what is wrong. Normal samples are averaged half and half, so a motor
//   speeding up or slowing down is tracked within a turn or two. After a sync
//   loss the last edge is forgotten, so the dropout gap is never taken for a
//   period, and the next real period replaces the estimate.
// * Bring-up (1): for a rotor turned by hand or a pencil through the beam
//   (docs/bring-up.md). Every sample within the accepted range counts, even the
//   gap across a sync loss (by hand, that gap is a period), and is averaged
//   3/4 old, 1/4 new.

#ifndef VMOJI_ROTATION_ESTIMATOR_H
#define VMOJI_ROTATION_ESTIMATOR_H

#include <stdbool.h>
#include <stdint.h>

#include "MAGIC_FLAGS.h"
#include "rotation_sync.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ROTATION_HAND_SPIN and the ROT_EST_* limits live in MAGIC_FLAGS.h. */

typedef struct {
    uint64_t candidate_us; /* unconfirmed index, never published */
    uint32_t candidate_period_us;
    unsigned consistent_intervals;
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

/** Raw IR/sim input. Only a confirmed index may start a scan. */
bool rotation_estimator_accept_index(RotationEstimator *e, uint64_t now_us);

/** Record an index edge at now_us. Updates EMA when the sample is in range.
 * False for a repeat edge: don't restart the scan or move the phase anchor. */
bool rotation_estimator_note_edge(RotationEstimator *e, uint64_t now_us);

/**
 * If sync was ok and now_us is past the loss window since last edge, clear
 * sync_ok. Returns true if sync was just lost.
 */
bool rotation_estimator_check_loss(RotationEstimator *e, uint64_t now_us);

/**
 * How long without an edge counts as a sync loss: ROT_EST_LOSS_PERIODS periods,
 * at least ROT_EST_LOSS_MIN_US; before the first measured period, the slowest
 * accepted turn (ROT_EST_MAX_PERIOD_US) plus a quarter.
 */
uint32_t rotation_estimator_loss_timeout_us(const RotationEstimator *e);

uint16_t rotation_estimator_rpm(const RotationEstimator *e);

RotationSnapshot rotation_estimator_snapshot(const RotationEstimator *e);

#ifdef __cplusplus
}
#endif

#endif  // VMOJI_ROTATION_ESTIMATOR_H
