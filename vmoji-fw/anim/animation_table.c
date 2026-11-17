// The one translation unit that includes the generated animation headers: their
// frames are `static const`, so they must be compiled exactly once.

#include "animation_table.h"

#include "geometry.h"   /* ANGULAR_SLICES, checked by each header */
#include "led-matrix.h" /* NB_COL, NB_ROW */

#include "playlist.h" /* includes every animation header, defines VMOJI_PLAYLIST_ENTRIES */

const AnimClip *const kAnimTable[] = {VMOJI_PLAYLIST_ENTRIES};
const unsigned kAnimTableCount = sizeof(kAnimTable) / sizeof(kAnimTable[0]);
