// Auto-show: play the animations when the rotor spins up (SDK-free).
//
// A spinning rotor has no data link, so the board must start the show on its
// own. While waiting, it watches the index pulses; after AUTOSHOW_LOCK_REVS
// consecutive revolutions with a steady, plausible period it asks for pov mode
// and the playlist. When the pulses stop for AUTOSHOW_STOP_US it asks to go
// back to static mode, and waits again.
//
// Any display command from a host turns auto-show off (the host is in
// control), until `A auto` turns it back on. It never reacts to sim mode's
// simulated index.

#ifndef VMOJI_AUTOSHOW_H
#define VMOJI_AUTOSHOW_H

#include <stdbool.h>
#include <stdint.h>

#include "rotation_sync.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Steady revolutions before the show starts: about half a second at 1400 RPM. */
#define AUTOSHOW_LOCK_REVS 12u
/** How far a revolution may differ from the previous one and count as steady, in
 * 1/16ths of the period (2/16 = 12.5 %). A rotor spinning up changes faster. */
#define AUTOSHOW_STEADY_SIXTEENTHS 2u
/** No index pulse for this long while showing: the rotor stopped. */
#define AUTOSHOW_STOP_US 500000u

typedef enum {
    AUTOSHOW_OFF = 0, /* a host is in control */
    AUTOSHOW_WAITING, /* watching the index for a steady spin */
    AUTOSHOW_SHOWING, /* the show is on; watching for the rotor to stop */
} AutoshowState;

typedef enum {
    AUTOSHOW_NONE = 0,
    AUTOSHOW_START, /* switch to pov mode and play the playlist */
    AUTOSHOW_STOP,  /* switch back to static mode */
} AutoshowAction;

typedef struct {
    AutoshowState state;
    uint32_t last_rev;
    uint32_t last_edge_us;
    uint32_t last_period_us;
    bool have_edge;
    uint8_t steady;
} Autoshow;

void autoshow_init(Autoshow *a, bool enabled);

/**
 * Feed the live rotation snapshot (rev_count, edge_us, sim) and the current
 * time. Call often (every main-loop pass): a skipped revolution resets the
 * steady count. Returns what to do, at most once per transition.
 */
AutoshowAction autoshow_update(Autoshow *a, const RotationSnapshot *rot, uint32_t now_us);

/** A host took over the display: stop reacting until autoshow_enable(). */
void autoshow_host_takeover(Autoshow *a);

/** Watch for a spin again (the `A auto` command). */
void autoshow_enable(Autoshow *a);

AutoshowState autoshow_state(const Autoshow *a);

#ifdef __cplusplus
}
#endif

#endif  // VMOJI_AUTOSHOW_H
