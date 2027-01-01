/*
 * ww_lpt.c - emulation of the IBM printer option card's host port, for use
 * with the card's own ROM (printer_option.bin) served in the window.
 *
 * What the IBM module expects, from its code:
 *   INT 7Dh (typewriter interrupt line 5) when a byte has arrived. On the
 *     card this is JP1-8, active low, open collector (7407 pin 12). On the
 *     Rev B board it is a bodge: a GPIO drives an N-MOSFET that pulls J1-8.
 *   Port 0x331 read: bit 2 = 1 for a data byte, 0 for a Centronics INIT.
 *   Port 0x330 read: the data byte.
 *   Port 0x331 writes: a control latch. Seen so far:
 *     10 70 00     card reset (boot, and printer mode off)
 *     37 77 67     printer mode on (Code+5)
 *     17 77 77 75 67   for every byte: 17 right after reading it, 67 when
 *                  the module is ready for the next one
 *   Bits 6:4 = 110 (as in 67h) = "on and ready".
 *
 * Everything time-critical runs on core 1, which watches the write ring:
 *   - it releases JP1-8 on the handler's first write to 0x331 (if the line
 *     is still low when the handler unmasks line 5, the byte is taken twice);
 *   - it presents the next byte as soon as the module writes 67h, as a real
 *     host's parallel port would within microseconds. Core 0's main loop
 *     (USB, logging) took milliseconds per byte, which the module may treat
 *     as the end of a burst.
 * Core 0 only queues bytes and reports.
 */
#include "ww_lpt.h"

#include <stdio.h>

#include "hardware/gpio.h"
#include "hardware/sync.h"
#include "pico/multicore.h"
#include "pico/time.h"
#include "ww_bus.h"

#define QUEUE_SIZE 4096u
#define ACK_TIMEOUT_US 200000

static int irq_pin = -1;

/* Byte queue: core 0 produces (q_tail), core 1 consumes (q_head). */
static uint8_t queue[QUEUE_SIZE];
static volatile uint32_t q_head, q_tail;

/* Owned by core 1; core 0 only reads them for the status line. */
enum { IDLE, ASSERTED, BUSY };
static volatile int state = IDLE;
static volatile uint8_t last_ctrl;
static volatile bool ctrl_seen;
static volatile uint32_t sent, timeouts, cycle_max_us, cycle_sum_us, cycles;
static volatile bool timeout_flag;          /* core 1 -> core 0: report it */

/* Core 0 -> core 1 requests. */
static volatile bool init_request;
static volatile bool kick_request;
static bool init_in_flight;                 /* core 1 only */

static bool ready(uint8_t ctrl) {
    return (ctrl & 0x70) == 0x60;
}

static void line(bool low) {
    gpio_put((uint)irq_pin, low);           /* high = MOSFET on = JP1-8 low */
}

static void core1_main(void) {
    uint32_t idx = ww_bus_ring_head();
    absolute_time_t asserted_at = get_absolute_time();
    for (;;) {
        ww_write_t w;
        while (ww_bus_ring_peek(&idx, &w)) {
            if (!w.io || w.addr != 0x331)
                continue;
            last_ctrl = w.data;
            ctrl_seen = true;
            if (state == ASSERTED) {
                line(false);                /* the handler has the byte */
                state = BUSY;
            }
            if (state == BUSY && (ready(w.data) || init_in_flight)) {
                /* After an INIT the module may reset its card (10 70 00)
                 * instead of returning to 67h, so do not wait for ready. */
                if (init_in_flight) {
                    init_in_flight = false;
                    ww_bus_set_port(0x331, 0x04);
                }
                uint32_t us = (uint32_t)absolute_time_diff_us(asserted_at, get_absolute_time());
                cycle_sum_us += us;
                cycles++;
                if (us > cycle_max_us)
                    cycle_max_us = us;
                state = IDLE;
            }
        }

        if (state == ASSERTED &&
            absolute_time_diff_us(asserted_at, get_absolute_time()) > ACK_TIMEOUT_US) {
            line(false);
            state = IDLE;
            timeouts++;
            timeout_flag = true;
            if (init_in_flight) {
                init_in_flight = false;
                ww_bus_set_port(0x331, 0x04);
            }
        }

        if (state != IDLE || !ctrl_seen)
            continue;
        if (kick_request) {
            /* Doorbell for the rpc module: an interrupt with no data byte. */
            kick_request = false;
        } else if (init_request) {
            /* Centronics INIT: an interrupt with status bit 2 clear. */
            init_request = false;
            init_in_flight = true;
            ww_bus_set_port(0x331, 0x00);
        } else if (ready(last_ctrl) && q_head != q_tail) {
            uint32_t h = q_head;
            ww_bus_set_port(0x330, queue[h]);
            ww_bus_set_port(0x331, 0x04);
            __dmb();
            q_head = (h + 1) % QUEUE_SIZE;
            sent++;
        } else {
            continue;
        }
        state = ASSERTED;
        asserted_at = get_absolute_time();
        line(true);
    }
}

void ww_lpt_init(int pin) {
    irq_pin = pin;
    ww_bus_set_port(0x331, 0x04);           /* "data byte", not INIT */
    ww_bus_set_port(0x330, 0x00);
    if (pin >= 0) {
        gpio_init((uint)pin);
        gpio_put((uint)pin, 0);
        gpio_set_dir((uint)pin, GPIO_OUT);
        multicore_launch_core1(core1_main);
    }
}

bool ww_lpt_enabled(void) {
    return irq_pin >= 0;
}

uint32_t ww_lpt_queue(const uint8_t *data, uint32_t len) {
    uint32_t n = 0, t = q_tail;
    while (n < len && ((t + 1) % QUEUE_SIZE) != q_head) {
        queue[t] = data[n++];
        t = (t + 1) % QUEUE_SIZE;
    }
    __dmb();
    q_tail = t;
    return n;
}

uint32_t ww_lpt_pending(void) {
    return (q_tail - q_head) % QUEUE_SIZE;
}

void ww_lpt_ctrl_write(uint8_t value) {
    (void)value;                            /* core 1 tracks 0x331 itself */
}

void ww_lpt_kick(void) {
    kick_request = true;
}

bool ww_lpt_idle_ready(void) {
    return irq_pin >= 0 && state == IDLE && ctrl_seen && ready(last_ctrl) && !kick_request &&
           !init_request && q_head == q_tail;
}

void ww_lpt_init_pulse(void) {
    init_request = true;
}

void ww_lpt_poll(void) {
    if (timeout_flag) {
        timeout_flag = false;
        printf("#P lpt: no response to the interrupt (is printer mode on? Code+5)\n");
    }
}

void ww_lpt_force_irq(bool on) {
    if (irq_pin >= 0)
        line(on);
    printf("#OK irq %s (pin %d)%s\n", on ? "on: JP1-8 pulled low" : "off", irq_pin,
           irq_pin < 0 ? " - no pin configured" : "");
}

void ww_lpt_status(void) {
    uint32_t n = cycles;
    printf("#L irq_pin=%d ready=%d ctrl=%02x state=%d queued=%lu sent=%lu timeouts=%lu "
           "byte_us avg=%lu max=%lu\n",
           irq_pin, ctrl_seen && ready(last_ctrl), last_ctrl, state,
           (unsigned long)ww_lpt_pending(), (unsigned long)sent, (unsigned long)timeouts,
           (unsigned long)(n ? cycle_sum_us / n : 0), (unsigned long)cycle_max_us);
}
