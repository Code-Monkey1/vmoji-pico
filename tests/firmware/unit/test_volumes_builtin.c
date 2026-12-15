#include "test_harness.h"

#include "geometry.h"
#include "volumes_builtin.h"

#include <stdbool.h>

static int count_voxels(const VolumeFrame *f)
{
    int n = 0;
    for (int t = 0; t < ANGULAR_SLICES; t++) {
        for (int r = 0; r < NB_ROW; r++) {
            for (int c = 0; c < NB_COL; c++) {
                if (f->slice[t].voxel[r][c]) {
                    n++;
                }
            }
        }
    }
    return n;
}

static bool one_plane_only(const VolumeFrame *f)
{
    for (int t = 1; t < ANGULAR_SLICES; t++) {
        for (int r = 0; r < NB_ROW; r++) {
            for (int c = 0; c < NB_COL; c++) {
                bool expected = t == ANGULAR_SLICES / 2 && f->slice[0].voxel[r][NB_COL - 1 - c];
                if (f->slice[t].voxel[r][c] != expected) {
                    return false;
                }
            }
        }
    }
    return true;
}

int main(void)
{
    VolumeFrame frame;

    volumes_builtin_draw(0, &frame);
    TEST_CHECK(count_voxels(&frame) > 20);

    volumes_builtin_draw(1, &frame);
    TEST_CHECK(count_voxels(&frame) == 2 * 9);

    /* Upright L: lone marker in the top matrix row, foot one row above the
     * bottom, nothing from the foot in the top half. */
    const int marker_col = geometry_radius_to_col_neg(4);
    const int foot_col = geometry_radius_to_col_neg(2);
    TEST_CHECK(frame.slice[0].voxel[0][marker_col]);
    TEST_CHECK(frame.slice[0].voxel[NB_ROW - 2][foot_col]);
    /* The foot no longer spans a quarter turn: one slice per face. */
    TEST_CHECK(one_plane_only(&frame));
    for (int row = 1; row <= NB_ROW - 2; row++) {
        TEST_CHECK(frame.slice[0].voxel[row][1]);
    }
    TEST_CHECK(frame.slice[0].voxel[NB_ROW - 2][3]);

    /* The same stem and foot seen from behind. Their signed radii must
     * change sign when the matrix rotates through half a revolution. */
    const int back = ANGULAR_SLICES / 2;
    TEST_CHECK(volume_get(&frame, back, geometry_radius_to_col_pos(3), 6));
    TEST_CHECK(volume_get(&frame, back, geometry_radius_to_col_pos(1), 1));
    TEST_CHECK(!volume_get(&frame, back, geometry_radius_to_col_neg(3), 6));

    volumes_builtin_draw(2, &frame);
    TEST_CHECK(count_voxels(&frame) == 2 * NB_COL * NB_ROW);
    TEST_CHECK(one_plane_only(&frame));

    TEST_CHECK(volumes_builtin_name(1) != NULL);

    return test_finish("volumes_builtin");
}
