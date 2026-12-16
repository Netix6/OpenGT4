/* Pure logic for rear switch Mode 1: keyboard keys picked in the plugin's GT4 tab. No hardware access, tested
 * on the PC.
 * - One key per report button (KEYS_COUNT), stored in the settings page (settings_logic.h).
 * - In Mode 1 a button with a key sends it in the keyboard report, held as long as the button, instead of its
 *   joystick button. A button without a key stays the SET joystick button.
 * - The top paddles (13 and 14, gear shifts) never get a key. */
#ifndef KEYS_LOGIC_H
#define KEYS_LOGIC_H

#include <stdbool.h>
#include <stdint.h>

#define KEYS_COUNT 32u

/* Key: HID usage from the keyboard page (0x07) in the low byte, modifiers in the high byte (bit 0 = left Ctrl
 * ... bit 7 = right GUI, as report byte 1). 0: no key. Usage 0 with modifiers: modifiers alone. */
#define KEYS_NONE      0u
#define KEYS_USAGE_MIN 0x04u /* A */
#define KEYS_USAGE_MAX 0xA4u /* last regular key of the keyboard page (ExSel) */

/* Keyboard report (second collection of the descriptor, usb_desc.c): byte 0 = ID, byte 1 = modifiers,
 * byte 2 = 0, bytes 3-8 = up to 6 keys down (more are ignored). */
#define KB_REPORT_ID   2u
#define KB_REPORT_SIZE 9u
#define KB_KEYS        6u

/* True if the key may be given to button index (0 = button 1). */
bool keys_valid(uint8_t index, uint16_t key);

/* Keyboard report for rear switch position pos (switch_pos_t), from buttons 1-32. Returns the buttons left
 * for the joystick (unchanged outside Mode 1). */
uint32_t keys_report(uint32_t buttons, uint8_t pos, const uint16_t keys[KEYS_COUNT],
                     uint8_t kb[KB_REPORT_SIZE]);

#endif
