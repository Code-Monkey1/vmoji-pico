#include "test_harness.h"

#include "autoshow.h"
#include "rotation_estimator.h"

static RotationSnapshot g_rot;
static uint32_t g_now;

/* One index pulse `period` after the last one, then an update right after it. */
static AutoshowAction pulse(Autoshow *a, uint32_t period)
{
    g_now += period;
    g_rot.rev_count++;
    g_rot.edge_us = g_now;
    return autoshow_update(a, &g_rot, g_now + 50u);
}

static int pulses_until_start(Autoshow *a, uint32_t period, int max)
{
    for (int i = 1; i <= max; i++) {
        if (pulse(a, period) == AUTOSHOW_START) {
            return i;
        }
    }
    return -1;
}

static void reset(void)
{
    g_rot = (RotationSnapshot){0};
    g_now = 1000u;
}

static void test_starts_after_a_steady_spin(void)
{
    reset();
    Autoshow a;
    autoshow_init(&a, true);
    TEST_CHECK_EQ_INT(autoshow_state(&a), AUTOSHOW_WAITING);
    /* First edge has no period; the second gives one; each later steady one counts. */
    int n = pulses_until_start(&a, 42857u, 40);
    TEST_CHECK_EQ_INT(n, (int)AUTOSHOW_LOCK_REVS + 2);
    TEST_CHECK_EQ_INT(autoshow_state(&a), AUTOSHOW_SHOWING);
    /* Further pulses keep it showing, with no repeated START. */
    TEST_CHECK_EQ_INT(pulse(&a, 42857u), AUTOSHOW_NONE);
}

static void test_spin_up_is_not_steady(void)
{
    reset();
    Autoshow a;
    autoshow_init(&a, true);
    /* Accelerating by 20 % per turn: never steady. */
    uint32_t period = 400000u;
    for (int i = 0; i < 12; i++) {
        TEST_CHECK_EQ_INT(pulse(&a, period), AUTOSHOW_NONE);
        period = period * 5u / 6u;
    }
    /* Then it settles and starts. */
    TEST_CHECK(pulses_until_start(&a, 60000u, 40) > 0);
}

static void test_implausible_periods_never_start(void)
{
    reset();
    Autoshow a;
    autoshow_init(&a, true);
    /* Contact bounce faster than any real rotor (2 ms) ... */
    TEST_CHECK_EQ_INT(pulses_until_start(&a, 2000u, 40), -1);
    /* ... or a hand turning it slower than the estimator accepts. */
    TEST_CHECK_EQ_INT(pulses_until_start(&a, ROT_EST_MAX_PERIOD_US + 200000u, 40), -1);
}

static void test_missed_revolutions_restart_the_count(void)
{
    reset();
    Autoshow a;
    autoshow_init(&a, true);
    for (int i = 0; i < 10; i++) {
        pulse(&a, 50000u);
    }
    /* Two revolutions in one update: the period between edges is unknown. */
    g_now += 100000u;
    g_rot.rev_count += 2;
    g_rot.edge_us = g_now;
    autoshow_update(&a, &g_rot, g_now);
    TEST_CHECK_EQ_INT(pulses_until_start(&a, 50000u, 40), (int)AUTOSHOW_LOCK_REVS + 1);
}

static void test_stops_when_the_rotor_stops(void)
{
    reset();
    Autoshow a;
    autoshow_init(&a, true);
    TEST_CHECK(pulses_until_start(&a, 50000u, 40) > 0);
    uint32_t last = g_now;
    /* At 50 ms a turn, 3 periods is under the minimum: the minimum applies. */
    TEST_CHECK_EQ_INT(autoshow_update(&a, &g_rot, last + AUTOSHOW_STOP_MIN_US), AUTOSHOW_NONE);
    TEST_CHECK_EQ_INT(autoshow_update(&a, &g_rot, last + AUTOSHOW_STOP_MIN_US + 1u),
                      AUTOSHOW_STOP);
    TEST_CHECK_EQ_INT(autoshow_state(&a), AUTOSHOW_WAITING);
    TEST_CHECK_EQ_INT(autoshow_update(&a, &g_rot, last + 2u * AUTOSHOW_STOP_MIN_US),
                      AUTOSHOW_NONE);
    /* And it can start again on the next spin. */
    g_now += AUTOSHOW_STOP_MIN_US * 2u;
    TEST_CHECK(pulses_until_start(&a, 50000u, 40) > 0);
}

