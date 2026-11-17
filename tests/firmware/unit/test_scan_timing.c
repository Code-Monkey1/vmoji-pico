#include "test_harness.h"

#include "scan_timing.h"
#include "volume_codec.h"

/* The schedule must cover the revolution exactly: no drift, whatever the period. */
static void test_schedule_spans_the_period(void)
{
    const uint32_t periods[] = {5000u, 25000u, 42857u, 60000u, 500000u};
    for (unsigned k = 0; k < sizeof(periods) / sizeof(periods[0]); k++) {
        uint32_t p = periods[k];
        TEST_CHECK_EQ_U32(scan_timing_step_start(1000u, p, 0, CODEC_STEPS_PER_REV), 1000u);
        TEST_CHECK_EQ_U32(
            scan_timing_step_start(1000u, p, CODEC_STEPS_PER_REV, CODEC_STEPS_PER_REV),
            1000u + p);
        /* Steps never go backwards, and differ from the ideal by under 1 us. */
        uint32_t prev = 1000u;
        for (uint32_t i = 1; i <= CODEC_STEPS_PER_REV; i++) {
            uint32_t t = scan_timing_step_start(1000u, p, i, CODEC_STEPS_PER_REV);
            TEST_CHECK(t >= prev);
            double ideal = 1000.0 + (double)p * i / CODEC_STEPS_PER_REV;
            TEST_CHECK((double)t <= ideal && (double)t > ideal - 1.0);
            prev = t;
        }
    }
}

/* The old equal-microsecond steps ended 3 % early at 48 slices and 1400 RPM. */
static void test_no_floor_drift(void)
{
    const uint32_t period = 42857u; /* 1400 RPM */
    const uint32_t half = CODEC_STEPS_PER_REV / 2u;
    uint32_t mid = scan_timing_step_start(0, period, half, CODEC_STEPS_PER_REV);
    TEST_CHECK_EQ_U32(mid, period / 2u);
}

static void test_wraps_around_the_clock(void)
{
    uint32_t edge = 0xFFFFF000u; /* 4096 us before the 32-bit clock wraps */
    uint32_t end = scan_timing_step_start(edge, 10000u, CODEC_STEPS_PER_REV,
                                          CODEC_STEPS_PER_REV);
    TEST_CHECK_EQ_U32(end, edge + 10000u); /* wrapped: small number */
    TEST_CHECK(end < edge);
    TEST_CHECK(scan_timing_reached(end, edge));
    TEST_CHECK(!scan_timing_reached(edge, end));
    TEST_CHECK(scan_timing_reached(edge, edge));
    /* Halfway through, across the wrap. */
    TEST_CHECK_EQ_U32(scan_timing_first_step(edge, 10000u, 100u, edge + 5000u), 50u);
}

static void test_late_start_skips_past_steps(void)
{
    const uint32_t count = 1000u, period = 50000u, edge = 7u;
    TEST_CHECK_EQ_U32(scan_timing_first_step(edge, period, count, edge), 0u);
    TEST_CHECK_EQ_U32(scan_timing_first_step(edge, period, count, edge - 3u), 0u);
    /* 1 ms late: 20 steps of 50 us already passed. */
    TEST_CHECK_EQ_U32(scan_timing_first_step(edge, period, count, edge + 1000u), 20u);
    TEST_CHECK_EQ_U32(scan_timing_first_step(edge, period, count, edge + 1049u), 20u);
    TEST_CHECK_EQ_U32(scan_timing_first_step(edge, period, count, edge + 1050u), 21u);
    /* The whole revolution is over. */
    TEST_CHECK_EQ_U32(scan_timing_first_step(edge, period, count, edge + period), count);
    TEST_CHECK_EQ_U32(scan_timing_first_step(edge, 0u, count, edge + 5u), 0u);
    /* first_step agrees with step_start everywhere. */
    for (uint32_t now = edge; now < edge + period; now += 37u) {
        uint32_t i = scan_timing_first_step(edge, period, count, now);
        TEST_CHECK(scan_timing_reached(now, scan_timing_step_start(edge, period, i, count)));
        TEST_CHECK(!scan_timing_reached(now, scan_timing_step_start(edge, period, i + 1, count)) ||
                   scan_timing_step_start(edge, period, i + 1, count) == now);
    }
}

int main(void)
{
    test_schedule_spans_the_period();
    test_no_floor_drift();
    test_wraps_around_the_clock();
    test_late_start_skips_past_steps();
    TEST_CHECK_EQ_U32(scan_timing_step_start(5u, 100u, 3u, 0u), 5u);
    return test_finish("scan_timing");
}
