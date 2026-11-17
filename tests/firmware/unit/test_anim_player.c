#include "test_harness.h"

#include "anim_player.h"

#include <string.h>

static AnimClip g_clips[3];

static void setup(void)
{
    memset(g_clips, 0, sizeof(g_clips));
    /* a: 4 frames x 10 ms, twice; b: 2 x 50 ms, once; c: 1 x 100 ms, once */
    g_clips[0] = (AnimClip){.frame_count = 4, .frame_ms = 10, .loops = 2};
    g_clips[1] = (AnimClip){.frame_count = 2, .frame_ms = 50, .loops = 1};
    g_clips[2] = (AnimClip){.frame_count = 1, .frame_ms = 100, .loops = 1};
}

static void test_stopped(void)
{
    AnimPlayer p;
    anim_player_init(&p, g_clips, 3);
    TEST_CHECK(!anim_player_active(&p));
    TEST_CHECK(!anim_player_update(&p, 123));
    TEST_CHECK(anim_player_clip(&p) == NULL);
    TEST_CHECK_EQ_INT(anim_player_clip_index(&p), -1);
    TEST_CHECK(!anim_player_play(&p, 3, 0));
    TEST_CHECK(!anim_player_play(&p, -1, 0));
    TEST_CHECK(!anim_player_active(&p));

    AnimPlayer none;
    anim_player_init(&none, NULL, 5);
    TEST_CHECK(!anim_player_play_all(&none, 0));
    TEST_CHECK(!anim_player_play(&none, 0, 0));
}

static void test_one_loops_forever(void)
{
    AnimPlayer p;
    anim_player_init(&p, g_clips, 3);
    TEST_CHECK(anim_player_play(&p, 0, 1000));
    TEST_CHECK(anim_player_update(&p, 1000)); /* the first update always reports */
    TEST_CHECK_EQ_U32(anim_player_frame(&p), 0);
    TEST_CHECK(!anim_player_update(&p, 1009)); /* same frame */
    TEST_CHECK(anim_player_update(&p, 1010));
    TEST_CHECK_EQ_U32(anim_player_frame(&p), 1);
    anim_player_update(&p, 1000 + 10 * 4 * 7 + 25); /* far past its loops count */
    TEST_CHECK_EQ_INT(anim_player_clip_index(&p), 0);
    TEST_CHECK_EQ_U32(anim_player_frame(&p), 2);
    /* Replaying the same clip reports a change even on the same frame. */
    anim_player_play(&p, 0, 5000);
    TEST_CHECK(anim_player_update(&p, 5000));
}

static void test_all_advances_by_loops(void)
{
    AnimPlayer p;
    anim_player_init(&p, g_clips, 3);
    TEST_CHECK(anim_player_play_all(&p, 0));
    TEST_CHECK_EQ_INT(anim_player_mode(&p), ANIM_PLAY_ALL);
    anim_player_update(&p, 0);
    TEST_CHECK_EQ_INT(anim_player_clip_index(&p), 0);
    anim_player_update(&p, 79); /* clip a lasts 2 loops x 40 ms */
    TEST_CHECK_EQ_INT(anim_player_clip_index(&p), 0);
    TEST_CHECK_EQ_U32(anim_player_frame(&p), 3);
    TEST_CHECK(anim_player_update(&p, 80));
    TEST_CHECK_EQ_INT(anim_player_clip_index(&p), 1);
    TEST_CHECK_EQ_U32(anim_player_frame(&p), 0);
    anim_player_update(&p, 135);
    TEST_CHECK_EQ_U32(anim_player_frame(&p), 1);
    anim_player_update(&p, 185); /* b ends at 180 */
    TEST_CHECK_EQ_INT(anim_player_clip_index(&p), 2);
    anim_player_update(&p, 285); /* c ends at 280: wrap to a, 5 ms in */
    TEST_CHECK_EQ_INT(anim_player_clip_index(&p), 0);
    TEST_CHECK_EQ_U32(anim_player_frame(&p), 0);
    /* Called late: skips straight through to where the playlist should be. */
    anim_player_update(&p, 280 + 80 + 100 + 30); /* in c at 460..560 */
    TEST_CHECK_EQ_INT(anim_player_clip_index(&p), 2);
}

static void test_long_stall_restarts_clip(void)
{
    AnimPlayer p;
    anim_player_init(&p, g_clips, 3);
    anim_player_play_all(&p, 0);
    anim_player_update(&p, 0);
    /* Much longer than the whole playlist (280 ms): no unbounded catch-up. */
    anim_player_update(&p, 1000000);
    TEST_CHECK(anim_player_active(&p));
    TEST_CHECK_EQ_U32(anim_player_frame(&p), 0);
    /* Time continues normally from there. */
    anim_player_update(&p, 1000000 + 60);
    TEST_CHECK(anim_player_clip_index(&p) >= 0);
}

static void test_clock_wrap(void)
{
    AnimPlayer p;
    anim_player_init(&p, g_clips, 3);
    anim_player_play(&p, 1, 0xFFFFFFF0u);
    anim_player_update(&p, 0xFFFFFFF0u);
    anim_player_update(&p, 0x00000030u); /* 64 ms later, across the wrap */
    TEST_CHECK_EQ_U32(anim_player_frame(&p), 1);
}

static void test_stop(void)
{
    AnimPlayer p;
    anim_player_init(&p, g_clips, 3);
    anim_player_play(&p, 2, 0);
    anim_player_stop(&p);
    TEST_CHECK(!anim_player_active(&p));
    TEST_CHECK(!anim_player_update(&p, 10));
}

int main(void)
{
    setup();
    test_stopped();
    test_one_loops_forever();
    test_all_advances_by_loops();
    test_long_stall_restarts_clip();
    test_clock_wrap();
    test_stop();
    return test_finish("anim_player");
}
