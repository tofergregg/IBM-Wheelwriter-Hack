/*
 * ww_dump.h - turns the dump module's mailbox writes into text lines for
 * the host tool (tools/wwdump.py). No hardware dependencies, so the same
 * code runs in the host-side test (tools/test_dump.sh).
 *
 * Output lines:
 *   #B <al>                         dump started; al = boot-mode byte
 *   #R <segment> <paragraphs>       region start (hex)
 *   D <hex bytes>                   up to 32 data bytes
 *   #E <sum 8088> <sum here> <count>  region end: both sums and byte count
 *   #T                              8088 stopped honouring flow control
 *   #Z                              dump finished
 *   #? <offset> <byte>              unexpected mailbox write (protocol error)
 */
#ifndef WW_DUMP_H
#define WW_DUMP_H

#include <stdbool.h>
#include <stdint.h>

typedef void (*ww_emit_fn)(const char *line);

void ww_dump_init(ww_emit_fn emit);

/* Offer one write inside the window (offset 0-0x7FFF). Returns true if it
 * was a mailbox write and has been consumed. */
bool ww_dump_feed(uint32_t window_offset, uint8_t data);

#endif
