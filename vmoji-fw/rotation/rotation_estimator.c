#include "rotation_estimator.h"

uint16_t rotation_estimator_rpm(const RotationEstimator *e)
{
    if (e->period_us == 0) {
        return 0;
    }
    uint32_t rpm = 60000000u / e->period_us;
    return rpm > 0xFFFFu ? 0xFFFFu : (uint16_t)rpm;
}

void rotation_estimator_init(RotationEstimator *e, uint32_t default_period_us)
{
    e->last_edge_us = 0;
    e->period_us = default_period_us;
    e->rev_count = 0;
    e->sync_ok = false;
    e->sim = false;
    e->candidate_us = 0;
    e->candidate_period_us = 0;
    e->consistent_intervals = 0;
    e->seeded = false;
    e->hand_spin = ROTATION_HAND_SPIN != 0;
    e->outliers = 0;
}

void rotation_estimator_reset(RotationEstimator *e, uint32_t default_period_us)
{
    e->last_edge_us = 0;
    e->period_us = default_period_us;
    e->sync_ok = false;
    e->candidate_us = 0;
    e->candidate_period_us = 0;
    e->consistent_intervals = 0;
    e->seeded = false;
    e->outliers = 0;
    /* rev_count preserved across reset so hosts can see activity */
}

void rotation_estimator_set_sim(RotationEstimator *e, bool sim,
                               uint32_t default_period_us)
{
    e->sim = sim;
    e->sync_ok = false;
    e->candidate_us = 0;
    e->candidate_period_us = 0;
    e->consistent_intervals = 0;
    e->seeded = false;
    e->last_edge_us = 0;
    if (sim) {
        e->period_us = default_period_us;
    }
}

_Static_assert(ROT_EST_LOCK_INTERVALS >= 3, "A split turn can mimic two intervals");
_Static_assert(ROT_EST_PHASE_SIXTEENTHS < 8, "Half-turn pulses must be rejected");

/* Consistent intervals establish the phase. A short echo can itself
 * be a plausible period at low RPM, so don't let it arm the loss timer.
 * Keep the first edge of a close pair, including during acquisition. */
static bool acquire_index(RotationEstimator *e, uint64_t now)
{
    uint64_t gap = now - e->candidate_us;
    uint32_t previous = e->candidate_period_us;
    if (!e->candidate_us || gap > ROT_EST_MAX_PERIOD_US) {
        e->candidate_us = now;
        e->candidate_period_us = 0;
        e->consistent_intervals = 0;
        return false;
    }
    if (gap < ROT_EST_MIN_PERIOD_US ||
        gap < previous * ROT_EST_GUARD_SIXTEENTHS / 16u) {
        return false;
    }
    uint32_t sample = (uint32_t)gap;
    uint32_t diff = sample > previous ? sample - previous : previous - sample;
    if (previous && diff <= previous * ROT_EST_PHASE_SIXTEENTHS / 16u) {
        if (++e->consistent_intervals < ROT_EST_LOCK_INTERVALS) {
            e->candidate_us = now;
            e->candidate_period_us = sample;
            return false;
        }
        e->last_edge_us = e->candidate_us;
        e->candidate_us = 0;
        e->candidate_period_us = 0;
        e->consistent_intervals = 0;
        return rotation_estimator_note_edge(e, now);
    }
    e->consistent_intervals = 1;
    /* If the previous interval was an echo, combine the split turn. */
    if (previous < sample * ROT_EST_GUARD_SIXTEENTHS / 16u &&
        previous + sample <= ROT_EST_MAX_PERIOD_US) {
        sample += previous;
    }
    e->candidate_us = now;
    e->candidate_period_us = sample;
    return false;
}

bool rotation_estimator_accept_index(RotationEstimator *e, uint64_t now)
{
    if (e->hand_spin || e->sim) {
        return rotation_estimator_note_edge(e, now);
    }
    if (!e->seeded) {
        return acquire_index(e, now);
    }
    uint64_t elapsed = now - e->last_edge_us;
    if (elapsed > rotation_estimator_loss_timeout_us(e)) {
        return false; /* let the loss poll blank and restart acquisition */
    }
    /* Accept a missed turn only near a whole multiple of the period.
     * Never change the phase anchor on a reflection half a turn later. */
    uint32_t p = e->period_us;
    uint32_t turns = ((uint32_t)elapsed + p / 2u) / p;
    uint32_t expected = turns * p;
    uint32_t error = elapsed > expected ? elapsed - expected : expected - elapsed;
    if (!turns || error > p * ROT_EST_PHASE_SIXTEENTHS / 16u) {
        return false;
    }
    /* Validate before moving the anchor, including near either RPM limit. */
    uint32_t sample = (uint32_t)elapsed / turns;
    if (sample < ROT_EST_MIN_PERIOD_US || sample > ROT_EST_MAX_PERIOD_US) {
        return false;
    }
    /* Don't adopt a multiple as the new period after repeated misses. */
    e->last_edge_us = now - sample;
    return rotation_estimator_note_edge(e, now);
}

