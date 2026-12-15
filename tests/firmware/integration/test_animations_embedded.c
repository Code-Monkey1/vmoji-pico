// Every animation in the real playlist, compiled as the firmware compiles it
// (anim/animation_table.c including animations/playlist.h), must pass the
// sanity check and decode: the generator (tools/voxelgen/voxelgen/animfile.py)
// and animation.c are the two sides of one format, and this is where they meet.
// The geometry itself is checked at compile time by each header.

#include "test_harness.h"

#include "anim_player.h"
#include "animation.h"
#include "animation_table.h"

#include <string.h>

int main(void)
{
    TEST_CHECK(kAnimTableCount > 0);
    TEST_CHECK(kAnimTableCount <= POV_MAX_CLIPS);
    for (unsigned i = 0; i < kAnimTableCount; i++) {
        const AnimClip *clip = kAnimTable[i];
        const char *why = animation_check(clip);
        if (why != NULL) {
            fprintf(stderr, "animation %u: %s\n", i, why);
        }
        TEST_CHECK(why == NULL);
        if (why != NULL) {
            continue;
        }
        /* Names are unique, so `A <name>` is unambiguous. */
        for (unsigned j = 0; j < i; j++) {
            TEST_CHECK(strcmp(kAnimTable[j]->name, clip->name) != 0);
        }
        /* Every frame decodes, and the animation is not entirely dark. */
        VolumeFrame frame;
        int lit = 0;
        for (uint32_t f = 0; f < clip->frame_count; f++) {
            animation_decode_frame(clip, f, GEOMETRY_SPIN_CCW, &frame);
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
     * `A 0` being calib), and it is manual only. */
    TEST_CHECK(strcmp(kAnimTable[0]->name, "calib") == 0);
    TEST_CHECK(kAnimTable[0]->flags & ANIM_FLAG_MANUAL);
    return test_finish("animations_embedded");
}
