/* Button reading on the wheel: pins, 74HC165 shift registers, 10 kHz SysTick. */
#ifndef INPUTS_HW_H
#define INPUTS_HW_H

#include <stdbool.h>
#include <stdint.h>

/* Sets up the button and rear switch pins and starts sampling. Needs the core at 144 MHz.
 * bite: saved bite point (clutch_logic.h). */
void inputs_start(uint8_t bite);

/* Latest button mask (bit n = USB button n + 1), top paddles included, updated every 1 ms. */
uint32_t inputs_buttons(void);

/* Milliseconds since inputs_start (wraps every 49 days). Safe to read from a higher priority interrupt
 * (single 32-bit read). */
uint32_t inputs_ms(void);

/* Read by the USB interrupt (clutch_logic.h): dual clutch Y axis (0-4095), bite point in %, rear switch
 * position (switch_pos_t), bite point setting active, setting started by the plugin. */
uint16_t inputs_axis_y(void);
uint8_t inputs_bite(void);
uint8_t inputs_switch(void);
bool inputs_setting(void);
bool inputs_plugin_setting(void);

/* From the main loop: start or stop the plugin's setting; bite point sent by the plugin (taken at the next
 * scan if a setting is active); bite point to save (true once per setting that ended with a changed value).
 */
void inputs_set_plugin_setting(bool on);
void inputs_request_bite(uint8_t bite);
bool inputs_take_bite_save(uint8_t *bite);

#endif
