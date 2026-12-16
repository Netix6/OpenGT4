#include "usb_desc.h"

#include "bootloader_logic.h"
#include "keys_logic.h"
#include "leds_logic.h"
#include "settings_logic.h"
#include "simhub_logic.h"

#define LO(x) ((uint8_t)((x) & 0xFFu))
#define HI(x) ((uint8_t)(((x) >> 8) & 0xFFu))

/* Descriptor tables are aligned by hand: clang-format leaves them alone. */
/* clang-format off */
const uint8_t usb_report_desc[] = {
    0x05, 0x01,       /* Usage Page (Generic Desktop) */
    0x09, 0x04,       /* Usage (Joystick) */
    0xA1, 0x01,       /* Collection (Application) */
    0x85, HID_REPORT_ID, /* Report ID (1) */
    0x09, 0x30,       /*   Usage (X) */
    0x09, 0x31,       /*   Usage (Y) */
    0x09, 0x32,       /*   Usage (Z) */
    0x09, 0x33,       /*   Usage (Rx) */
    0x15, 0x00,       /*   Logical Minimum (0) */
    0x26, 0xFF, 0x0F, /*   Logical Maximum (4095) */
    0x75, 0x10,       /*   Report Size (16) */
    0x95, 0x04,       /*   Report Count (4) */
    0x81, 0x02,       /*   Input (Data, Var, Abs) */
    0x05, 0x09,       /*   Usage Page (Button) */
    0x19, 0x01,       /*   Usage Minimum (1) */
    0x29, 0x40,       /*   Usage Maximum (64) */
    0x15, 0x00,       /*   Logical Minimum (0) */
    0x25, 0x01,       /*   Logical Maximum (1) */
    0x75, 0x01,       /*   Report Size (1) */
    0x95, 0x40,       /*   Report Count (64) */
    0x81, 0x02,       /*   Input (Data, Var, Abs) */

    /* One collection for the whole wheel, so Windows and SimHub see a single device. The reports below use a
       vendor usage page: neither axes nor buttons, so games ignore them. */
    0x06, 0x00, 0xFF, /*   Usage Page (Vendor 0xFF00) */
    /* LEDs driven by SimHub (standard HID protocol, device set to 0x01/0x04 in simhub/device.json). */
    0x85, SIMHUB_REPORT_ID, /* Report ID (0x68) */
    0x09, 0x02,       /*   Usage (0x02) */
    0x15, 0x00,       /*   Logical Minimum (0) */
    0x26, 0xFF, 0x00, /*   Logical Maximum (255) */
    0x75, 0x08,       /*   Report Size (8) */
    0x95, SIMHUB_REPORT_SIZE - 1u, /* Report Count (63): 64 bytes with the ID */
    0x91, 0x02,       /*   Output (Data, Var, Abs) */

    /* Switch to the Simagic bootloader: feature report 0x80, 11 bytes with the ID, as the original firmware.
       Same Logical Minimum/Maximum and Report Size as above. */
    0x85, BOOTLOADER_REPORT_ID, /* Report ID (0x80) */
    0x09, 0x03,       /*   Usage (0x03) */
    0x95, BOOTLOADER_REPORT_SIZE - 1u, /* Report Count (10): 11 bytes with the ID */
    0xB1, 0x02,       /*   Feature (Data, Var, Abs) */

    /* Plugin state and commands: feature report 0x81, 40 bytes with the ID, read (GET_REPORT) and written
       (SET_REPORT). Format: settings_logic.h. */
    0x85, CAL_REPORT_ID, /* Report ID (0x81) */
    0x09, 0x04,       /*   Usage (0x04) */
    0x95, CAL_REPORT_SIZE - 1u, /* Report Count (39): 40 bytes with the ID */
    0xB1, 0x02,       /*   Feature (Data, Var, Abs) */

    /* Mode 1 keys, read by the plugin: feature reports 0x82 and 0x83, 33 bytes with the ID. Format:
       settings_logic.h. */
    0x85, KEYS_REPORT_ID_LOW, /* Report ID (0x82) */
    0x09, 0x05,       /*   Usage (0x05) */
    0x95, KEYS_REPORT_SIZE - 1u, /* Report Count (32): 33 bytes with the ID */
    0xB1, 0x02,       /*   Feature (Data, Var, Abs) */
    0x85, KEYS_REPORT_ID_HIGH, /* Report ID (0x83) */
    0x09, 0x06,       /*   Usage (0x06) */
    0xB1, 0x02,       /*   Feature (Data, Var, Abs) */

    /* Button LED colors and pressed buttons, read by the plugin: feature report 0x84, 29 bytes with the ID
       (leds_logic.h). */
    0x85, LEDS_REPORT_ID, /* Report ID (0x84) */
    0x09, 0x07,       /*   Usage (0x07) */
    0x95, LEDS_REPORT_SIZE - 1u, /* Report Count (28): 29 bytes with the ID */
    0xB1, 0x02,       /*   Feature (Data, Var, Abs) */
    0xC0,             /* End Collection */

    /* Mode 1 keyboard (keys_logic.h): a separate collection that Windows hands to its keyboard driver; games
       and SimHub still see one joystick. Report 2: modifiers, one zero byte, 6 keys. */
    0x05, 0x01,       /* Usage Page (Generic Desktop) */
    0x09, 0x06,       /* Usage (Keyboard) */
    0xA1, 0x01,       /* Collection (Application) */
    0x85, KB_REPORT_ID, /* Report ID (2) */
    0x05, 0x07,       /*   Usage Page (Keyboard) */
    0x19, 0xE0,       /*   Usage Minimum (Left Control) */
    0x29, 0xE7,       /*   Usage Maximum (Right GUI) */
    0x15, 0x00,       /*   Logical Minimum (0) */
    0x25, 0x01,       /*   Logical Maximum (1) */
    0x75, 0x01,       /*   Report Size (1) */
    0x95, 0x08,       /*   Report Count (8) */
    0x81, 0x02,       /*   Input (Data, Var, Abs) */
    0x75, 0x08,       /*   Report Size (8) */
    0x95, 0x01,       /*   Report Count (1) */
    0x81, 0x01,       /*   Input (Const) */
    0x95, KB_KEYS,    /*   Report Count (6) */
    0x26, KEYS_USAGE_MAX, 0x00, /* Logical Maximum (164) */
    0x19, 0x00,       /*   Usage Minimum (0) */
    0x29, KEYS_USAGE_MAX, /* Usage Maximum (164) */
    0x81, 0x00,       /*   Input (Data, Array, Abs) */
    0xC0,             /* End Collection */
};
_Static_assert(sizeof(usb_report_desc) == REPORT_DESC_SIZE, "report descriptor size");
_Static_assert(BOOTLOADER_REPORT_SIZE <= EP0_MAX_PACKET, "the bootloader report fits in one packet");
_Static_assert(BOOTLOADER_REPORT_ID != HID_REPORT_ID && BOOTLOADER_REPORT_ID != SIMHUB_REPORT_ID, "three IDs");
_Static_assert(CAL_REPORT_ID != HID_REPORT_ID && CAL_REPORT_ID != SIMHUB_REPORT_ID && CAL_REPORT_ID != BOOTLOADER_REPORT_ID,
               "four IDs");
