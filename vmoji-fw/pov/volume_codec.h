// Voxel frame → GPIO mask step list for one revolution.
//
// Each mux step is one uint32_t with matrix pin bits set for a single active
// column (anode) and the lit row cathodes cleared (driven low). Inactive
// cathodes are driven high. Radius weighting expands outer columns into more
// equal-timed steps so DMA/Core1 can pace at a fixed interval.

#ifndef VMOJI_VOLUME_CODEC_H
#define VMOJI_VOLUME_CODEC_H

#include <stddef.h>
#include <stdint.h>

#include "MAGIC_FLAGS.h"
#include "geometry.h"
#include "volume.h"

#ifdef __cplusplus
extern "C" {
#endif

/* One mux step per unit of column weight (VMOJI_COL_WEIGHTS in MAGIC_FLAGS.h),
 * so CODEC_WEIGHT_SUM steps per slice. Derived, so it can't disagree with the
 * weights; a list of other than 8 weights fails to compile here. */
#define CODEC_SUM8_(a, b, c, d, e, f, g, h) ((a) + (b) + (c) + (d) + (e) + (f) + (g) + (h))
#define CODEC_SUM8(...) CODEC_SUM8_(__VA_ARGS__)
#define CODEC_WEIGHT_SUM CODEC_SUM8(VMOJI_COL_WEIGHTS)
_Static_assert(NB_COL == 8, "VMOJI_COL_WEIGHTS lists 8 columns");
#define CODEC_STEPS_PER_REV (ANGULAR_SLICES * CODEC_WEIGHT_SUM)

typedef struct {
    uint32_t steps[CODEC_STEPS_PER_REV];
    uint32_t blank;  /* all matrix LEDs off */
    uint32_t pin_mask;
} VolumeScanlist;

void volume_codec_init(void);

/**
 * Initialise from an explicit pin map (host tests use a canonical layout).
 * cols/rows are GPIO numbers for the eight columns and eight rows.
 */
void volume_codec_init_pins(const uint8_t cols[NB_COL], const uint8_t rows[NB_ROW]);

/** Column weight used by the bake expansion (0 if col out of range). */
uint8_t volume_codec_col_weight(int col);

/** Bake one volume frame into a fixed-rate step list. */
void volume_codec_bake(const VolumeFrame *frame, VolumeScanlist *out);

/** Encode a single static 8x8 framebuffer as 8 row-mux masks (for static mode). */
void volume_codec_bake_static_rows(const bool pixels[NB_ROW][NB_COL],
                                   uint32_t out_rows[NB_ROW],
                                   uint32_t *blank,
                                   uint32_t *pin_mask);

#ifdef __cplusplus
}
#endif

#endif  // VMOJI_VOLUME_CODEC_H
