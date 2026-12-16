#ifndef USB_HID_H
#define USB_HID_H

#include <stdbool.h>
#include <stdint.h>

#include "keys_logic.h"
#include "paddles_logic.h"

/* Resets the USB peripheral the Simagic bootloader left running and turns off the D+ pull-up, so the PC sees
   an unplug. Call right after bootloader_start_app. */
void usb_hid_disconnect(void);

/* Starts the USB peripheral and turns on the internal D+ pull-up (the PC then sees the wheel), at least
   USB_DISCONNECT_MS after usb_hid_disconnect, then enables the USB interrupt. Call once the USB clock is set
   (board_init_usb) and SysTick runs (inputs_start). */
void usb_hid_start(void);

/* True once the PC asked for the Simagic bootloader (feature report 80 0C 54) and the USB request completed.
   The main loop then calls bootloader_enter. */
bool usb_hid_boot_requested(void);

/* True once the PC configured the device (SET_CONFIGURATION): USB works. */
bool usb_hid_configured(void);

/* Plugin commands, from the main loop. usb_hid_cal_take: true and removes the command if there is one
   (CAL_CMD_* of settings_logic.h; for APPLY and SAVE, c is a valid calibration; arg is the argument, key the
   KEY key). usb_hid_cal_done: result (CAL_RESULT_*), whether a calibration is saved, whether the one in use
   is unsaved; the plugin reads them with the command number. usb_hid_set_saved: whether a calibration is
   saved, at startup. */
bool usb_hid_cal_take(uint8_t *cmd, paddles_cal_t *c, uint8_t *arg, uint16_t *key);
void usb_hid_cal_done(uint8_t result, bool saved, bool unsaved);
void usb_hid_set_saved(bool saved);

/* inputs_ms() of the plugin's last read of report 0x81 (every 50 ms while its tab is open). */
uint32_t usb_hid_cal_read_ms(void);

/* Stored colors flags CAL_FLAG_COLORS, CAL_FLAG_RECORDING and CAL_FLAG_REC_FAIL, read by the plugin. */
void usb_hid_set_colors_flags(uint8_t flags);

/* Mode 1 keys sent on the keyboard and read by the plugin: the ones in the settings page. */
void usb_hid_set_keys(const uint16_t keys[KEYS_COUNT]);

/* True if SimHub drives the LEDs (it sent a frame less than SIMHUB_TIMEOUT_MS ago). */
bool usb_hid_simhub_active(void);

#endif