_Static_assert(CAL_REPORT_SIZE <= EP0_MAX_PACKET, "the calibration report fits in one packet");
_Static_assert(KEYS_REPORT_SIZE <= CAL_REPORT_SIZE, "the calibration report stays the largest feature report");
_Static_assert(LEDS_REPORT_SIZE <= CAL_REPORT_SIZE, "the calibration report stays the largest feature report");
_Static_assert(KB_REPORT_SIZE <= EP1_MAX_PACKET, "the keyboard report fits in one packet");
_Static_assert(KB_REPORT_SIZE == 3u + KB_KEYS, "keyboard report size");
_Static_assert(SIMHUB_REPORT_SIZE <= EP2_MAX_PACKET, "an LED packet fits in one USB packet");
_Static_assert(SIMHUB_REPORT_ID != HID_REPORT_ID, "two reports, two IDs");

const uint8_t usb_device_desc[DEVICE_DESC_SIZE] = {
    DEVICE_DESC_SIZE, /* bLength */
    0x01,             /* bDescriptorType : DEVICE */
    0x00, 0x02,       /* bcdUSB 2.00 */
    0x00,             /* bDeviceClass: set by the interface */
    0x00,             /* bDeviceSubClass */
    0x00,             /* bDeviceProtocol */
    EP0_MAX_PACKET,   /* bMaxPacketSize0 */
    LO(USB_VID), HI(USB_VID),
    LO(USB_PID), HI(USB_PID),
    0x00, 0x01,       /* bcdDevice 1.00 */
    1,                /* iManufacturer */
    2,                /* iProduct */
    0,                /* iSerialNumber: none */
    1,                /* bNumConfigurations */
};

