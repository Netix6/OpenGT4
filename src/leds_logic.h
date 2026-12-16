/* Pure LED logic: content of the frames sent to the IS31FL3236A, no hardware access. Tested on the PC;
 * the software I2C is in leds_hw.c. Based on the original firmware and the IS31FL3236A
 * datasheet (rev. I). */
#ifndef LEDS_LOGIC_H
#define LEDS_LOGIC_H

#include <stdint.h>

/* 12 RGB LEDs: LED n (1-12) = chip channels 3n-2, 3n-1, 3n (36 channels). */
#define LED_COUNT    12u
#define LED_CHANNELS (3u * LED_COUNT)

/* Colors in the rgb[LED][3] table. */
#define LED_R 0u
#define LED_G 1u
#define LED_B 2u

/* Channel order within a LED: R, B, G. LED under each button: 1 = left bottom, 2 = left 3rd, 3 = left top,
 * 4 = left 2nd, 5 = right top, 6 = right 2nd, 7 = right 3rd, 8 = right bottom. LEDs 9-12 are unused: only 8
 * buttons have a LED. */
#define LED_OFFSET_R 0u
#define LED_OFFSET_B 1u
#define LED_OFFSET_G 2u

/* Never brighter than the original: PWM 100/255 at most, current IMAX/2. */
#define LED_PWM_MAX 100u

/* At startup: LEDs 1-8 white at LED_PWM_MAX (soft white). */
#define LED_DEFAULT_COUNT 8u

/* Chip address: 7 bits 01111 + AD grounded (00), write bit 0. */
#define IS31_ADDR_WRITE   0x78u
#define IS31_REG_SHUTDOWN 0x00u /* bit 0: 1 = on */
#define IS31_REG_PWM      0x01u /* 0x01-0x24: PWM of channels 1-36 */
#define IS31_REG_UPDATE   0x25u /* writing 0 applies PWM and control */
#define IS31_REG_CONTROL  0x26u /* 0x26-0x49: bit 0 = on, bits 2:1 = current */
#define IS31_REG_GLOBAL   0x4Au /* bit 0: 1 = all off */
#define IS31_REG_FREQ     0x4Bu /* bit 0: 0 = 3 kHz PWM, 1 = 22 kHz */
#define IS31_REG_RESET    0x4Fu /* writing 0 resets every register */

/* Channel control: on, current IMAX/2 (bits 2:1 = 01), as the original. */
#define IS31_CONTROL_ON_HALF 0x03u

/* A frame: address, reg, then len bytes written from reg on (the chip auto-increments). */
typedef struct {
    uint8_t reg;
    uint8_t len;
    uint8_t data[LED_CHANNELS];
} led_frame_t;

/* Startup table: LEDs 1 to LED_DEFAULT_COUNT white at LED_PWM_MAX, the rest off. */
void leds_default(volatile uint8_t rgb[LED_COUNT][3]);

/* Bite point gauge: percent 0-100 lights 0 to LED_DEFAULT_COUNT LEDs green (rounded), bottom to top, left
 * column then right column. The rest are off. */
void leds_gauge(uint8_t percent, volatile uint8_t rgb[LED_COUNT][3]);

/* Chip startup: LED_INIT_FRAMES frames to send in order. Reset, PWM 0, 36 channels on at IMAX/2, output
 * enabled, 3 kHz PWM, apply, on. */
#define LED_INIT_FRAMES 7u
void leds_init_frame(unsigned i, led_frame_t *f);

/* PWM of the 36 channels from the table (each capped at LED_PWM_MAX), to send then apply with
 * leds_update_frame. */
void leds_pwm_frame(const volatile uint8_t rgb[LED_COUNT][3], led_frame_t *f);
void leds_update_frame(led_frame_t *f);

/* Periodic resend of the setup without reset or PWM 0, so no flicker: the control, global, frequency and on
 * startup frames. PWM and apply follow. */
#define LED_KEEPALIVE_FRAMES 4u
void leds_keepalive_frame(unsigned i, led_frame_t *f);

/* Feature report read by the plugin for its wheel drawing: byte 0 = ID, then R, G, B of LEDs 1 to
 * LED_DEFAULT_COUNT as they are shown (leds_shown), then 4 bytes, low first: buttons 1-32 pressed since the
 * previous read, in every switch position (in Mode 1, buttons with a key are missing from the joystick). */
#define LEDS_REPORT_ID   0x84u
#define LEDS_REPORT_SIZE (1u + 3u * LED_DEFAULT_COUNT + 4u)
void leds_report_build(uint8_t report[LEDS_REPORT_SIZE], const volatile uint8_t rgb[LED_COUNT][3],
                       uint32_t pressed);

/* Cycles between two reads of a counter going from load - 1 down to 0, then back to load - 1 (SysTick:
 * load = LOAD + 1). Exact below one period; otherwise smaller than the truth, so a delay using it only grows.
 */
uint32_t leds_elapsed(uint32_t start, uint32_t now, uint32_t load);

#endif
