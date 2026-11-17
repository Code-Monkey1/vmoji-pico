#include "test_harness.h"

#include "animation.h"
#include "geometry.h"

#include <string.h>

#define FRAMES 3
/* Frame f lights slice f, column f, height f (and nothing else), the layout a
 * generated header uses. */
static uint8_t g_frames[FRAMES][ANIM_FRAME_BYTES];

static AnimClip make_clip(void)
{
    memset(g_frames, 0, sizeof(g_frames));
    for (int f = 0; f < FRAMES; f++) {
        g_frames[f][f * NB_COL + f] = (uint8_t)(1u << f);
    }
    AnimClip clip = {.name = "demo", .frames = &g_frames[0][0], .frame_count = FRAMES,
                     .frame_ms = 40, .loops = 2, .flags = 0};
    return clip;
}

static void test_check(void)
{
    AnimClip clip = make_clip();
    TEST_CHECK(animation_check(&clip) == NULL);
    TEST_CHECK(animation_check(NULL) != NULL);
    AnimClip bad = clip;
    bad.frames = NULL;
    TEST_CHECK(strcmp(animation_check(&bad), "no frames") == 0);
    bad = clip;
    bad.frame_count = 0;
    TEST_CHECK(strcmp(animation_check(&bad), "no frames") == 0);
    bad = clip;
    bad.frame_ms = 0;
    TEST_CHECK(strcmp(animation_check(&bad), "zero frame time") == 0);
    bad = clip;
    bad.loops = 0;
    TEST_CHECK(strcmp(animation_check(&bad), "zero loops") == 0);
    bad = clip;
    bad.name = "";
    TEST_CHECK(strcmp(animation_check(&bad), "no name") == 0);
    bad.name = NULL;
    TEST_CHECK(animation_check(&bad) != NULL);
    /* Unknown flag bits are reserved, not an error. */
    bad = clip;
    bad.flags = 0xFE;
    TEST_CHECK(animation_check(&bad) == NULL);
}

static int lit(const VolumeFrame *f)
{
    int n = 0;
    for (int k = 0; k < ANGULAR_SLICES; k++) {
        for (int r = 0; r < NB_ROW; r++) {
            for (int c = 0; c < NB_COL; c++) {
                n += f->slice[k].voxel[r][c];
            }
        }
    }
    return n;
}

static void test_decode(void)
{
    AnimClip clip = make_clip();
    VolumeFrame frame;
    memset(&frame, 1, sizeof(frame)); /* decode must clear what it does not set */

    animation_decode_frame(&clip, 2, true, &frame);
    TEST_CHECK_EQ_INT(lit(&frame), 1);
    /* Bit z is height z: z = 2 is matrix row NB_ROW - 1 - 2. */
    TEST_CHECK(volume_get(&frame, 2, 2, 2));
    TEST_CHECK(frame.slice[2].voxel[NB_ROW - 3][2]);

    /* Frame index wraps. */
    animation_decode_frame(&clip, FRAMES + 1, true, &frame);
    TEST_CHECK(volume_get(&frame, 1, 1, 1));
    TEST_CHECK_EQ_INT(lit(&frame), 1);

    /* Clockwise: scene slice k is played at time slot S - 1 - k. */
    animation_decode_frame(&clip, 1, false, &frame);
    TEST_CHECK(volume_get(&frame, ANGULAR_SLICES - 2, 1, 1));
    TEST_CHECK(!volume_get(&frame, 1, 1, 1));
    TEST_CHECK_EQ_INT(lit(&frame), 1);
}

int main(void)
{
    test_check();
    test_decode();
    return test_finish("animation");
}
