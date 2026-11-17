// Maps logical voxels (r, theta, z) onto the physical 8x8 matrix.
//
// Default: candle-like diameter span — columns straddle the spin axis
// (±radius), rows are height. Swap this adapter later for an offset mount
// without touching the scanner or codec call sites.
//
// Vertical convention: content uses height z with 0 at the bottom, z up.
// Matrix rows are numbered top-down (row 0 is the top, see board_row_pins()),
// so the row <-> z flip below is the one place vertical orientation lives. An
// inverted mount changes only these two functions.

#ifndef VMOJI_GEOMETRY_H
#define VMOJI_GEOMETRY_H

#include <stdint.h>

#include "led-matrix.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Angular slices per revolution (software division of the IR index).
 *
 * 48: the LED dot is about 13 degrees wide at the outer radius, so slices finer
 * than about 7.5 degrees buy little, and 48 divides by 2, 3, 4, 6, 8 and 12.
 * Animations (.vma files) are generated for this exact count: change it, and
 * regenerate them (tools/voxelgen, docs/animations.md); the build refuses a
 * mismatch.
 */
#ifndef ANGULAR_SLICES
#define ANGULAR_SLICES 48
#endif

/**
 * 1 if the rotor turns counter-clockwise seen from above, 0 if clockwise.
 *
 * Animations store slices in scene order (counter-clockwise from the index);
 * a clockwise rotor meets them in reverse, so the decoder reverses them
 * (animation_decode_frame). Read by tools/voxelgen too, which mirrors the
 * column timing inside a slice to match. Check it with the "calib" animation.
 */
#ifndef GEOMETRY_SPIN_CCW
#define GEOMETRY_SPIN_CCW 1
#endif

/**
 * Column index 0..7 → signed radius about the axis.
 * Layout: c0=-4 … c3=-1, c4=+1 … c7=+4 (no zero column; both halves lit).
 */
static inline int geometry_col_to_radius(int col)
{
    if (col < 4) {
        return col - 4;
    }
    return col - 3;
}

/** Absolute radius 1..4 for dwell weighting. */
static inline int geometry_col_abs_radius(int col)
{
    int r = geometry_col_to_radius(col);
    return r < 0 ? -r : r;
}

/** Matrix row 0..7 (0 = top) → height z (0 = bottom). */
static inline int geometry_row_to_z(int row)
{
    return NB_ROW - 1 - row;
}

/**
 * Height z (0 = bottom) → matrix row (0 = top). Out-of-range z gives an
 * out-of-range row, which volume_set() rejects.
 */
static inline int geometry_z_to_row(int z)
{
    return NB_ROW - 1 - z;
}

/** Radius 1..4 → column on the positive side (right half). */
static inline int geometry_radius_to_col_pos(int abs_r)
{
    return 3 + abs_r;
}

/** Radius 1..4 → column on the negative side (left half). */
static inline int geometry_radius_to_col_neg(int abs_r)
{
    return 4 - abs_r;
}

#ifdef __cplusplus
}
#endif

#endif  // VMOJI_GEOMETRY_H
