/* Pure button logic, no hardware access, tested on the PC.
 * Button numbers: mask bit n = USB button n + 1, as in the original report. */
#ifndef INPUTS_LOGIC_H
#define INPUTS_LOGIC_H

#include <stdbool.h>
#include <stdint.h>

/* 7-way switches, read through the 74HC165s as in the original firmware. Active high after inversion.
 * Left switch: its byte as is (bit n = button 17 + n). Bits 2, 4 and 7 are not directions and are kept as
 * the original does: 19 and 21 are the encoder presses, 24 is not wired. */
#define SW7_LEFT   (1u << 0)
#define SW7_CENTER (1u << 1)
#define SW7_DOWN   (1u << 3)
#define SW7_UP     (1u << 5)
#define SW7_RIGHT  (1u << 6)
#define SW7_RULE   (SW7_LEFT | SW7_CENTER | SW7_DOWN | SW7_UP | SW7_RIGHT) /* the switch itself */

/* Right funky as returned by hc165_split, reshaped like the original: bits 0-3 as is, bit 4 dropped, bits 5-7
 * moved down to 4-6. Bit n = button 25 + n. The center stays on bit 1, as on the left switch. */
#define JOY_LEFT   (1u << 0)
#define JOY_CENTER (1u << 1)
#define JOY_DOWN   (1u << 3)
#define JOY_UP     (1u << 4)
#define JOY_RIGHT  (1u << 5)
#define JOY_RULE   (JOY_LEFT | JOY_CENTER | JOY_DOWN | JOY_UP | JOY_RIGHT)
#define JOY_BITS   0x7Fu /* bit 7 is always 0 after reshaping */

/* raw: the 16 bits read on PB5, first one in bit 15, active low.
 * Low byte = left switch, high byte = right funky. */
void hc165_split(uint16_t raw, uint8_t *sw_left, uint8_t *sw_joy);

/* Center rule (bit 1, both switches), so a direction never reports a ghost center press: whichever comes
 * first wins. A direction first hides the center; the center alone first hides the directions; all released
 * resets. rule: the switch's own bits (SW7_RULE or JOY_RULE); the other bits of the byte (encoder presses 19
 * and 21, button 31) pass through untouched. */
typedef struct {
    uint8_t lock;
    uint8_t rule;
} sw7_filter_t;

void sw7_filter_init(sw7_filter_t *f, uint8_t rule);
uint8_t sw7_filter_step(sw7_filter_t *f, uint8_t pressed);

/* Button debounce, called every 1 ms. A change is taken at once, then that button ignores changes for
 * DEBOUNCE_LOCK_MS. */
#define DEBOUNCE_LOCK_MS 5u

typedef struct {
    uint32_t state;
    uint8_t lock[32];
} debounce_t;

void debounce_init(debounce_t *d);
uint32_t debounce_step(debounce_t *d, uint32_t raw);

/* Encoders, sampled every ENC_TICK_US. first / second: the two pins (pull-up); "first" is the pin the
 * original read as bit 0. Each detent gives one pulse: result bit 0 (lower button) if "first" changes first
 * from 1-1, bit 1 otherwise. Two kinds:
 *  - one full cycle per detent, resting at 1-1 only (rotary encoders, buttons 9-12);
 *  - half a cycle per detent (half_detent), resting at 1-1 or 0-0 (funky wheels, 15/16 and 31/32). */
#define ENC_TICK_US          100u
#define ENC_DEBOUNCE_SAMPLES 3u   /* a pin is accepted after 3 equal samples */
#define ENC_PULSE_ON_TICKS   300u /* 30 ms pressed: games miss shorter presses */
#define ENC_PULSE_OFF_TICKS  200u /* then at least 20 ms released: 20 detents/s max */
#define ENC_QUEUE_MAX        4u   /* detents waiting, besides the current pulse */
/* 20 ms presses were missed by joy.cpl and a gamepad tester. The short queue bounds the lag when the knob
 * turns faster than 20 detents/s: extra detents are dropped instead of piling up. */

typedef struct {
    uint8_t pin_state;     /* accepted levels: bit 0 = first, bit 1 = second */
    uint8_t pin_candidate; /* last level seen on each pin */
    uint8_t pin_count[2];  /* per pin: samples equal to pin_candidate */
    int8_t steps;          /* quarter steps since the last rest position */
    uint8_t queue[ENC_QUEUE_MAX];
    uint8_t queue_head;
    uint8_t queue_len;
    uint8_t output;   /* 0, 1 or 2: button pressed right now */
    uint16_t timer;   /* ticks left in the current phase */
    bool in_pulse;    /* true: pressed phase, false: released (or idle) */
    bool half_detent; /* true: 0-0 is a rest position too */
} encoder_t;

void encoder_init(encoder_t *e, bool half_detent);
/* Starts from the real pin levels read at startup instead of 1-1, so a wheel resting on 0-0 gives no false
 * detent at power-up. */
void encoder_preset(encoder_t *e, bool first, bool second);
/* Returns the encoder's two buttons after this sample. */
uint8_t encoder_step(encoder_t *e, bool first, bool second);

/* Builds the button mask. direct: PA0-PA7, already active high (buttons 1-8). enc[0..3]: encoders PC10/PC9
 * (9/10), PC12/PC13 (11/12), PC7/PB6 (15/16), PC8/PC11 (31/32). sw_left / sw_joy: sw7_filter_step output.
 * Buttons 13 and 14 (top paddles) stay 0 here: they come from paddles_logic.c. */
uint32_t buttons_report(uint8_t direct, const uint8_t enc[4], uint8_t sw_left, uint8_t sw_joy);

#endif
