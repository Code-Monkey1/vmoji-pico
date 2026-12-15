#include "test_harness.h"

#include "fake_platform.h"
#include "fake_time.h"
#include "pov_service.h"
#include "rotation_estimator.h"
#include "rotation_sync.h"
#include "volume_codec.h"

static const uint8_t kCols[8] = {0, 1, 2, 3, 4, 5, 6, 7};
static const uint8_t kRows[8] = {8, 9, 10, 11, 12, 13, 14, 15};

static int scanlist_lit_steps(const VolumeScanlist *list)
{
    int n = 0;
    for (uint32_t i = 0; i < CODEC_STEPS_PER_REV; i++) {
        if ((list->steps[i] & list->blank) != list->blank) {
            n++;
        }
    }
    return n;
}

/* Repeated IR edges at the observed separation must produce one scan per
 * turn. At slow speed a repeat can itself be longer than the period floor. */
static void test_repeat_edges(uint32_t period_us)
{
    FakePlatformState st;
    fake_platform_reset(&st);
    fake_platform_use_estimator(&st, true);
    PovPlatform plat = fake_platform_make(&st);
    PovService svc;
    pov_service_init(&svc, &plat);
    pov_service_boot(&svc, BOOT_L);
    TEST_CHECK_EQ_INT(pov_service_mode(&svc), APP_MODE_POV);
    TEST_CHECK_EQ_INT(pov_service_volume_id(&svc), 1);

    for (int turn = 0; turn < 8; ++turn) {
        uint64_t t = 1000000ull + turn * period_us;
        fake_time_set(t);
        fake_platform_push_edge(&st, t);
        pov_service_service(&svc);
        TEST_CHECK_EQ_INT(st.start_count, turn + 1);
        TEST_CHECK_EQ_U32(st.last_edge_us, t);
        if (turn > 0) {
            TEST_CHECK_EQ_U32(st.last_period_us, period_us);
        }
        if (turn > 0 || period_us == 60000u) {
            unsigned degrees = turn % 2 ? 10 : 15;
            fake_time_set(t + period_us * degrees / 360u);
            fake_platform_push_edge(&st, fake_time_now_us());
            pov_service_service(&svc);
            TEST_CHECK_EQ_INT(st.start_count, turn + 1);
            TEST_CHECK_EQ_U32(st.est.rev_count, turn + 1);
            TEST_CHECK_EQ_U32(st.est.last_edge_us, t);
        }
        pov_service_release_scan(&svc, st.last_gen);
    }
}

int main(void)
{
    volume_codec_init_pins(kCols, kRows);
    test_repeat_edges(60000u);
    test_repeat_edges(240000u);
    fake_time_reset(0);

    FakePlatformState st;
    fake_platform_reset(&st);
    PovPlatform plat = fake_platform_make(&st);

    PovService svc;
    pov_service_init(&svc, &plat);

    pov_service_set_volume(&svc, 1);
    pov_service_set_mode(&svc, APP_MODE_SIM);

    RotationSnapshot snap = {
        .period_us = 60000,
        .rev_count = 1,
        .rpm = 1000,
        .sync_ok = true,
        .sim = true,
    };
    fake_platform_push_rev(&st, &snap);
    pov_service_service(&svc);
    TEST_CHECK_EQ_INT(st.start_count, 1);
    TEST_CHECK_EQ_U32(st.last_period_us, 60000u);
    TEST_CHECK(st.last_list != NULL);
    TEST_CHECK(scanlist_lit_steps(st.last_list) > 0);
    pov_service_release_scan(&svc, st.last_gen);

    fake_platform_use_estimator(&st, true);
    fake_time_set(1000000ull);
    pov_service_set_mode(&svc, APP_MODE_POV);

    fake_platform_push_edge(&st, 1000000ull);
    pov_service_service(&svc);
    TEST_CHECK(pov_service_display_active(&svc));
    /* Core 1 schedules from the edge's own timestamp, not from "now". */
    TEST_CHECK_EQ_U32(st.last_edge_us, 1000000u);
    pov_service_release_scan(&svc, st.last_gen);

    fake_time_set(1000000ull + 60000ull);
    fake_platform_push_edge(&st, fake_time_now_us());
    pov_service_service(&svc);
    pov_service_release_scan(&svc, st.last_gen);

    fake_time_advance(rotation_estimator_loss_timeout_us(&st.est) + 1ull);
    int blanks_before = st.blank_count;
    int stops_before = st.stop_count;
    pov_service_service(&svc);
    TEST_CHECK(st.blank_count > blanks_before);
    TEST_CHECK(st.stop_count > stops_before);
    TEST_CHECK(!pov_service_display_active(&svc));

    fake_platform_push_edge(&st, fake_time_now_us());
    int starts = st.start_count;
    pov_service_service(&svc);
    TEST_CHECK(st.start_count > starts);
    TEST_CHECK(pov_service_display_active(&svc));
    pov_service_release_scan(&svc, st.last_gen);

    /* Telemetry reports the live rotation state, not the one kept from the last pulse. */
    TEST_CHECK(pov_service_rotation(&svc).sync_ok);
    fake_time_advance(rotation_estimator_loss_timeout_us(&st.est) + 1ull);
    pov_service_service(&svc);
    TEST_CHECK(!pov_service_rotation(&svc).sync_ok);

    fake_platform_push_edge(&st, fake_time_now_us());
    pov_service_service(&svc);
    pov_service_release_scan(&svc, st.last_gen);
    TEST_CHECK(pov_service_rotation(&svc).sync_ok);
    pov_service_set_mode(&svc, APP_MODE_STATIC);
    TEST_CHECK(!pov_service_rotation(&svc).sync_ok);

    return test_finish("pov_service");
}
