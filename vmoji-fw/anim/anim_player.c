#include "anim_player.h"

#include <stddef.h>

static uint32_t clip_ms(const AnimClip *c)
{
    return (uint32_t)c->frame_count * c->frame_ms;
}

/* Loops of clip c in one playlist turn: the whole number closest to slot_ms. */
static uint32_t playlist_loops(const AnimPlayer *p, const AnimClip *c)
{
    uint32_t len = clip_ms(c);
    uint32_t loops = len ? (p->slot_ms + len / 2u) / len : 1u;
    if (loops < c->loops) {
        loops = c->loops;
    }
    return loops ? loops : 1u;
}

void anim_player_init(AnimPlayer *p, const AnimClip *clips, uint8_t count)
{
    p->clips = clips;
    p->count = clips != NULL ? count : 0;
    p->mode = ANIM_PLAY_STOPPED;
    p->clip = 0;
    p->frame = 0;
    p->start_ms = 0;
    p->slot_ms = ANIM_PLAYLIST_SLOT_MS;
    p->fresh = false;
}

bool anim_player_play(AnimPlayer *p, int index, uint32_t now_ms)
{
    if (index < 0 || index >= p->count) {
        return false;
    }
    p->mode = ANIM_PLAY_ONE;
    p->clip = (uint8_t)index;
    p->frame = 0;
    p->start_ms = now_ms;
    p->fresh = true;
    return true;
}

static bool in_playlist(const AnimPlayer *p, uint8_t index)
{
    return (p->clips[index].flags & ANIM_FLAG_MANUAL) == 0;
}

/* The next clip after `from` that the playlist plays (wrapping), or `from`. */
static uint8_t next_in_playlist(const AnimPlayer *p, uint8_t from)
{
    for (uint8_t k = 1; k <= p->count; k++) {
        uint8_t i = (uint8_t)((from + k) % p->count);
        if (in_playlist(p, i)) {
            return i;
        }
    }
    return from;
}

bool anim_player_play_all(AnimPlayer *p, uint32_t now_ms)
{
    if (p->count == 0) {
        return false;
    }
    uint8_t first = next_in_playlist(p, (uint8_t)(p->count - 1u));
    if (!in_playlist(p, first)) {
        return false; /* every clip is manual-only */
    }
    p->mode = ANIM_PLAY_ALL;
    p->clip = first;
    p->frame = 0;
    p->start_ms = now_ms;
    p->fresh = true;
    return true;
}

void anim_player_stop(AnimPlayer *p)
{
    p->mode = ANIM_PLAY_STOPPED;
    p->fresh = false;
}

bool anim_player_active(const AnimPlayer *p)
{
    return p->mode != ANIM_PLAY_STOPPED;
}

AnimPlayMode anim_player_mode(const AnimPlayer *p)
{
    return p->mode;
}

bool anim_player_update(AnimPlayer *p, uint32_t now_ms)
{
    if (p->mode == ANIM_PLAY_STOPPED) {
        return false;
    }
    uint8_t old_clip = p->clip;
    uint32_t old_frame = p->frame;

    /* Unsigned difference: correct across the 49-day wrap of a ms clock. */
    uint32_t elapsed = now_ms - p->start_ms;
    const AnimClip *c = &p->clips[p->clip];

    if (p->mode == ANIM_PLAY_ALL) {
        /* Hand over to the next clip(s) once this one has played its loops.
         * Start times advance by whole clip durations, so the playlist keeps
         * time even if update() is called late. Bounded: a long gap (a stall
         * longer than the whole playlist) restarts the current clip instead
         * of spinning through many turns. */
        for (unsigned guard = 0; guard <= p->count; guard++) {
            /* 64-bit: frames x ms x loops can exceed 32 bits in a legal header. */
            uint64_t span64 = (uint64_t)clip_ms(c) * playlist_loops(p, c);
            if (elapsed < span64) {
                break;
            }
            uint32_t span = (uint32_t)span64;
            if (guard == p->count) {
                elapsed = 0;
                p->start_ms = now_ms;
                break;
            }
            elapsed -= span;
            p->start_ms += span;
            p->clip = next_in_playlist(p, p->clip);
            c = &p->clips[p->clip];
        }
    }

    p->frame = (elapsed / c->frame_ms) % c->frame_count;

    bool changed = p->fresh || p->clip != old_clip || p->frame != old_frame;
    p->fresh = false;
    return changed;
}

const AnimClip *anim_player_clip(const AnimPlayer *p)
{
    return p->mode == ANIM_PLAY_STOPPED ? NULL : &p->clips[p->clip];
}

int anim_player_clip_index(const AnimPlayer *p)
{
    return p->mode == ANIM_PLAY_STOPPED ? -1 : (int)p->clip;
}

uint32_t anim_player_frame(const AnimPlayer *p)
{
    return p->frame;
}
