/*
 * tusb_config.h - TinyUSB configuration: a composite device with
 *   interfaces 0-1  CDC serial port (the console: commands and #-lines)
 *   interface  2    Raspberry Pi reset interface (picotool reboot)
 *   interface  3    HID boot keyboard (the typewriter as a keyboard)
 * Descriptors are in ww_usb_descriptors.c; the keyboard is ww_usbkbd.c.
 */
#ifndef WW_TUSB_CONFIG_H
#define WW_TUSB_CONFIG_H

#define CFG_TUSB_RHPORT0_MODE   (OPT_MODE_DEVICE)

#define CFG_TUD_CDC             (1)
#define CFG_TUD_CDC_RX_BUFSIZE  (256)
#define CFG_TUD_CDC_TX_BUFSIZE  (256)
#define CFG_TUD_CDC_EP_BUFSIZE  (64)

#define CFG_TUD_HID             (1)
#define CFG_TUD_HID_EP_BUFSIZE  (8)

/* The reset interface has its own driver (pico_usb_reset). */
#define CFG_TUD_VENDOR          (0)

#endif
