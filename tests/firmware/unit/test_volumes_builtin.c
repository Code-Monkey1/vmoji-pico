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

static bool only_neg_radius(const VolumeFrame *f)
{
    for (int t = 0; t < ANGULAR_SLICES; t++) {
        for (int r = 0; r < NB_ROW; r++) {
            for (int c = NB_COL / 2; c < NB_COL; c++) {
                if (f->slice[t].voxel[r][c]) {
                    return false;
                }
            }
        }
    }
    return true;
}

static bool front_and_back_only(const VolumeFrame *f)
{
    for (int t = 1; t < ANGULAR_SLICES; t++) {
        for (int r = 0; r < NB_ROW; r++) {
            for (int c = 0; c < NB_COL; c++) {
                bool expected = t == ANGULAR_SLICES / 2 && f->slice[0].voxel[r][c];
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
    TEST_CHECK(only_neg_radius(&frame));

    /* Upright L: lone marker in the top matrix row, foot one row above the
     * bottom, nothing from the foot in the top half. */
    const int marker_col = geometry_radius_to_col_neg(4);
    const int foot_col = geometry_radius_to_col_neg(2);
    TEST_CHECK(frame.slice[0].voxel[0][marker_col]);
    TEST_CHECK(frame.slice[0].voxel[NB_ROW - 2][foot_col]);
    /* The foot no longer spans a quarter turn: one slice per face. */
    TEST_CHECK(front_and_back_only(&frame));
    for (int row = 1; row <= NB_ROW - 2; row++) {
        TEST_CHECK(frame.slice[0].voxel[row][1]);
    }
    TEST_CHECK(frame.slice[0].voxel[NB_ROW - 2][3]);

    volumes_builtin_draw(2, &frame);
    TEST_CHECK(count_voxels(&frame) == 2 * NB_COL * NB_ROW);
    TEST_CHECK(front_and_back_only(&frame));

    TEST_CHECK(volumes_builtin_name(1) != NULL);

    return test_finish("volumes_builtin");
}
