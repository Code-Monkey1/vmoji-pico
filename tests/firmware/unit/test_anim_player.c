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
    p.slot_ms = 0; /* the clips' own loop counts only */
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
    p.slot_ms = 0;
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

static void test_playlist_slot(void)
{
    /* 4 s clip -> 4 loops (16 s, closest to 15 s); 21.6 s clip -> once;
     * 1 s still -> 15 times; a clip asking for more loops gets them. */
    AnimClip clips[4] = {
        {.frame_count = 80, .frame_ms = 50, .loops = 1},
        {.frame_count = 216, .frame_ms = 100, .loops = 1},
        {.frame_count = 1, .frame_ms = 1000, .loops = 1},
        {.frame_count = 10, .frame_ms = 100, .loops = 20},
    };
    AnimPlayer p;
    anim_player_init(&p, clips, 4);
    TEST_CHECK_EQ_U32(p.slot_ms, ANIM_PLAYLIST_SLOT_MS);
    p.slot_ms = 15000; /* Fixed example, independent of the tuned slot. */
    anim_player_play_all(&p, 0);
    anim_player_update(&p, 15999);
    TEST_CHECK_EQ_INT(anim_player_clip_index(&p), 0);
    anim_player_update(&p, 16000);
    TEST_CHECK_EQ_INT(anim_player_clip_index(&p), 1);
    anim_player_update(&p, 16000 + 21599);
    TEST_CHECK_EQ_INT(anim_player_clip_index(&p), 1);
    anim_player_update(&p, 16000 + 21600);
    TEST_CHECK_EQ_INT(anim_player_clip_index(&p), 2);
    anim_player_update(&p, 37600 + 14999);
    TEST_CHECK_EQ_INT(anim_player_clip_index(&p), 2);
    anim_player_update(&p, 37600 + 15000);
    TEST_CHECK_EQ_INT(anim_player_clip_index(&p), 3);
    anim_player_update(&p, 52600 + 19999); /* 20 loops x 1 s, over the slot */
    TEST_CHECK_EQ_INT(anim_player_clip_index(&p), 3);
    anim_player_update(&p, 52600 + 20000);
    TEST_CHECK_EQ_INT(anim_player_clip_index(&p), 0);
}

static void test_playlist_skips_manual(void)
{
    AnimClip clips[3] = {
        {.frame_count = 1, .frame_ms = 100, .loops = 1, .flags = ANIM_FLAG_MANUAL},
        {.frame_count = 1, .frame_ms = 100, .loops = 1},
        {.frame_count = 1, .frame_ms = 100, .loops = 1, .flags = ANIM_FLAG_MANUAL | 0x80},
    };
    AnimPlayer p;
    anim_player_init(&p, clips, 3);
    p.slot_ms = 0;
    TEST_CHECK(anim_player_play_all(&p, 0));
    anim_player_update(&p, 0);
    TEST_CHECK_EQ_INT(anim_player_clip_index(&p), 1);
    anim_player_update(&p, 150);
    TEST_CHECK_EQ_INT(anim_player_clip_index(&p), 1); /* the only one: loops on it */
    TEST_CHECK(anim_player_play(&p, 0, 0));            /* still playable on request */
    clips[1].flags = ANIM_FLAG_MANUAL;
    AnimPlayer none;
    anim_player_init(&none, clips, 3);
    TEST_CHECK(!anim_player_play_all(&none, 0));
}

int main(void)
{
    setup();
    test_stopped();
    test_one_loops_forever();
    test_all_advances_by_loops();
    test_long_stall_restarts_clip();
    test_playlist_slot();
    test_playlist_skips_manual();
    test_clock_wrap();
    test_stop();
    return test_finish("anim_player");
}