bool rotation_estimator_note_edge(RotationEstimator *e, uint64_t now_us)
{
    if (e->last_edge_us != 0) {
        uint64_t elapsed = now_us - e->last_edge_us;
        /* A second falling edge a few degrees later used to draw slice zero
         * twice even when the period estimator ignored the short sample.
         * Keep the original edge for both timing and the next measurement. */
        if (!e->hand_spin && !e->sim &&
            (elapsed < ROT_EST_MIN_PERIOD_US ||
             (e->seeded && elapsed < e->period_us * ROT_EST_GUARD_SIXTEENTHS / 16u))) {
            return false;
        }
        if (elapsed >= ROT_EST_MIN_PERIOD_US && elapsed <= ROT_EST_MAX_PERIOD_US) {
            uint32_t sample = (uint32_t)elapsed;
            /* The first real sample replaces the default. Averaging it in left
             * the estimate (and so the image's angular scale) wrong for about
             * ten revolutions after every mode change: at 1400 RPM the first
             * scan was stretched by 30 %. */
            if (!e->seeded || e->period_us == 0) {
                e->period_us = sample;
                e->seeded = true;
                e->outliers = 0;
            } else if (e->hand_spin) {
                e->period_us =
                    (e->period_us * ROT_EST_EMA_NUM + sample) / ROT_EST_EMA_DEN;
            } else {
                uint32_t diff = sample > e->period_us ? sample - e->period_us
                                                      : e->period_us - sample;
                if (diff > e->period_us / 4u) {
                    /* A glitch, unless it keeps happening. */
                    if (++e->outliers >= ROT_EST_OUTLIERS_TO_ADOPT) {
                        e->period_us = sample;
                        e->outliers = 0;
                    }
                } else {
                    e->outliers = 0;
                    e->period_us = (e->period_us + sample) / 2u;
                }
            }
        }
    }
    e->last_edge_us = now_us;
    e->rev_count++;
    e->sync_ok = true;
    return true;
}

uint32_t rotation_estimator_loss_timeout_us(const RotationEstimator *e)
{
    if (!e->seeded) {
        /* No period measured yet: wait for the slowest accepted turn, with a
         * quarter of margin so a jittery turn at the floor isn't lost. */
        return ROT_EST_MAX_PERIOD_US + ROT_EST_MAX_PERIOD_US / 4u;
    }
    uint64_t t = (uint64_t)e->period_us * ROT_EST_LOSS_PERIODS;
    return t < ROT_EST_LOSS_MIN_US ? ROT_EST_LOSS_MIN_US : (uint32_t)t;
}

bool rotation_estimator_check_loss(RotationEstimator *e, uint64_t now_us)
{
    if (!e->sync_ok || e->sim) {
        return false;
    }
    if (e->last_edge_us != 0 &&
        (now_us - e->last_edge_us) > rotation_estimator_loss_timeout_us(e)) {
        e->sync_ok = false;
        /* Production: the first edge after a loss only re-arms (the gap is a
         * dropout, not a period) and the next period replaces the estimate.
         * Bring-up keeps the edge: by hand, that gap is the period. */
        if (!e->hand_spin) {
            e->last_edge_us = 0;
            e->seeded = false;
            e->outliers = 0;
        }
        return true;
    }
    return false;
}

RotationSnapshot rotation_estimator_snapshot(const RotationEstimator *e)
{
    RotationSnapshot s;
    s.period_us = e->period_us;
    s.rev_count = e->rev_count;
    s.rpm = rotation_estimator_rpm(e);
    s.sync_ok = e->sync_ok || e->sim;
    s.sim = e->sim;
    s.edge_us = (uint32_t)e->last_edge_us;
    return s;
}
