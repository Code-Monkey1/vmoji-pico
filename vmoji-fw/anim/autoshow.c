#include "autoshow.h"

#include "rotation_estimator.h"

static void forget_spin(Autoshow *a)
{
    a->have_edge = false;
    a->last_period_us = 0;
    a->steady = 0;
    a->steady_us = 0;
    a->good_period_us = 0;
    a->slow_gaps = 0;
}

void autoshow_init(Autoshow *a, bool enabled)
{
    a->state = enabled ? AUTOSHOW_WAITING : AUTOSHOW_OFF;
    a->last_rev = 0;
    a->last_edge_us = 0;
    forget_spin(a);
}

static bool plausible(uint32_t period_us)
{
    return period_us >= ROT_EST_MIN_PERIOD_US && period_us <= ROT_EST_MAX_PERIOD_US;
}

static bool steady(uint32_t period_us, uint32_t previous_us)
{
    uint32_t diff = period_us > previous_us ? period_us - previous_us : previous_us - period_us;
    return previous_us != 0 && diff * 16u <= previous_us * AUTOSHOW_STEADY_SIXTEENTHS;
}

/* Silence that means the rotor stopped: a few periods, at least the minimum. */
static uint32_t stop_after_us(const Autoshow *a)
{
    /* The last plausible period, not the last sample: one missed pulse must
     * not shrink the window to the minimum and stop a slow show. */
    uint64_t t = (uint64_t)a->good_period_us * AUTOSHOW_STOP_PERIODS;
    return t < AUTOSHOW_STOP_MIN_US ? AUTOSHOW_STOP_MIN_US : (uint32_t)t;
}

static void note_edge(Autoshow *a, const RotationSnapshot *rot)
{
    bool consecutive = rot->rev_count - a->last_rev == 1u;
    a->last_rev = rot->rev_count;
    if (a->have_edge && consecutive) {
        uint32_t period = rot->edge_us - a->last_edge_us;
        if (plausible(period) && steady(period, a->last_period_us)) {
            if (a->steady < 0xFFu) {
                a->steady++;
            }
            if (a->steady_us < 0x80000000u) {
                a->steady_us += period;
            }
        } else {
            a->steady = 0;
            a->steady_us = 0;
        }
        a->last_period_us = plausible(period) ? period : 0;
        if (plausible(period)) {
            a->good_period_us = period;
        }
        /* Turns slower than the display works at (ROT_EST_MAX_PERIOD_US):
         * one is a missed pulse, two in a row a rotor coasting to a stop. */
        if (period > ROT_EST_MAX_PERIOD_US) {
            if (a->slow_gaps < 0xFFu) {
                a->slow_gaps++;
            }
        } else {
            a->slow_gaps = 0;
        }
    } else {
        /* First edge, or edges were missed: start counting afresh. */
        a->steady = 0;
        a->steady_us = 0;
        a->last_period_us = 0;
    }
    a->last_edge_us = rot->edge_us;
    a->have_edge = true;
}

AutoshowAction autoshow_update(Autoshow *a, const RotationSnapshot *rot, uint32_t now_us)
{
    if (a->state == AUTOSHOW_OFF) {
        a->last_rev = rot->rev_count;
        return AUTOSHOW_NONE;
    }
    if (rot->sim) {
        /* A simulated index is not a spinning rotor. */
        a->last_rev = rot->rev_count;
        forget_spin(a);
        return AUTOSHOW_NONE;
    }
    if (rot->rev_count != a->last_rev) {
        note_edge(a, rot);
    }

    if (a->state == AUTOSHOW_WAITING) {
        /* `steady` counts periods that matched the one before, so LOCK_REVS
         * steady periods need LOCK_REVS + 2 edges. A slow rotor gets there on
         * time instead: AUTOSHOW_LOCK_MS of steady turns, a few at least. */
        bool by_count = a->steady >= AUTOSHOW_LOCK_REVS;
        bool by_time = a->steady >= AUTOSHOW_LOCK_MIN_REVS &&
                       a->steady_us >= AUTOSHOW_LOCK_MS * 1000u;
        if (by_count || by_time) {
            a->state = AUTOSHOW_SHOWING;
            return AUTOSHOW_START;
        }
        return AUTOSHOW_NONE;
    }

    /* SHOWING */
    if ((a->have_edge && (uint32_t)(now_us - a->last_edge_us) > stop_after_us(a)) ||
        a->slow_gaps >= 2u) {
        a->state = AUTOSHOW_WAITING;
        forget_spin(a);
        return AUTOSHOW_STOP;
    }
    return AUTOSHOW_NONE;
}

void autoshow_host_takeover(Autoshow *a)
{
    a->state = AUTOSHOW_OFF;
    forget_spin(a);
}

void autoshow_enable(Autoshow *a)
{
    if (a->state == AUTOSHOW_OFF) {
        a->state = AUTOSHOW_WAITING;
        forget_spin(a);
    }
}

AutoshowState autoshow_state(const Autoshow *a)
{
    return a->state;
}
