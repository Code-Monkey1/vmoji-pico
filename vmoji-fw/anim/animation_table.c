// The one translation unit that includes the generated animation headers: their
// frames are `static const`, so they must be compiled exactly once.

#include "animation_table.h"

#include "geometry.h"   /* ANGULAR_SLICES, checked by each header */
#include "led-matrix.h" /* NB_COL, NB_ROW */

/* Compare every dwell in order, including changes that preserve the sum. */
#define VMOJI_WEIGHTS_MATCH_(a,b,c,d,e,f,g,h,A,B,C,D,E,F,G,H) \
    ((a)==(A) && (b)==(B) && (c)==(C) && (d)==(D) && \
     (e)==(E) && (f)==(F) && (g)==(G) && (h)==(H))
#define VMOJI_EXPAND_WEIGHTS(...) VMOJI_WEIGHTS_MATCH_(__VA_ARGS__)
#define VMOJI_WEIGHTS_MATCH(...) VMOJI_EXPAND_WEIGHTS(VMOJI_COL_WEIGHTS, __VA_ARGS__)

/* Includes every animation header (found next to it), defines VMOJI_PLAYLIST_ENTRIES.
 * By path from the firmware root: animations/ is not on the include path. */
#include "animations/playlist.h"

const AnimClip *const kAnimTable[] = {VMOJI_PLAYLIST_ENTRIES};
const unsigned kAnimTableCount = sizeof(kAnimTable) / sizeof(kAnimTable[0]);
