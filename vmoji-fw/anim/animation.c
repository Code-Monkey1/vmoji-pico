#include "animation.h"

#include "geometry.h"


const char *animation_check(const AnimClip *clip)
{
    if (clip == NULL || clip->frames == NULL || clip->frame_count == 0) {
        return "no frames";
    }
    if (clip->frame_ms == 0) {
        return "zero frame time";
    }
    if (clip->loops == 0) {
        return "zero loops";
    }
    if (clip->name == NULL || clip->name[0] == '\0') {
        return "no name";
    }
    return NULL;
}

void animation_decode_frame(const AnimClip *clip, uint32_t index, bool spin_ccw,
                            VolumeFrame *out)
{
    const uint8_t *frame = clip->frames + (size_t)(index % clip->frame_count) * ANIM_FRAME_BYTES;
    for (int k = 0; k < ANGULAR_SLICES; k++) {
        /* A clockwise rotor meets scene slice S-1-k at time slot k. */
        const uint8_t *src = frame + (size_t)(spin_ccw ? k : ANGULAR_SLICES - 1 - k) * NB_COL;
        VolumeSlice *slice = &out->slice[k];
        for (int c = 0; c < NB_COL; c++) {
            uint8_t bits = src[c];
            for (int z = 0; z < NB_ROW; z++) {
                slice->voxel[geometry_z_to_row(z)][c] = (bits >> z) & 1u;
            }
        }
    }
}
