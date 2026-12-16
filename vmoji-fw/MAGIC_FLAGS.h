// MAGIC_FLAGS.h: every value you tune or calibrate, in one place.
//
// This is the only file to edit when bringing up, calibrating or tuning the
// display. Everything else derives from it. Each value can also be overridden
// from the build (`-DNAME=value`), hence the #ifndef guards.
//
// After changing ANGULAR_SLICES, GEOMETRY_SPIN_CCW or VMOJI_COL_WEIGHTS,
// regenerate the animations (tools/voxelgen reads them from here, see
// docs/animations.md); the build refuses animations made for another slice
// count, spin direction or column dwell sequence.

#ifndef VMOJI_MAGIC_FLAGS_H
#define VMOJI_MAGIC_FLAGS_H

// ---------------------------------------------------------------------------
// 1. Build mode: bring-up / calibration versus production
// ---------------------------------------------------------------------------

/* Pick one boot screen. All POV choices use the real IR index, start without
 * a host and stay in POV when the rotor stops (dark until lock returns).
 * Use BOOT_PLAYLIST for the show, BOOT_L to check for a doubled image. */
#define BOOT_BENCH     0  // Static demo, optional auto-show
#define BOOT_L         1  // Left-hand L, one slice per face
#define BOOT_INDEX_BAR 2  // Full diameter, one slice per face
#define BOOT_CALIB     3  // Voxelgen orientation still
#define BOOT_PLAYLIST  4  // Loop the show, skipping manual test patterns
#ifndef VMOJI_BOOT_MODE
#define VMOJI_BOOT_MODE BOOT_L
#endif

/* USB CDC lets picotool reboot into BOOTSEL even without telemetry.
 * Set to 0 to omit USB and hold BOOTSEL to reflash. Keep both switches
 * literal 0 or 1 for CMake. */
#ifndef VMOJI_USB
#define VMOJI_USB 1
#endif

/* 0 strips commands (their replies are telemetry), telemetry and UART.
 * For a dashboard session use 1 and BOOT_BENCH. */
#ifndef VMOJI_TELEMETRY
#define VMOJI_TELEMETRY 0
#endif

/**
 * 0: production, for a motor (the default). 1: bring-up by hand, for slow,
 * irregular index pulses (a rotor turned by hand, a pencil through the beam;
 * docs/bring-up.md). Never fly 1 on a spinning display: it trusts every pulse.
 * What changes is described in rotation/rotation_estimator.h.
 */
#ifndef ROTATION_HAND_SPIN
#define ROTATION_HAND_SPIN 0
#endif

/** BOOT_BENCH only. 1: play the animations on their own when the rotor spins up (anim/autoshow.h).
 * Ignored (off) while ROTATION_HAND_SPIN is 1. */
#ifndef AUTOSHOW_AT_BOOT
#define AUTOSHOW_AT_BOOT 1
#endif

/* BOOT_BENCH: what the matrix plays from power-up until the host sends a display command
 * (see commands.h). BOOT_DEMO_NONE boots dark. One of BootDemoId (boot_demo.h). */
#ifndef VMOJI_BOOT_DEMO
#define VMOJI_BOOT_DEMO BOOT_DEMO_PIXEL_WALK
#endif

// ---------------------------------------------------------------------------
// 2. Geometry: check these with the `calib` animation (docs/animations.md)
// ---------------------------------------------------------------------------

/**
 * Angular slices per revolution (software division of the IR index).
 *
 * 48: the LED dot is about 13 degrees wide at the outer radius, so slices finer
 * than about 7.5 degrees buy little, and 48 divides by 2, 3, 4, 6, 8 and 12.
 * Animations (the headers in animations/) are generated for this exact count: change it, and
 * regenerate them (tools/voxelgen, docs/animations.md); the build refuses a
 * mismatch.
 */
#ifndef ANGULAR_SLICES
#define ANGULAR_SLICES 48
#endif

