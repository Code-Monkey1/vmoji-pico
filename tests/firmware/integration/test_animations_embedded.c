// Every animation in the real playlist, as the firmware build embeds it, must
// pass the C reader: the Python writer (tools/voxelgen) and animation.c are
// two implementations of one format, and this is where they meet.

#include "test_harness.h"

#include "anim_player.h"
#include "animation.h"
#include "animation_blobs.h"

#include <string.h>

int main(void)
{
    TEST_CHECK(kAnimBlobCount > 0);
    for (unsigned i = 0; i < kAnimBlobCount; i++) {
        AnimClip clip;
        AnimStatus st = animation_parse(kAnimBlobs[i].data, kAnimBlobs[i].size, &clip);
        if (st != ANIM_OK) {
            fprintf(stderr, "blob %u: %s\n", i, animation_status_str(st));
        }
        TEST_CHECK_EQ_INT(st, ANIM_OK);
        if (st != ANIM_OK) {
            continue;
        }
        /* Every frame decodes, and the animation is not entirely dark. */
        VolumeFrame frame;
        int lit = 0;
        for (uint32_t f = 0; f < clip.frame_count; f++) {
            animation_decode_frame(&clip, f, true, &frame);
            for (int k = 0; k < ANGULAR_SLICES; k++) {
                for (int r = 0; r < NB_ROW; r++) {
                    for (int c = 0; c < NB_COL; c++) {
                        lit += frame.slice[k].voxel[r][c];
                    }
                }
            }
        }
        TEST_CHECK(lit > 0);
    }
    /* The first entry is the calibration still (docs/animations.md relies on
     * `A 0` being calib). */
    AnimClip first;
    if (animation_parse(kAnimBlobs[0].data, kAnimBlobs[0].size, &first) == ANIM_OK) {
        TEST_CHECK(strcmp(first.name, "calib") == 0);
    }
    return test_finish("animations_embedded");
}
