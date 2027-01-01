/*
 * ww_usb_descriptors.c - USB descriptors for the Wheelwriter Interface:
 * the SDK's stdio CDC descriptors (pico_stdio_usb/stdio_usb_descriptors.c,
 * MIT licensed, Raspberry Pi and Damien P. George) plus a HID boot keyboard.
 *
 * The CDC port stays interface 0, so the serial device keeps the name it had
 * (/dev/cu.usbmodem...1 on macOS) and the host tools find it as before. The
 * reset interface stays interface 2, where the SDK's Microsoft OS 2.0
 * descriptor expects it.
 */
#include "pico/stdio_usb.h"
#include "pico/usb_reset.h"
#include "pico/unique_id.h"
#include "tusb.h"

#define USBD_VID (0x2E8A)          /* Raspberry Pi */
#define USBD_PID (0x0009)          /* Pico SDK CDC (RP2350) */
#define USBD_BCD_DEVICE (0x0110)   /* changed from the SDK's 0100h: new interface set */

#define USBD_ITF_CDC       (0)     /* two interfaces */
#define USBD_ITF_RPI_RESET (2)
#define USBD_ITF_HID       (3)
#define USBD_ITF_MAX       (4)
static_assert(USBD_ITF_RPI_RESET == PICO_USB_RESET_MS_OS_20_DESCRIPTOR_ITF, "reset interface number");

#define USBD_CDC_EP_CMD (0x81)
#define USBD_CDC_EP_OUT (0x02)
#define USBD_CDC_EP_IN  (0x82)
#define USBD_HID_EP_IN  (0x83)
#define USBD_HID_POLL_MS (5)

enum { STR_LANG, STR_MANUF, STR_PRODUCT, STR_SERIAL, STR_CDC, STR_RESET, STR_HID, STR_COUNT };

static const uint8_t hid_report_desc[] = { TUD_HID_REPORT_DESC_KEYBOARD() };

#define USBD_DESC_LEN (TUD_CONFIG_DESC_LEN + TUD_CDC_DESC_LEN + TUD_RPI_RESET_DESC_LEN + TUD_HID_DESC_LEN)

static const tusb_desc_device_t desc_device = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0210,              /* with the MS OS 2.0 descriptor, as the SDK does */
    .bDeviceClass = TUSB_CLASS_MISC,
    .bDeviceSubClass = MISC_SUBCLASS_COMMON,
    .bDeviceProtocol = MISC_PROTOCOL_IAD,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = USBD_VID,
    .idProduct = USBD_PID,
    .bcdDevice = USBD_BCD_DEVICE,
    .iManufacturer = STR_MANUF,
    .iProduct = STR_PRODUCT,
    .iSerialNumber = STR_SERIAL,
    .bNumConfigurations = 1,
};

static const uint8_t desc_cfg[USBD_DESC_LEN] = {
    TUD_CONFIG_DESCRIPTOR(1, USBD_ITF_MAX, 0, USBD_DESC_LEN, 0, 250),
    TUD_CDC_DESCRIPTOR(USBD_ITF_CDC, STR_CDC, USBD_CDC_EP_CMD, 8,
                       USBD_CDC_EP_OUT, USBD_CDC_EP_IN, 64),
    TUD_RPI_RESET_DESCRIPTOR(USBD_ITF_RPI_RESET, STR_RESET),
    TUD_HID_DESCRIPTOR(USBD_ITF_HID, STR_HID, HID_ITF_PROTOCOL_KEYBOARD,
                       sizeof(hid_report_desc), USBD_HID_EP_IN, CFG_TUD_HID_EP_BUFSIZE,
                       USBD_HID_POLL_MS),
};

static char serial_str[PICO_UNIQUE_BOARD_ID_SIZE_BYTES * 2 + 1];

static const char *const desc_str[STR_COUNT] = {
    [STR_MANUF] = "Wheelwriter Interface",
    [STR_PRODUCT] = "Wheelwriter Interface",
    [STR_SERIAL] = serial_str,
    [STR_CDC] = "Wheelwriter Console",
    [STR_RESET] = "Reset",
    [STR_HID] = "Wheelwriter Keyboard",
};

const uint8_t *tud_descriptor_device_cb(void) {
    return (const uint8_t *)&desc_device;
}

const uint8_t *tud_descriptor_configuration_cb(uint8_t index) {
    (void)index;
    return desc_cfg;
}

const uint8_t *tud_hid_descriptor_report_cb(uint8_t instance) {
    (void)instance;
    return hid_report_desc;
}

const uint16_t *tud_descriptor_string_cb(uint8_t index, uint16_t langid) {
    (void)langid;
    static uint16_t buf[32];
    if (!serial_str[0])
        pico_get_unique_board_id_string(serial_str, sizeof serial_str);
    uint8_t len;
    if (index == STR_LANG) {
        buf[1] = 0x0409;           /* English */
        len = 1;
    } else {
        if (index >= STR_COUNT || !desc_str[index])
            return NULL;
        const char *s = desc_str[index];
        for (len = 0; len < 31 && s[len]; len++)
            buf[1 + len] = (uint8_t)s[len];
    }
    buf[0] = (uint16_t)((TUSB_DESC_STRING << 8) | (2 * len + 2));
    return buf;
}
