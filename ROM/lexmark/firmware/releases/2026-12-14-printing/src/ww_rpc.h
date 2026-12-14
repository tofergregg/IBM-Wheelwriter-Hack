/*
 * ww_rpc.h - remote calls into the typewriter through the rpc module
 * (module8088/rpc.asm): the RP2350 writes a request into the window, raises
 * interrupt line 5, and the module makes the call and writes the returned
 * registers back.
 */
#ifndef WW_RPC_H
#define WW_RPC_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint8_t intno;
    uint16_t ax, bx, cx, dx, si, di, es, ds;
} ww_rpc_req_t;

/* True if the served image is the rpc module ('WWRP' block). */
bool ww_rpc_detect(const uint8_t *img, uint32_t len);

/* Queue a call. Returns false if the queue is full. */
bool ww_rpc_queue(const ww_rpc_req_t *r);

/* Print text: ASCII converted to EBCDIC (cp500), one INT 6Bh AH=07 call per
 * character. Returns how many characters were queued. */
uint32_t ww_rpc_print(const char *s);

/* Queue a carriage return and line feed. Returns the number of calls queued. */
uint32_t ww_rpc_newline(void);
void ww_rpc_set_line_feed(uint16_t units);
uint16_t ww_rpc_line_feed(void);

/* Print a line and end it. With bidi on, lines alternate direction. */
uint32_t ww_rpc_println(const char *s);
void ww_rpc_set_bidi(bool on);
bool ww_rpc_bidi(void);
void ww_rpc_set_pitch(uint8_t units);
uint8_t ww_rpc_pitch(void);
void ww_rpc_set_rtl_adjust(int16_t units);
int16_t ww_rpc_rtl_adjust(void);

/* Call for every write the 8088 makes inside the window. */
void ww_rpc_window_write(uint32_t offset, uint8_t data);

/* Call often from the main loop. */
void ww_rpc_poll(void);

#endif