const uint8_t usb_config_desc[CONFIG_DESC_SIZE] = {
    /* Configuration */
    9, 0x02, LO(CONFIG_DESC_SIZE), HI(CONFIG_DESC_SIZE),
    1,    /* bNumInterfaces */
    1,    /* bConfigurationValue */
    0,    /* iConfiguration */
    0x80, /* bmAttributes: bus powered */
    50,   /* bMaxPower: 100 mA (2 mA units) */

    /* Interface 0 : HID */
    9, 0x04,
    0,    /* bInterfaceNumber */
    0,    /* bAlternateSetting */
    2,    /* bNumEndpoints */
    0x03, /* bInterfaceClass: HID */
    0x00, /* bInterfaceSubClass: no boot */
    0x00, /* bInterfaceProtocol */
    0,    /* iInterface */

    /* HID (position HID_DESC_OFFSET) */
    HID_DESC_SIZE, 0x21,
    0x11, 0x01, /* bcdHID 1.11 */
    0x00,       /* bCountryCode */
    1,          /* bNumDescriptors */
    0x22,       /* bDescriptorType: report */
    LO(REPORT_DESC_SIZE), HI(REPORT_DESC_SIZE),

    /* Endpoint 1 IN, interrupt, polled every 1 ms */
    7, 0x05,
    0x81,       /* bEndpointAddress: EP1 IN */
    0x03,       /* bmAttributes: interrupt */
    LO(EP1_MAX_PACKET), HI(EP1_MAX_PACKET),
    1,          /* bInterval: 1 ms = 1000 Hz */

    /* Endpoint 2 OUT, interrupt: SimHub LED packets */
    7, 0x05,
    0x02,       /* bEndpointAddress: EP2 OUT */
    0x03,       /* bmAttributes: interrupt */
    LO(EP2_MAX_PACKET), HI(EP2_MAX_PACKET),
    1,          /* bInterval: 1 ms */
};
_Static_assert(9 + 9 + HID_DESC_SIZE + 7 + 7 == CONFIG_DESC_SIZE, "configuration descriptor size");
_Static_assert(HID_DESC_OFFSET == 9 + 9, "HID descriptor offset");
_Static_assert(HID_REPORT_SIZE <= EP1_MAX_PACKET, "the report fits in one packet");
_Static_assert(HID_REPORT_SIZE == 1 + 4 * 2 + 64 / 8, "report size");

static const uint8_t string_lang[] = {4, 0x03, 0x09, 0x04}; /* English (United States) */

static const uint8_t string_manufacturer[] = {
    2 + 2 * 7, 0x03,
    'O', 0, 'p', 0, 'e', 0, 'n', 0, 'G', 0, 'T', 0, '4', 0,
};

/* Wheel name in Windows and games; the SimHub plugin looks for it too (simhub/plugin/Gt4Updater.cs). */
static const uint8_t string_product[] = {
    2 + 2 * 7, 0x03,
    'O', 0, 'p', 0, 'e', 0, 'n', 0, 'G', 0, 'T', 0, '4', 0,
};

/* clang-format on */

const uint8_t *const usb_string_desc[USB_STRING_COUNT] = {
    string_lang,
    string_manufacturer,
    string_product,
};

const uint16_t usb_string_desc_size[USB_STRING_COUNT] = {
    sizeof(string_lang),
    sizeof(string_manufacturer),
    sizeof(string_product),
};
_Static_assert(sizeof(string_manufacturer) == 2 + 2 * 7, "manufacturer string");
_Static_assert(sizeof(string_product) == 2 + 2 * 7, "product string");