static void test_host_takeover_and_reenable(void)
{
    reset();
    Autoshow a;
    autoshow_init(&a, true);
    for (int i = 0; i < 6; i++) {
        pulse(&a, 50000u);
    }
    autoshow_host_takeover(&a);
    TEST_CHECK_EQ_INT(autoshow_state(&a), AUTOSHOW_OFF);
    TEST_CHECK_EQ_INT(pulses_until_start(&a, 50000u, 40), -1);
    autoshow_enable(&a);
    TEST_CHECK_EQ_INT(autoshow_state(&a), AUTOSHOW_WAITING);
    TEST_CHECK_EQ_INT(pulses_until_start(&a, 50000u, 40), (int)AUTOSHOW_LOCK_REVS + 2);
    /* Enabling while showing changes nothing. */
    autoshow_enable(&a);
    TEST_CHECK_EQ_INT(autoshow_state(&a), AUTOSHOW_SHOWING);
    /* A host taking over while showing stops reacting (no STOP either: the host
     * already chose what to show). */
    autoshow_host_takeover(&a);
    TEST_CHECK_EQ_INT(autoshow_update(&a, &g_rot, g_now + 10u * AUTOSHOW_STOP_MIN_US),
                      AUTOSHOW_NONE);

    Autoshow off;
    autoshow_init(&off, false);
    TEST_CHECK_EQ_INT(autoshow_state(&off), AUTOSHOW_OFF);
}

static void test_ignores_the_simulated_index(void)
{
    reset();
    Autoshow a;
    autoshow_init(&a, true);
    g_rot.sim = true;
    TEST_CHECK_EQ_INT(pulses_until_start(&a, 60000u, 40), -1);
}

static void test_clock_wrap(void)
{
    reset();
    g_now = 0xFFFFFFFFu - 200000u;
    Autoshow a;
    autoshow_init(&a, true);
    TEST_CHECK_EQ_INT(pulses_until_start(&a, 45000u, 40), (int)AUTOSHOW_LOCK_REVS + 2);
}

static void test_slow_rotor(void)
{
    /* 60 RPM: starts on time (about AUTOSHOW_LOCK_MS of steady turns, with a
     * few at least), long before twelve turns. */
    reset();
    Autoshow a;
    autoshow_init(&a, true);
    int n = pulses_until_start(&a, 1000000u, 40);
    TEST_CHECK(n > 0 && n < (int)AUTOSHOW_LOCK_REVS);
    TEST_CHECK(n >= (int)AUTOSHOW_LOCK_MIN_REVS + 2);
    /* The stop window follows the period: 3 s of silence, not 0.5 s. */
    uint32_t last = g_now;
    TEST_CHECK_EQ_INT(autoshow_update(&a, &g_rot, last + 2500000u), AUTOSHOW_NONE);
    /* One missed pulse (a 2 s gap) does not stop the show... */
    TEST_CHECK_EQ_INT(pulse(&a, 2000000u), AUTOSHOW_NONE);
    TEST_CHECK_EQ_INT(autoshow_update(&a, &g_rot, g_now + 2500000u), AUTOSHOW_NONE);
    TEST_CHECK_EQ_INT(pulse(&a, 1000000u), AUTOSHOW_NONE);
    /* ...but 3 periods of silence do. */
    TEST_CHECK_EQ_INT(autoshow_update(&a, &g_rot, g_now + 3000001u), AUTOSHOW_STOP);
    /* A rotor coasting below 60 RPM, still pulsing: two slow turns in a row stop it. */
    g_now += 3000001u;
    TEST_CHECK(pulses_until_start(&a, 1000000u, 40) > 0);
    TEST_CHECK_EQ_INT(pulse(&a, 1500000u), AUTOSHOW_NONE);
    TEST_CHECK_EQ_INT(pulse(&a, 1500000u), AUTOSHOW_STOP);
    /* At 2000 RPM the turn count wins (12 turns in 0.36 s). */
    reset();
    autoshow_init(&a, true);
    TEST_CHECK_EQ_INT(pulses_until_start(&a, 30000u, 40), (int)AUTOSHOW_LOCK_REVS + 2);
}

int main(void)
{
    test_starts_after_a_steady_spin();
    test_spin_up_is_not_steady();
    test_implausible_periods_never_start();
    test_missed_revolutions_restart_the_count();
    test_stops_when_the_rotor_stops();
    test_host_takeover_and_reenable();
    test_ignores_the_simulated_index();
    test_clock_wrap();
    test_slow_rotor();
    return test_finish("autoshow");
}