/**
 * 1 if the rotor turns counter-clockwise seen from above, 0 if clockwise.
 *
 * Animations store slices in scene order (counter-clockwise from the index);
 * a clockwise rotor meets them in reverse, so the decoder reverses them
 * (animation_decode_frame). Read by tools/voxelgen too, which mirrors the
 * column timing inside a slice to match. Check it with the "calib" animation.
 */
#ifndef GEOMETRY_SPIN_CCW
#define GEOMETRY_SPIN_CCW 0
#endif

/* Built-in L and index bar only. Positive moves the rear pass later in
 * the turn, negative earlier. Units are mux steps, up to one slice. */
#ifndef POV_PLANE_REAR_TRIM_STEPS
#define POV_PLANE_REAR_TRIM_STEPS 0
#endif
/* L only. Set to 1 to move the rear pass one LED towards the pivot,
 * clipping the innermost foot pixel. Leave zero for a centred matrix. */
#ifndef POV_L_REAR_INSET_COLS
#define POV_L_REAR_INSET_COLS 0
#endif

/**
 * Mitxela-style relative on-time per column index 0..7 (outer brighter /
 * longer), in scan order inside a slice: eight whole numbers, no braces. One
 * mux step per unit, so their sum is the steps per slice (32 x 48 slices =
 * 1536 per turn; more steps means shorter ones). 7:5:3:1 is proportional to
 * each column's radius, which makes a full ring equally bright at every radius.
 */
#ifndef VMOJI_COL_WEIGHTS
#define VMOJI_COL_WEIGHTS 7, 5, 3, 1, 1, 3, 5, 7
#endif

// ---------------------------------------------------------------------------
// 3. LED timing
// ---------------------------------------------------------------------------

/**
 * Microseconds after blank before asserting row/column drive (anti-ghosting).
 * Paid on every mux step: at high RPM it is what dims the image (a step is
 * period / 1536), so shorten it if the scope shows no ghosting.
 */
#ifndef MATRIX_BLANK_SETTLE_US
#define MATRIX_BLANK_SETTLE_US 5
#endif

/** Static mode: lit time per row during one full matrix_refresh() scan (`D` changes it). */
#ifndef MATRIX_ROW_DWELL_US
#define MATRIX_ROW_DWELL_US 400
#endif

// ---------------------------------------------------------------------------
// 4. Rotation tracking (rotation/rotation_estimator.h, rotation/ir_debounce.h)
// ---------------------------------------------------------------------------

/* Generous next to a ~3 ms scan: long enough that a slow interval is never
 * mistaken for a hang, short enough that a real lockup recovers on its own. */
#ifndef WATCHDOG_TIMEOUT_MS
#define WATCHDOG_TIMEOUT_MS 2000
#endif

/* Core 1 also checks in while waiting for an index. */
#ifndef CORE1_IDLE_POLL_US
#define CORE1_IDLE_POLL_US 50000u
#endif

/* One stray pulse can split a turn into two equal halves. Require a
 * further interval before trusting that speed. */
#ifndef ROT_EST_LOCK_INTERVALS
#define ROT_EST_LOCK_INTERVALS 3u
#endif

/** Default: ignore edges within 500 µs of the last accepted edge. */
#ifndef IR_REFRACTORY_US
#define IR_REFRACTORY_US 500u
#endif

/* Production: ignore repeat index edges in the first part of a measured
 * turn (in sixteenths). ROT_EST_MIN_PERIOD_US also applies during startup. */
#ifndef ROT_EST_GUARD_SIXTEENTHS
#define ROT_EST_GUARD_SIXTEENTHS 2u
#endif

/* Allowed period jitter during acquisition and phase error after lock.
 * A half-turn reflection must never start the reverse pass. */
#ifndef ROT_EST_PHASE_SIXTEENTHS
#define ROT_EST_PHASE_SIXTEENTHS 2u
#endif

