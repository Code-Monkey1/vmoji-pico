#include "volumes_builtin.h"

#include "geometry.h"

/* Shapes are laid out in degrees so they keep their size at any ANGULAR_SLICES. */
static int slice_at_deg(int deg)
{
    return deg * ANGULAR_SLICES / 360;
}

static void draw_wireframe_cube(VolumeFrame *frame)
{
    volume_clear(frame);
    /* Cube faces at a few angles; edges along r and z. Spans z 1..6 of 0..7,
     * so it sits vertically centred. */
    const int thetas[] = {0, slice_at_deg(90), slice_at_deg(180), slice_at_deg(270)};
    for (unsigned t = 0; t < sizeof(thetas) / sizeof(thetas[0]); t++) {
        int theta = thetas[t];
        for (int z = 1; z <= 6; z++) {
            volume_set_radius(frame, theta, 2, z, true);
            volume_set_radius(frame, theta, 4, z, true);
        }
        for (int r = 2; r <= 4; r++) {
            volume_set_radius(frame, theta, r, 1, true);
            volume_set_radius(frame, theta, r, 6, true);
        }
    }
    /* Horizontal edges connecting corners in θ. */
    for (int theta = 0; theta < ANGULAR_SLICES; theta++) {
        volume_set_radius(frame, theta, 4, 1, true);
        volume_set_radius(frame, theta, 4, 6, true);
    }
}

/* The LEDs face the opposite viewer half a turn later. Column zero is
 * still on that viewer's left, but now occupies the original right edge.
 * Reverse the columns to keep the shape in place. Only for these flat
 * patterns: 3D content already samples both sides of the axis. */
static void draw_back_of_plane(VolumeFrame *frame)
{
    VolumeSlice *back = &frame->slice[slice_at_deg(180)];
    for (int row = 0; row < NB_ROW; row++) {
        for (int col = 0; col < NB_COL; col++) {
            back->voxel[row][NB_COL - 1 - col] = frame->slice[0].voxel[row][col];
        }
    }
}

static void draw_asymmetric_l(VolumeFrame *frame)
{
    volume_clear(frame);
    /* Vertical stem at θ=0, only on the left (−radius) side (orientation cue).
     * Upright means: foot along the bottom, lone marker voxel at the top. */
    for (int z = 1; z <= 6; z++) {
        volume_set(frame, 0, geometry_radius_to_col_neg(3), z, true);
    }
    /* Foot of the L at the bottom (z=1), still −radius only. Read left to
     * right towards the axis, all in one slice instead of a quarter turn. */
    for (int r = 1; r <= 3; r++) {
        volume_set(frame, 0, geometry_radius_to_col_neg(r), 1, true);
    }
    /* Small tip marker at the top (z=7) so up/down is obvious if inverted. */
    volume_set(frame, 0, geometry_radius_to_col_neg(4), 7, true);
    draw_back_of_plane(frame);
}

static void draw_index_bar(VolumeFrame *frame)
{
    volume_clear(frame);
    for (int z = 0; z < NB_ROW; z++) {
        for (int r = 1; r <= 4; r++) {
            volume_set_radius(frame, 0, r, z, true);
        }
    }
    draw_back_of_plane(frame);
}

void volumes_builtin_draw(int id, VolumeFrame *frame)
{
    switch (id) {
    case 0:
        draw_wireframe_cube(frame);
        break;
    case 1:
        draw_asymmetric_l(frame);
        break;
    case 2:
        draw_index_bar(frame);
        break;
    default:
        volume_clear(frame);
        break;
    }
}

const char *volumes_builtin_name(int id)
{
    switch (id) {
    case 0:
        return "cube";
    case 1:
        return "asym-L";
    case 2:
        return "index-bar";
    default:
        return "none";
    }
}
