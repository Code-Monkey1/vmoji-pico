// Core 0's optional bench interface. No link objects or SDK USB stack in a
// standalone build. Keep the switch here, away from the timing paths.
#ifndef VMOJI_HOST_LINK_H
#define VMOJI_HOST_LINK_H

#include <stdbool.h>
#include "MAGIC_FLAGS.h"

#if VMOJI_TELEMETRY
void host_link_init(void);
bool host_link_paused(void);
void host_link_poll(void);
void host_link_report(void);
void host_link_note_scan(void);
void host_link_fifo_overflow(void);
void host_link_autoshow(bool playing);
#else
static inline void host_link_init(void) {}
static inline bool host_link_paused(void) { return false; }
static inline void host_link_poll(void) {}
static inline void host_link_report(void) {}
static inline void host_link_note_scan(void) {}
static inline void host_link_fifo_overflow(void) {}
static inline void host_link_autoshow(bool playing) { (void)playing; }
#endif

#endif  // VMOJI_HOST_LINK_H
