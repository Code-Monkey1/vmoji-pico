// Which animation frame to show, from the elapsed time (SDK-free).
//
// Frame timing is in milliseconds of wall time, not revolutions, so an
// animation plays at the same speed at any RPM; frames shorter than a turn are
// skipped. The player only decides (clip, frame); pov_service decodes and bakes
// when that changes.

#ifndef VMOJI_ANIM_PLAYER_H
#define VMOJI_ANIM_PLAYER_H

#include <stdbool.h>
#include <stdint.h>

#include "animation.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * In the playlist, each animation plays about this long: the whole number of
 * its loops closest to it (at least one, and at least the clip's own `loops`).
 * A 4 s candle plays 4 times (16 s); the 21.6 s alphabet plays once.
 */
#define ANIM_PLAYLIST_SLOT_MS 15000u

typedef enum {
    ANIM_PLAY_STOPPED = 0, /* no animation: the built-in volume shows */
    ANIM_PLAY_ONE,         /* one clip, looping forever */
    ANIM_PLAY_ALL,         /* every clip in turn for about slot_ms each, wrapping */
} AnimPlayMode;

typedef struct {
    const AnimClip *clips;
    uint8_t count;
    AnimPlayMode mode;
    uint8_t clip;
    uint32_t frame;
    uint32_t start_ms; /* when the current clip started */
    uint32_t slot_ms;  /* playlist time per clip (ANIM_PLAYLIST_SLOT_MS); 0: just `loops` */
    bool fresh;        /* the next update reports a change even if (clip, frame) did not */
} AnimPlayer;

void anim_player_init(AnimPlayer *p, const AnimClip *clips, uint8_t count);

/** Loop clip `index`. Returns false (and changes nothing) if out of range. */
bool anim_player_play(AnimPlayer *p, int index, uint32_t now_ms);

/** Play every clip in turn from the first, skipping manual-only ones
 * (ANIM_FLAG_MANUAL). Returns false if there are none to play. */
bool anim_player_play_all(AnimPlayer *p, uint32_t now_ms);

void anim_player_stop(AnimPlayer *p);

bool anim_player_active(const AnimPlayer *p);
AnimPlayMode anim_player_mode(const AnimPlayer *p);

/**
 * Advance to `now_ms`. Returns true if the frame to show changed since the
 * previous call, and always on the first call after play / play_all.
 */
bool anim_player_update(AnimPlayer *p, uint32_t now_ms);

/** The current clip, or NULL when stopped. */
const AnimClip *anim_player_clip(const AnimPlayer *p);
/** Index of the current clip, or -1 when stopped. */
int anim_player_clip_index(const AnimPlayer *p);
uint32_t anim_player_frame(const AnimPlayer *p);

#ifdef __cplusplus
}
#endif

#endif  // VMOJI_ANIM_PLAYER_H
