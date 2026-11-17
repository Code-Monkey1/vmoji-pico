// The one translation unit that includes the generated animation headers: their
// frames are `static const`, so they must be compiled exactly once.

#include "animation_table.h"

#include "geometry.h"   /* ANGULAR_SLICES, checked by each header */
#include "led-matrix.h" /* NB_COL, NB_ROW */

/* Includes every animation header (found next to it), defines VMOJI_PLAYLIST_ENTRIES.
 * By path from the firmware root: animations/ is not on the include path. */
#include "animations/playlist.h"

const AnimClip *const kAnimTable[] = {VMOJI_PLAYLIST_ENTRIES};
const unsigned kAnimTableCount = sizeof(kAnimTable) / sizeof(kAnimTable[0]);
