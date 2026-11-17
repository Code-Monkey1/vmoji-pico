// The animations compiled into the firmware, in playlist order.
//
// Built by animation_table.c from animations/playlist.h, which includes one
// generated header per animation (docs/animations.md). Edit the playlist, not
// this.

#ifndef VMOJI_ANIMATION_TABLE_H
#define VMOJI_ANIMATION_TABLE_H

#include "animation.h"

#ifdef __cplusplus
extern "C" {
#endif

extern const AnimClip *const kAnimTable[];
extern const unsigned kAnimTableCount;

#ifdef __cplusplus
}
#endif

#endif  // VMOJI_ANIMATION_TABLE_H
