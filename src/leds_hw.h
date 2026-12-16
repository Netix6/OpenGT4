/* Button LEDs: IS31FL3236A over software I2C on PC4/PC5/PC6. */
#ifndef LEDS_HW_H
#define LEDS_HW_H

#include <stdint.h>

#include "leds_logic.h"

/* Wanted color of each LED (0-255, capped at LED_PWM_MAX when sent). Filled by the USB interrupt with SimHub
 * frames (usb_hid.c), or reset to the wheel's own colors when SimHub lets go. */
extern volatile uint8_t g_led_rgb[LED_COUNT][3];

/* Sets up PC4-PC6, wakes the chip and configures it. Call after inputs_start (delays read the SysTick
 * counter) and before usb_hid_start (the startup table is written here). If the chip does not answer, the
 * LEDs stay off. */
void leds_start(void);

/* Call forever from the main loop: sends the PWM when the table changes, and about every second. Interrupts
 * (USB, buttons) always come first. */
void leds_poll(void);

/* From the main loop: show the bite point (0-100 %) as a gauge instead of the table (leds_gauge), or -1 to
 * show the table again. */
void leds_show_gauge(int16_t percent);

/* Colors the LEDs show right now (the gauge during a setting, else the table), for the plugin's report. Safe
 * to call from the USB interrupt. */
void leds_shown(volatile uint8_t rgb[LED_COUNT][3]);

#endif
