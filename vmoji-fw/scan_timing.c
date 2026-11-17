#include "scan_timing.h"

uint32_t scan_timing_step_start(uint32_t edge_us, uint32_t period_us, uint32_t i,
                                uint32_t count)
{
    if (count == 0) {
        return edge_us;
    }
    /* 64-bit product: i * period overflows 32 bits at long periods. */
    return edge_us + (uint32_t)(((uint64_t)period_us * i) / count);
}

uint32_t scan_timing_first_step(uint32_t edge_us, uint32_t period_us, uint32_t count,
                                uint32_t now_us)
{
    int32_t elapsed = (int32_t)(now_us - edge_us);
    if (elapsed <= 0 || period_us == 0) {
        return 0;
    }
    if ((uint32_t)elapsed >= period_us) {
        return count;
    }
    /* The step in progress at now: step_start(i) <= now (to the microsecond). */
    return (uint32_t)(((uint64_t)(uint32_t)elapsed * count) / period_us);
}
