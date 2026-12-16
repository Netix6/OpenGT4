#ifndef USB_DESC_H
#define USB_DESC_H

#include <stdint.h>

#define USB_VID 0x1209u /* pid.codes */
#define USB_PID 0x0001u /* pid.codes test PID: private use only */

#define EP0_MAX_PACKET 64u
#define EP1_MAX_PACKET 32u
#define EP2_MAX_PACKET 64u /* SimHub LED packets (simhub_logic.h) */

/* Input report, same layout as the original firmware: byte 0 = ID 1, bytes 1-8 = 4 16-bit axes (X, Y, Z, Rx),
   bytes 9-16 = 64 buttons (33-64: the Mode 2 layer, clutch_logic.h).
   The Joystick collection also carries: the LED output report SIMHUB_REPORT_ID on endpoint 2 (OUT); feature
   reports on endpoint 0 for the bootloader (BOOTLOADER_REPORT_ID, bootloader_logic.h), paddle calibration
   and commands (CAL_REPORT_ID, settings_logic.h), Mode 1 keys (KEYS_REPORT_ID_LOW/HIGH) and LED colors
   (LEDS_REPORT_ID, leds_logic.h).
   A second collection (Keyboard) carries the Mode 1 keyboard report (KB_REPORT_ID, keys_logic.h), sent on
   endpoint 1 like the joystick report. */
#define HID_REPORT_ID   1u
#define HID_REPORT_SIZE 17u

#define DEVICE_DESC_SIZE 18u
#define CONFIG_DESC_SIZE 41u
#define HID_DESC_OFFSET  18u /* offset of the HID descriptor in the configuration descriptor */
#define HID_DESC_SIZE    9u
#define REPORT_DESC_SIZE 142u

extern const uint8_t usb_device_desc[DEVICE_DESC_SIZE];
extern const uint8_t usb_config_desc[CONFIG_DESC_SIZE];
extern const uint8_t usb_report_desc[REPORT_DESC_SIZE];

#define USB_STRING_COUNT 3u
extern const uint8_t *const usb_string_desc[USB_STRING_COUNT];
extern const uint16_t usb_string_desc_size[USB_STRING_COUNT];

#endif
