/*
 * ww_usbkbd.c - see ww_usbkbd.h.
 */
#include "ww_usbkbd.h"

#include <stdio.h>
#include <string.h>

#include "pico/stdio.h"
#include "pico/time.h"
#include "hardware/sync.h"
#include "tusb.h"
#include "device/usbd_pvt.h"   /* usbd_defer_func */

#define QLEN 128u              /* power of two */

typedef struct { uint8_t mod, usage; } tap_t;

static tap_t q[QLEN];
static volatile uint32_t q_head, q_tail;   /* head: next to send (TinyUSB task); tail: main loop */
static volatile bool in_flight;            /* a report is out; its completion sends the next */
static volatile bool release_next;         /* the last report was a press */
static absolute_time_t last_kick;

static const uint8_t ascii_map[128][2] = { HID_ASCII_TO_KEYCODE };

bool ww_usbkbd_connected(void) {
    return tud_mounted();
}

bool ww_usbkbd_tap(uint8_t modifiers, uint8_t usage) {
    uint32_t t = q_tail;
    if (t - q_head >= QLEN)
        return false;
    q[t % QLEN] = (tap_t){modifiers, usage};
    __dmb();
    q_tail = t + 1;
    return true;
}

bool ww_usbkbd_ascii_key(char c, uint8_t *modifiers, uint8_t *usage) {
    unsigned char u = (unsigned char)c;
    if (u >= 128 || !ascii_map[u][1])
        return false;
    *modifiers = ascii_map[u][0] ? KEYBOARD_MODIFIER_LEFTSHIFT : 0;
    *usage = ascii_map[u][1];
    return true;
}

bool ww_usbkbd_type_ascii(char c) {
    uint8_t m, u;
    return ww_usbkbd_ascii_key(c, &m, &u) && ww_usbkbd_tap(m, u);
}

/* Runs only inside tud_task (deferred call or HID callback). */
static void pump(void *param) {
    (void)param;
    if (!tud_hid_ready()) {
        if (!tud_mounted())
            in_flight = false;   /* unplugged: start over when we are back */
        return;
    }
    uint8_t keys[6] = {0};
    if (release_next) {
        release_next = false;
        in_flight = tud_hid_keyboard_report(0, 0, keys);
        return;
    }
    if (q_head == q_tail) {
        in_flight = false;
        return;
    }
    tap_t k = q[q_head % QLEN];
    keys[0] = k.usage;
    in_flight = tud_hid_keyboard_report(0, k.mod, keys);
    if (in_flight) {
        q_head = q_head + 1;
        release_next = true;
    }
}

void tud_hid_report_complete_cb(uint8_t instance, uint8_t const *report, uint16_t len) {
    (void)instance; (void)report; (void)len;
    pump(NULL);
}

void tud_hid_report_failed_cb(uint8_t instance, hid_report_type_t type, uint8_t const *report,
                              uint16_t xferred) {
    (void)instance; (void)type; (void)report; (void)xferred;
    in_flight = false;
}

/* Required by TinyUSB. No feature reports; the LED report (Caps Lock and so
 * on) is ignored. */
uint16_t tud_hid_get_report_cb(uint8_t instance, uint8_t report_id, hid_report_type_t type,
                               uint8_t *buffer, uint16_t reqlen) {
    (void)instance; (void)report_id; (void)type; (void)buffer; (void)reqlen;
    return 0;
}

void tud_hid_set_report_cb(uint8_t instance, uint8_t report_id, hid_report_type_t type,
                           uint8_t const *buffer, uint16_t bufsize) {
    (void)instance; (void)report_id; (void)type; (void)buffer; (void)bufsize;
}

void ww_usbkbd_poll(void) {
    if (!tud_mounted()) {
        q_head = q_tail;             /* nobody to type to: drop what is queued */
        return;
    }
    if (q_head == q_tail && !release_next)
        return;
    /* The first report of a burst has to be started from inside tud_task:
     * queue a call to pump(), then run the task. stdio_flush() runs
     * tud_task under the console's lock, as the SDK's own code does. After
     * that each completed report sends the next. The 20 ms retry covers a
     * report that was never completed (a suspended host, say). */
    if (in_flight && absolute_time_diff_us(last_kick, get_absolute_time()) < 20000)
        return;
    last_kick = get_absolute_time();
    in_flight = true;
    usbd_defer_func(pump, NULL, false);
    stdio_flush();
}
