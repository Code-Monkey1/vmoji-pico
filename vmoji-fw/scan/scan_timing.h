// Pure scan pacing math — shared by pio_scan.c and host tests.
//
// A revolution is scheduled against absolute time: step i of `count` starts at
// edge + i * period / count, computed exactly for every step, where `edge` is
// the index pulse's timestamp captured in the IR interrupt. Two earlier
// problems this design removes:
//
// * Accumulated error. Equal steps of a whole number of microseconds (plus an
//   estimated loop overhead) drifted: at 48 slices and ~1400 RPM the floor
//   alone ended the image about 3 % of a turn early, and the uncompensated
//   overhead pushed the other way by an amount that depended on the build.
// * Phase jitter. The scan used to start when core 0's main loop noticed the
//   index pulse, so loop latency (telemetry, a bake) rotated the whole image
//   from one turn to the next. Scheduling from the captured edge time makes a
//   late start skip the steps already past instead.
//
// Times are the low 32 bits of the microsecond clock; comparisons are
// wrap-safe for intervals under 35 minutes.

#ifndef VMOJI_SCAN_TIMING_H
#define VMOJI_SCAN_TIMING_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Start time of step `i` (0..count; i == count is the end of the revolution)
 * for a revolution that began at `edge_us` and lasts `period_us`.
 */
uint32_t scan_timing_step_start(uint32_t edge_us, uint32_t period_us, uint32_t i,
                                uint32_t count);

/**
 * The step whose time window contains `now_us`: where a scan that starts late
 * picks up. 0 if `now_us` is before the edge; `count` if the revolution is
 * already over.
 */
uint32_t scan_timing_first_step(uint32_t edge_us, uint32_t period_us, uint32_t count,
                                uint32_t now_us);

/** True once `now_us` has reached `target_us` (wrap-safe). */
static inline bool scan_timing_reached(uint32_t now_us, uint32_t target_us)
{
    return (int32_t)(now_us - target_us) >= 0;
}

#ifdef __cplusplus
}
#endif

#endif  // VMOJI_SCAN_TIMING_H
