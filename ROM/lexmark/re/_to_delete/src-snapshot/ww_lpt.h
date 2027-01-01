/*
 * ww_lpt.h - IBM printer option card host-port emulation (see ww_lpt.c).
 */
#ifndef WW_LPT_H
#define WW_LPT_H

#include <stdbool.h>
#include <stdint.h>

/* pin: GPIO that drives the interrupt MOSFET on JP1-8, or -1 for none (the
 * ports are still answered, but no byte can be delivered). */
void ww_lpt_init(int pin);
bool ww_lpt_enabled(void);

/* Queue bytes to print; returns how many fit. */
uint32_t ww_lpt_queue(const uint8_t *data, uint32_t len);
uint32_t ww_lpt_pending(void);

/* Call for every write the 8088 makes to port 0x331. */
void ww_lpt_ctrl_write(uint8_t value);

/* Call often from the main loop. */
void ww_lpt_poll(void);

/* Send a Centronics INIT (printer reset), as a host does when it opens
 * the port. */
void ww_lpt_init_pulse(void);

/* Raise one interrupt with no data byte (doorbell for the rpc module), and
 * whether the port is idle and the module has said it is ready. */
void ww_lpt_kick(void);
bool ww_lpt_idle_ready(void);

/* Bring-up: drive the interrupt line by hand. */
void ww_lpt_force_irq(bool on);

/* One '#L' status line. */
void ww_lpt_status(void);

#endif
