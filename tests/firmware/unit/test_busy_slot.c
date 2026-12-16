#include "test_harness.h"

#include "fake_platform.h"
#include "pov_service.h"
#include "volume_codec.h"

#include <string.h>

static const uint8_t kCols[8] = {0, 1, 2, 3, 4, 5, 6, 7};
static const uint8_t kRows[8] = {8, 9, 10, 11, 12, 13, 14, 15};

int main(void)
{
    volume_codec_init_pins(kCols, kRows);

    FakePlatformState st;
    fake_platform_reset(&st);
    PovPlatform plat = fake_platform_make(&st);

    PovService svc;
    pov_service_init(&svc, &plat);

    RotationSnapshot snap = {
        .period_us = 60000,
        .rev_count = 1,
        .rpm = 1000,
        .sync_ok = true,
        .sim = true,
    };

    pov_service_set_mode(&svc, APP_MODE_SIM);
    fake_platform_push_rev(&st, &snap);
    pov_service_service(&svc);

    TEST_CHECK(pov_service_scan_busy(&svc));
    uint8_t busy = pov_service_busy_slot(&svc);
    uint8_t display = pov_service_display_list(&svc);
    /* Core 1 got the busy slot. set_mode asked for a rebake, which runs after
     * the revolution has started (pov_service_service), so it went into the
     * other slot and is what the next revolution shows. */
    TEST_CHECK(st.last_list == pov_service_list(&svc, busy));
    TEST_CHECK_EQ_U32(display, (uint8_t)(busy ^ 1u));

    /* Poison the busy slot; rebake must write the other slot. */
    VolumeScanlist poison;
    memset(&poison, 0xA5, sizeof(poison));
    memcpy(&svc.lists[busy], &poison, sizeof(poison));

    pov_service_set_volume(&svc, 0);
    pov_service_request_rebake(&svc);
    int starts = st.start_count;
    pov_service_service(&svc);
    TEST_CHECK_EQ_INT(st.start_count, starts);

    uint8_t new_display = pov_service_display_list(&svc);
    TEST_CHECK_EQ_U32(new_display, (uint8_t)(busy ^ 1u));

    TEST_CHECK(memcmp(&svc.lists[busy], &poison, sizeof(poison)) == 0);
    TEST_CHECK(memcmp(&svc.lists[new_display], &poison, sizeof(poison)) != 0);

    pov_service_release_scan(&svc, st.last_gen);
    TEST_CHECK(!pov_service_scan_busy(&svc));

    /* A late release for an older revolution must not free the slot of the
     * one in progress: core 1 finishing revolution N-1 after core 0 started
     * revolution N happens on about half the turns. */
    uint32_t old_gen = st.last_gen;
    fake_platform_push_rev(&st, &snap);
    pov_service_service(&svc);
    TEST_CHECK(st.last_gen != old_gen);
    uint8_t scanning = pov_service_busy_slot(&svc);
    memcpy(&svc.lists[scanning], &poison, sizeof(poison));
    pov_service_release_scan(&svc, old_gen); /* stale */
    TEST_CHECK(pov_service_scan_busy(&svc));
    for (int i = 0; i < 3; i++) { /* frequent rebakes, as an animation does */
        pov_service_request_rebake(&svc);
        pov_service_service(&svc);
    }
    TEST_CHECK(memcmp(&svc.lists[scanning], &poison, sizeof(poison)) == 0);
    TEST_CHECK_EQ_U32(pov_service_display_list(&svc), (uint8_t)(scanning ^ 1u));
    pov_service_release_scan(&svc, st.last_gen);
    TEST_CHECK(!pov_service_scan_busy(&svc));

    /* Two revolutions in flight (core 1 has not released N-1 when N starts):
     * N-1's slot is the one a bake would pick, so the bake waits. */
    uint32_t g1;
    fake_platform_push_rev(&st, &snap);
    pov_service_service(&svc); /* N-1 starts */
    g1 = st.last_gen;
    fake_platform_push_rev(&st, &snap);
    pov_service_request_rebake(&svc);
    pov_service_service(&svc); /* N starts on the new bake's slot? no: bake deferred */
    uint8_t in_flight_old = (uint8_t)(pov_service_busy_slot(&svc) ^ 1u);
    memcpy(&svc.lists[in_flight_old], &poison, sizeof(poison));
    pov_service_request_rebake(&svc);
    pov_service_service(&svc);
    TEST_CHECK(memcmp(&svc.lists[in_flight_old], &poison, sizeof(poison)) == 0);
    /* Core 1 aborts N-1: the deferred bake goes through on the next pass. */
    pov_service_release_scan(&svc, g1);
    pov_service_service(&svc);
    TEST_CHECK(memcmp(&svc.lists[in_flight_old], &poison, sizeof(poison)) != 0);
    TEST_CHECK_EQ_U32(pov_service_display_list(&svc), in_flight_old);

    /* A dropped START cannot free the preceding slot or consume a generation. */
    uint32_t pending = st.last_gen;
    uint8_t protected = svc.busy_slot;
    memcpy(&svc.lists[protected], &poison, sizeof(poison));
    st.drop_start = true;
    fake_platform_push_rev(&st, &snap);
    pov_service_request_rebake(&svc);
    pov_service_service(&svc);
    TEST_CHECK_EQ_U32(svc.start_gen, pending);
    TEST_CHECK(pov_service_scan_busy(&svc));
    TEST_CHECK(memcmp(&svc.lists[protected], &poison, sizeof(poison)) == 0);
    st.drop_start = false;
    fake_platform_push_rev(&st, &snap);
    pov_service_service(&svc);
    fake_platform_push_rev(&st, &snap); /* both timing records occupied */
    pov_service_service(&svc);
    TEST_CHECK_EQ_U32(svc.start_gen, pending + 1);
    pov_service_release_scan(&svc, pending);
    pov_service_release_scan(&svc, st.last_gen);
    TEST_CHECK(!pov_service_scan_busy(&svc));

    return test_finish("busy_slot");
}
