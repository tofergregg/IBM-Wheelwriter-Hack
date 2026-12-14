/*
 * ww_pins.h - GPIO assignments for the Wheelwriter Interface board, Rev B.
 *
 * Bus signals reach the RP2350 through buffers:
 *   U2  SN74LVC4245A  AD0-AD7  <-> GPIO0-7   (bidirectional, DIR/OE below)
 *   U3  SN74LVC245A   A8-A15    -> GPIO8-15  (input only)
 *   U4  SN74LVC245A   A16-A19, ALE, IO/M, /WR, BUSCLK -> GPIO16-22, 42
 *
 * GPIO0-22 must stay contiguous: the PIO programs sample them as one word.
 */
#ifndef WW_PINS_H
#define WW_PINS_H

#define WW_PIN_AD0      0   /* AD0-AD7 = GPIO0-7: low address in T1, data after */
#define WW_PIN_A8       8   /* A8-A15  = GPIO8-15: valid for the whole cycle     */
#define WW_PIN_A16      16  /* A16-A19 = GPIO16-19: address only while ALE high  */
#define WW_PIN_ALE      20  /* high during T1; falling edge = address valid      */
#define WW_PIN_IO_M     21  /* high = I/O cycle, low = memory cycle              */
#define WW_PIN_WR_N     22  /* low during T2-T3 of a write (memory or I/O)       */
#define WW_PIN_BUSCLK   42  /* 1.25 MHz bus clock (not used by the PIO yet)      */

#define WW_PIN_XCVR_DIR  40 /* U2 DIR: high = bus -> Pico (listen), low = drive  */
#define WW_PIN_XCVR_OE_N 41 /* U2 /OE: low = enabled; 10k pull-up = off at reset */

#define WW_BUS_PIN_COUNT 23 /* GPIO0-22 */

#endif
