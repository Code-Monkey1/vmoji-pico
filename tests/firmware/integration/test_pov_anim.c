// The POV service playing animations: frame changes rebake after the
// revolution starts, into the slot core 1 is not reading.

#include "test_harness.h"

#include "fake_platform.h"
#include "fake_time.h"
#include "pov_service.h"
#include "volume_codec.h"

#include <string.h>

static const uint8_t kCols[8] = {0, 1, 2, 3, 4, 5, 6, 7};
static const uint8_t kRows[8] = {8, 9, 10, 11, 12, 13, 14, 15};

/* Two frames: frame 0 lights scene slice 0 column 7 at the bottom, frame 1 all
 * of slice 1 column 0. */
static uint8_t g_frames[2 * ANIM_FRAME_BYTES];

static uint32_t list_word_count(const VolumeScanlist *list)
{
    uint32_t n = 0;
    for (uint32_t i = 0; i < CODEC_STEPS_PER_REV; i++) {
        n += (list->steps[i] & list->blank) != list->blank;
    }
    return n;
}

static void rev(FakePlatformState *st, PovService *svc)
{
    RotationSnapshot snap = {.period_us = 50000, .rev_count = 1, .rpm = 1200,
                             .sync_ok = true, .sim = true, .edge_us = 0};
    /* Core 1 finishes the previous turn as the next index pulse arrives. */
    if (st->start_count > 0) {
        pov_service_release_scan(svc, st->last_gen);
    }
    fake_platform_push_rev(st, &snap);
    pov_service_service(svc);
}

static void test_boot_modes(void)
{
    FakePlatformState st;
    fake_platform_reset(&st);
    PovPlatform plat = fake_platform_make(&st);
    PovService svc;
    AnimClip clips[] = {
        {.name = "a", .frames = g_frames, .frame_count = 1, .frame_ms = 100, .loops = 1},
        {.name = "calib", .frames = g_frames, .frame_count = 1, .frame_ms = 100,
         .loops = 1, .flags = ANIM_FLAG_MANUAL},
        {.name = "b", .frames = g_frames, .frame_count = 1, .frame_ms = 100, .loops = 1},
    };
    pov_service_init(&svc, &plat);
    pov_service_boot(&svc, BOOT_BENCH);
    TEST_CHECK_EQ_INT(pov_service_mode(&svc), APP_MODE_STATIC);
    pov_service_boot(&svc, BOOT_INDEX_BAR);
    TEST_CHECK_EQ_INT(pov_service_volume_id(&svc), 2);
    TEST_CHECK_EQ_INT(pov_service_mode(&svc), APP_MODE_POV);

    pov_service_init(&svc, &plat);
    pov_service_set_clips(&svc, clips, 3);
    pov_service_boot(&svc, BOOT_CALIB);
    TEST_CHECK_EQ_INT(pov_service_mode(&svc), APP_MODE_POV);
    TEST_CHECK_EQ_INT(pov_service_anim_index(&svc), 1);
    TEST_CHECK_EQ_INT(anim_player_mode(&svc.player), ANIM_PLAY_ONE);

    pov_service_init(&svc, &plat);
    pov_service_set_clips(&svc, clips, 3);
    svc.player.slot_ms = 100;
    pov_service_boot(&svc, BOOT_PLAYLIST);
    TEST_CHECK_EQ_INT(pov_service_mode(&svc), APP_MODE_POV);
    TEST_CHECK_EQ_INT(anim_player_mode(&svc.player), ANIM_PLAY_ALL);
    TEST_CHECK_EQ_INT(pov_service_anim_index(&svc), 0);
    TEST_CHECK_EQ_INT(st.start_count, 0); /* Wait for a real edge. */
    TEST_CHECK_EQ_U32(list_word_count(pov_service_list(&svc, svc.display_list)),
                      volume_codec_col_weight(7));
    fake_time_set(100000);
    pov_service_service(&svc);
    TEST_CHECK_EQ_INT(pov_service_anim_index(&svc), 2);
    fake_time_set(200000);
    pov_service_service(&svc);
    TEST_CHECK_EQ_INT(pov_service_anim_index(&svc), 0);
    fake_time_reset(0);
}

int main(void)
{
    volume_codec_init_pins(kCols, kRows);
    fake_time_reset(0);
    memset(g_frames, 0, sizeof(g_frames));
    g_frames[0 * NB_COL + 7] = 0x01;
    g_frames[ANIM_FRAME_BYTES + 1 * NB_COL + 0] = 0xFF;
    AnimClip clips[1] = {{.frames = g_frames, .frame_count = 2, .frame_ms = 100, .loops = 1,
                          .name = "two"}};

    test_boot_modes();
    FakePlatformState st;
    fake_platform_reset(&st);
    PovPlatform plat = fake_platform_make(&st);
    PovService svc;
    pov_service_init(&svc, &plat);
    pov_service_set_mode(&svc, APP_MODE_SIM);

    TEST_CHECK(!pov_service_play_anim(&svc, 0)); /* no clips yet */
    TEST_CHECK(!pov_service_play_all(&svc));
    pov_service_set_clips(&svc, clips, 1);
    TEST_CHECK(!pov_service_play_anim(&svc, 1));
    TEST_CHECK(pov_service_play_anim(&svc, 0));
    TEST_CHECK_EQ_INT(pov_service_anim_index(&svc), 0);

    /* First revolution: starts on the old content, then bakes frame 0. */
    rev(&st, &svc);
    pov_service_release_scan(&svc, st.last_gen);
    const VolumeScanlist *shown = pov_service_list(&svc, pov_service_display_list(&svc));
    /* Frame 0: one voxel, column 7 (weight 7): 7 steps lit. */
    TEST_CHECK_EQ_U32(list_word_count(shown), volume_codec_col_weight(7));

    /* Same frame: no rebake. */
    fake_time_set(50000);
    uint8_t before = pov_service_display_list(&svc);
    rev(&st, &svc);
    TEST_CHECK_EQ_U32(pov_service_display_list(&svc), before);

    /* 100 ms in: frame 1 is baked into the slot core 1 is not scanning. */
    fake_time_set(100000);
    rev(&st, &svc);
    uint8_t busy = pov_service_busy_slot(&svc);
    TEST_CHECK(pov_service_scan_busy(&svc));
    TEST_CHECK_EQ_U32(pov_service_display_list(&svc), (uint8_t)(busy ^ 1u));
    shown = pov_service_list(&svc, pov_service_display_list(&svc));
    TEST_CHECK_EQ_U32(list_word_count(shown), volume_codec_col_weight(0));
    pov_service_release_scan(&svc, st.last_gen);

    /* Selecting a built-in volume stops the animation. */
    pov_service_set_volume(&svc, 2);
    TEST_CHECK_EQ_INT(pov_service_anim_index(&svc), -1);
    TEST_CHECK(pov_service_play_all(&svc));
    TEST_CHECK_EQ_INT(anim_player_mode(pov_service_player(&svc)), ANIM_PLAY_ALL);
    pov_service_stop_anim(&svc);
    TEST_CHECK_EQ_INT(pov_service_anim_index(&svc), -1);

    /* In static mode the player does not advance or bake. */
    pov_service_play_anim(&svc, 0);
    pov_service_set_mode(&svc, APP_MODE_STATIC);
    fake_time_set(5000000);
    int starts = st.start_count;
    pov_service_service(&svc);
    TEST_CHECK_EQ_INT(st.start_count, starts);

    return test_finish("pov_anim");
}
