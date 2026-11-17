// Animated volumes: the .vma format reader and frame decoder (SDK-free).
//
// A .vma file holds one animation made by tools/voxelgen (docs/animations.md).
// The build embeds the files listed in animations/playlist.txt as byte arrays
// (scripts/embed_animations.py); at boot each is parsed and validated once,
// here, and a frame is decoded into a VolumeFrame whenever it changes.
//
// Layout, little-endian; the Python writer is tools/voxelgen/voxelgen/vma.py,
// and the two must change together:
//
//   offset size field
//   0      4    magic "VMA1"
//   4      1    version (1)
//   5      1    header size (36); frame data starts there, so it can grow
//   6      1    slices   (must equal ANGULAR_SLICES)
//   7      1    cols     (must equal NB_COL)
//   8      1    rows     (must equal NB_ROW)
//   9      1    encoding (0 = raw)
//   10     2    frame count
//   12     2    frame duration, ms
//   14     1    loops: at least this many per playlist turn (ANIM_PLAYLIST_SLOT_MS)
//   15     1    flags: bit 0 = manual only (left out of the auto playlist);
//                other bits reserved, written as 0 and ignored when read
//   16     16   name, ASCII, NUL terminated
//   32     4    CRC-32 (zlib) of bytes 0..31 followed by the frame data
//
// A raw frame is slices * cols bytes: byte (slice * cols + col) is that column,
// bit z = height z (0 at the bottom). Slices are in scene order, counter-
// clockwise from the index seen from above.

#ifndef VMOJI_ANIMATION_H
#define VMOJI_ANIMATION_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "volume.h"

#ifdef __cplusplus
extern "C" {
#endif

#define ANIM_HEADER_MIN 36u
#define ANIM_NAME_MAX 15u
#define ANIM_FRAME_BYTES ((size_t)ANGULAR_SLICES * NB_COL)
/** Flag: only played on request (`A <n>`), never by the playlist (a test pattern). */
#define ANIM_FLAG_MANUAL 0x01u

typedef enum {
    ANIM_OK = 0,
    ANIM_ERR_SHORT,     /* shorter than its header */
    ANIM_ERR_MAGIC,
    ANIM_ERR_VERSION,
    ANIM_ERR_HEADER,    /* header size out of range */
    ANIM_ERR_ENCODING,
    ANIM_ERR_GEOMETRY,  /* made for another slice count or matrix size */
    ANIM_ERR_EMPTY,     /* no frames, or a zero frame time or loop count */
    ANIM_ERR_SIZE,      /* frame data length does not match the header */
    ANIM_ERR_CRC,
    ANIM_ERR_NAME,      /* not NUL terminated, or not printable ASCII */
} AnimStatus;

/** A validated animation. Points into the blob, which must outlive it. */
typedef struct {
    const uint8_t *frames;
    uint16_t frame_count;
    uint16_t frame_ms;
    uint8_t loops;
    uint8_t flags;
    char name[ANIM_NAME_MAX + 1];
} AnimClip;

/** Parse and validate a .vma blob, CRC included. *out is only written on ANIM_OK. */
AnimStatus animation_parse(const uint8_t *blob, size_t len, AnimClip *out);

/** Short text for a status, for logs and command acks. */
const char *animation_status_str(AnimStatus status);

/**
 * Decode frame `index` (taken modulo the frame count) into `out`, replacing
 * its contents. With spin_ccw false the slices are played in reverse, for a
 * rotor that turns clockwise (GEOMETRY_SPIN_CCW).
 */
void animation_decode_frame(const AnimClip *clip, uint32_t index, bool spin_ccw,
                            VolumeFrame *out);

/** CRC-32 as zlib computes it; pass 0 to start, the previous result to continue. */
uint32_t animation_crc32(uint32_t crc, const uint8_t *data, size_t len);

#ifdef __cplusplus
}
#endif

#endif  // VMOJI_ANIMATION_H
