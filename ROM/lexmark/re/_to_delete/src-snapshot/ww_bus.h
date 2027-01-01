/*
 * ww_bus.h - 8088 option-bus interface (PIO + DMA) for the Wheelwriter
 * Interface board.
 *
 * The 8088 sees:
 *   - a 32 KB read-only window at 0x80000-0x87FFF, served from a table in RAM
 *     (load an option-ROM image with ww_bus_load_rom);
 *   - any I/O ports you claim with ww_bus_set_port (e.g. 0x330/0x331).
 * Writes to memory at 0x80000 and up, and all I/O writes, are captured into a
 * ring buffer that ww_bus_get_write drains.
 *
 * Everything time-critical runs in PIO and DMA; the ARM cores only update the
 * tables and read the ring.
 */
#ifndef WW_BUS_H
#define WW_BUS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define WW_ROM_WINDOW_BASE  0x80000u
#define WW_ROM_WINDOW_SIZE  0x8000u     /* 32 KB, A0-A14 */

typedef struct {
    uint32_t addr;   /* A0-A19 (for I/O, the 16-bit port number) */
    uint8_t  data;
    bool     io;     /* true = I/O write, false = memory write */
} ww_write_t;

/* Set up GPIOs, PIO programs and DMA, and start listening. The data
 * transceiver is enabled only after every state machine is running. Returns
 * false if a PIO program could not be loaded where it must go. */
bool ww_bus_init(void);

/* Copy an option-ROM image into the window. Bytes past len read as 0xFF.
 * Safe to call while the bus is running (each entry updates atomically). */
void ww_bus_load_rom(const uint8_t *image, size_t len);

/* Change one byte of the window while running. */
void ww_bus_poke_rom(uint32_t offset, uint8_t value);

/* Claim an I/O port: reads of it return value. Call again to change the
 * value (e.g. a status register). */
void ww_bus_set_port(uint16_t port, uint8_t value);

/* Stop answering reads of a port. */
void ww_bus_release_port(uint16_t port);

/* Fetch the next captured write. Returns false if none is waiting. Call
 * often: the ring holds WW_WRITE_RING_ENTRIES writes, and if the DMA laps
 * the reader the oldest entries are silently overwritten. */
#define WW_WRITE_RING_ENTRIES 8192u
bool ww_bus_get_write(ww_write_t *w);

/* A second, independent reader of the write ring (used on core 1). It does
 * not consume entries; ww_bus_get_write still sees every write. */
uint32_t ww_bus_ring_head(void);
bool ww_bus_ring_peek(uint32_t *idx, ww_write_t *w);

/* Captured writes waiting to be read with ww_bus_get_write. */
uint32_t ww_bus_write_backlog(void);

/* Number of reads the board has answered (driven onto AD0-7) since start.
 * Call often: the hardware counter is a 4-deep FIFO that is drained here. */
uint32_t ww_bus_reads_answered(void);

/* Bring-up diagnostics: '#X' lines on stdout with the state machines'
 * program counters, the write ring's DMA position, raw bus pin levels, and
 * edge counts on ALE, IO/M and /WR from polling the pins for about 1 ms. */
void ww_bus_print_diag(void);

/* Restart the bus state machines together with empty FIFOs (see ww_bus.c). */
void ww_bus_resync(void);

/* Entries waiting in ww_drive's TX FIFO (0-4); 4 for long = out of step. */
uint32_t ww_bus_drive_backlog(void);

/* True if the write is inside the ROM window (our shared-memory mailbox). */
static inline bool ww_write_in_window(const ww_write_t *w) {
    return !w->io && w->addr >= WW_ROM_WINDOW_BASE &&
           w->addr < WW_ROM_WINDOW_BASE + WW_ROM_WINDOW_SIZE;
}

#endif