/* Bring-up averaging: 3/4 old, 1/4 new. */
#ifndef ROT_EST_EMA_NUM
#define ROT_EST_EMA_NUM 3u
#endif
#ifndef ROT_EST_EMA_DEN
#define ROT_EST_EMA_DEN 4u
#endif
/** Shortest period accepted: 12000 RPM. Contact bounce is shorter. */
#ifndef ROT_EST_MIN_PERIOD_US
#define ROT_EST_MIN_PERIOD_US 5000u
#endif
/** Longest period accepted: the slowest the display works at (1 s = 60 RPM).
 * It still works there, as a sweeping half-built image (about one full redraw
 * per second); it looks like a volume from about 1500 RPM. */
#ifndef ROT_EST_MAX_PERIOD_US
#define ROT_EST_MAX_PERIOD_US 1000000u
#endif
/** Sync is lost (the display blanks) after this many periods without a pulse,
 * so a stopping rotor blanks fast at speed and a slow one is still tolerated. */
#ifndef ROT_EST_LOSS_PERIODS
#define ROT_EST_LOSS_PERIODS 3u
#endif
/** ...but never sooner than this, so a glitchy sensor at high RPM doesn't blink. */
#ifndef ROT_EST_LOSS_MIN_US
#define ROT_EST_LOSS_MIN_US 50000u
#endif
/** Production: consecutive outliers that replace the estimate. */
#ifndef ROT_EST_OUTLIERS_TO_ADOPT
#define ROT_EST_OUTLIERS_TO_ADOPT 3u
#endif

/** Nominal sim rate used when no IR sensor is attached (`M sim`). */
#ifndef ROTATION_SIM_RPM
#define ROTATION_SIM_RPM 1000u
#endif

// ---------------------------------------------------------------------------
// 5. Auto-show and the playlist (anim/autoshow.h, anim/anim_player.h)
// ---------------------------------------------------------------------------

/** The show starts after this many steady revolutions (about half a second at
 * 1400 RPM)... */
#ifndef AUTOSHOW_LOCK_REVS
#define AUTOSHOW_LOCK_REVS 12u
#endif
/** ...or after AUTOSHOW_LOCK_MS of steady spinning with at least
 * AUTOSHOW_LOCK_MIN_REVS steady revolutions, whichever comes first: at 60 RPM,
 * twelve turns would take twelve seconds. */
#ifndef AUTOSHOW_LOCK_MS
#define AUTOSHOW_LOCK_MS 2000u
#endif
#ifndef AUTOSHOW_LOCK_MIN_REVS
#define AUTOSHOW_LOCK_MIN_REVS 3u
#endif
/** How far a revolution may differ from the previous one and count as steady, in
 * 1/16ths of the period (2/16 = 12.5 %). A rotor spinning up changes faster. */
#ifndef AUTOSHOW_STEADY_SIXTEENTHS
#define AUTOSHOW_STEADY_SIXTEENTHS 2u
#endif
/** The rotor stopped: no index pulse for AUTOSHOW_STOP_PERIODS periods while
 * showing, and at least AUTOSHOW_STOP_MIN_US. Then back to static mode. */
#ifndef AUTOSHOW_STOP_PERIODS
#define AUTOSHOW_STOP_PERIODS 3u
#endif
#ifndef AUTOSHOW_STOP_MIN_US
#define AUTOSHOW_STOP_MIN_US 500000u
#endif

/**
 * In the playlist, each animation plays about this long: the whole number of
 * its loops closest to it (at least one, and at least the clip's own `loops`).
 * A 4 s candle plays 3 times (12 s); the 21.6 s alphabet plays once.
 */
#ifndef ANIM_PLAYLIST_SLOT_MS
#define ANIM_PLAYLIST_SLOT_MS 10000u
#endif

/** Most animations the firmware loads from the playlist; extra ones are skipped
 * (and `voxelgen check` refuses a longer playlist: MAX_CLIPS in lint.py). */
#ifndef POV_MAX_CLIPS
#define POV_MAX_CLIPS 32
#endif

#endif  // VMOJI_MAGIC_FLAGS_H
