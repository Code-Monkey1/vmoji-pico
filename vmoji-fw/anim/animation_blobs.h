// The animations embedded in the firmware image, in playlist order.
//
// Defined in a source file the build generates from animations/playlist.txt
// (scripts/embed_animations.py). Each blob is a whole .vma file; animation.c
// parses and validates it at boot.

#ifndef VMOJI_ANIMATION_BLOBS_H
#define VMOJI_ANIMATION_BLOBS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const uint8_t *data;
    uint32_t size;
} AnimBlob;

extern const AnimBlob kAnimBlobs[];
extern const unsigned kAnimBlobCount;

#ifdef __cplusplus
}
#endif

#endif  // VMOJI_ANIMATION_BLOBS_H
