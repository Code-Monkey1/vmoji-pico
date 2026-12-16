// Core1 command words and abort predicate (host-testable).

#ifndef VMOJI_CORE1_CMD_H
#define VMOJI_CORE1_CMD_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CORE1_CMD_START 1u
#define CORE1_CMD_STOP 2u
#define CORE1_CMD_MASK 0x3u

/*
 * A START word also carries which scanlist slot to scan and the revolution's
 * generation, so core 1 learns both atomically with the command (shared
 * variables could be half-updated by the next start) and can say exactly
 * which revolution it has finished (pov_service_release_scan).
 *   bits 0-1 command, bit 2 slot, bits 3-31 generation
 */
#define CORE1_GEN_MASK (0xFFFFFFFFu >> 3)

static inline uint32_t core1_start_word(uint8_t slot, uint32_t gen)
{
    return CORE1_CMD_START | ((uint32_t)(slot & 1u) << 2) | ((gen & CORE1_GEN_MASK) << 3);
}

static inline uint32_t core1_word_cmd(uint32_t word)
{
    return word & CORE1_CMD_MASK;
}

static inline uint8_t core1_word_slot(uint32_t word)
{
    return (uint8_t)((word >> 2) & 1u);
}

static inline uint32_t core1_word_gen(uint32_t word)
{
    return word >> 3;
}

/* Consume each heartbeat once. Unsigned wrap is another change. */
static inline bool core1_progressed(uint32_t *seen, uint32_t heartbeat)
{
    if (*seen == heartbeat) return false;
    *seen = heartbeat;
    return true;
}

/** Abort the in-progress revolution if stop was requested or a new cmd is queued. */
static inline bool core1_should_abort(bool stop_flag, bool fifo_pending)
{
    return stop_flag || fifo_pending;
}

#ifdef __cplusplus
}
#endif

#endif  // VMOJI_CORE1_CMD_H
