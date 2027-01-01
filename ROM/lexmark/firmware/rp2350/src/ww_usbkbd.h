/*
 * ww_usbkbd.h - the board as a USB keyboard (HID boot keyboard, interface 3
 * of the composite device; see ww_usb_descriptors.c).
 *
 * Keys are queued from the main loop and sent as a press then a release.
 * Reports go out from TinyUSB's own task (through usbd_defer_func and the
 * report-complete callback), so nothing here races the SDK's console code.
 * This is the transport only: which typewriter keys become which USB keys is
 * decided in ww_rpc.c. A Bluetooth transport could sit beside this one.
 */
#ifndef WW_USBKBD_H
#define WW_USBKBD_H

#include <stdbool.h>
#include <stdint.h>

/* True once a host has configured the device. */
bool ww_usbkbd_connected(void);

/* Queue one key tap: HID modifier bits and usage code. False if full. */
bool ww_usbkbd_tap(uint8_t modifiers, uint8_t usage);

/* Queue the keys that type an ASCII character on a US layout. False if the
 * character has no key (or the queue is full). */
bool ww_usbkbd_type_ascii(char c);

/* The modifier bits and usage code that type an ASCII character on a US
 * layout. False if the character has no key. */
bool ww_usbkbd_ascii_key(char c, uint8_t *modifiers, uint8_t *usage);

/* Call often from the main loop. */
void ww_usbkbd_poll(void);

#endif
