/* Pure paddle logic, no hardware access, tested on the PC. Hall sensors: the ADC
 * value (0-4095) drops as the paddle is pulled. */
#ifndef PADDLES_LOGIC_H
#define PADDLES_LOGIC_H

#include <stdbool.h>
#include <stdint.h>

#define PADDLE_AXIS_MAX 4095u

/* Rounded average of one channel over rounds ADC rounds. buf holds samples round by round (channel 0, 1, ...,
 * channels - 1, then channel 0 again). */
uint16_t paddle_average(const volatile uint16_t *buf, unsigned rounds, unsigned channels, unsigned channel);

/* Bottom paddles: axes, 0 at rest, PADDLE_AXIS_MAX fully pulled, linear in between, with a PADDLE_DEADZONE
 * deadzone (ADC points) at each end, as the original.
 * Rest: the startup value, capped at default_rest + PADDLE_REST_ABOVE (a rest estimated too high would leave
 * the axis pressed), unless it is below default_rest - PADDLE_REST_TOLERANCE (paddle pulled while plugging
 * in): then default_rest.
 * Full: default_full at first; the range grows when the paddle stays lower for PADDLE_WIDEN_MS in a row (a
 * single sample does not count), down to default_full - PADDLE_FULL_EXTENSION.
 * Fault: a value below that limit (unplugged sensor, dead ADC) gives 0, never a full axis. */
#define PADDLE_DEADZONE       100u
#define PADDLE_REST_TOLERANCE 300u
#define PADDLE_REST_ABOVE     50u
#define PADDLE_FULL_EXTENSION 500u
#define PADDLE_WIDEN_MS       10u

typedef struct {
    uint16_t rest;
    uint16_t full;
    uint16_t full_limit;
    uint16_t dead_rest; /* deadzones, ADC points (PADDLE_DEADZONE without saved calibration) */
    uint16_t dead_full;
    bool fixed;               /* calibration set by the plugin: the range no longer grows */
    uint16_t widen_candidate; /* highest value of the current run below full */
    uint8_t widen_count;      /* length of that run, in ms */
} paddle_axis_t;

void paddle_axis_init(paddle_axis_t *p, uint16_t startup, uint16_t default_rest, uint16_t default_full);
uint16_t paddle_axis_step(paddle_axis_t *p, uint16_t adc);

/* Top paddles: threshold buttons. Pressed when the value drops more than PADDLE_PRESS_DROP below rest,
 * released when it comes back within PADDLE_RELEASE_DROP of rest (hysteresis). Rest: as for the axes, with
 * PADDLE_BUTTON_TOLERANCE. The tolerance stays small: a click only drops 435 to 480 points and must still
 * pass PADDLE_PRESS_DROP below the chosen rest. Fault: a drop larger than PADDLE_BUTTON_FAULT_DROP (unplugged
 * sensor) reads as released. */
#define PADDLE_PRESS_DROP        300u
#define PADDLE_RELEASE_DROP      200u
#define PADDLE_BUTTON_TOLERANCE  100u
#define PADDLE_BUTTON_FAULT_DROP 1000u

/* Thresholds are stored as ADC values: pressed below press, released above press + (rest - press) / 3, fault
 * below press - PADDLE_BUTTON_FAULT_BELOW. Without calibration press = rest - PADDLE_PRESS_DROP, which gives
 * exactly the thresholds above. */
#define PADDLE_BUTTON_FAULT_BELOW (PADDLE_BUTTON_FAULT_DROP - PADDLE_PRESS_DROP)

typedef struct {
    uint16_t rest;
    uint16_t press;
    bool pressed;
} paddle_button_t;

void paddle_button_init(paddle_button_t *b, uint16_t startup, uint16_t default_rest);
bool paddle_button_step(paddle_button_t *b, uint16_t adc);

/* All four paddles, called every 1 ms with the four channel averages. The first PADDLES_SETTLE_MS calls let
 * the sensors settle (everything stays 0); rest is taken at the next call. */
#define PADDLES_SETTLE_MS 100u

enum { PADDLE_TOP_RIGHT, PADDLE_BOTTOM_RIGHT, PADDLE_BOTTOM_LEFT, PADDLE_TOP_LEFT, PADDLE_COUNT };

typedef struct {
    uint16_t settle;
    bool ready;
    bool manual;               /* calibration set by the plugin */
    paddle_axis_t axis_right;  /* bottom right: Z axis */
    paddle_axis_t axis_left;   /* bottom left: Rx axis */
    paddle_button_t top_right; /* top right: button 13 */
    paddle_button_t top_left;  /* top left: button 14 */
    uint16_t axis_z;
    uint16_t axis_rx;
    uint32_t buttons; /* report mask: bit 12 = button 13, bit 13 = button 14 */
} paddles_t;

void paddles_init(paddles_t *p);
/* adc[PADDLE_TOP_RIGHT..PADDLE_TOP_LEFT]: averages of PC0, PC1, PC2, PC3. */
void paddles_step(paddles_t *p, const uint16_t adc[PADDLE_COUNT]);

/* Calibration from the SimHub plugin: fixed ADC values, no rest taken at startup, no growing range. Deadzones
 * in ADC points. A calibration that could leave an axis pressed or a button stuck is refused
 * (paddles_cal_valid). */
#define PADDLE_CAL_MIN_RANGE    300u  /* axis: rest - full, at least */
#define PADDLE_CAL_MIN_USEFUL   100u  /* axis: travel left once the deadzones are removed */
#define PADDLE_CAL_MAX_DEADZONE 1000u /* axis: deadzone at one end, at most */
#define PADDLE_CAL_MIN_DEAD_REST                                                                             \
    50u /* axis: rest deadzone, at least (the calibrated rest is an average: without it, every other sample  \
          would move the axis off 0) */
#define PADDLE_CAL_MIN_FULL                                                                                  \
    (PADDLE_FULL_EXTENSION + 100u) /* axis: full at least here, so a sensor reading 0 stays a fault          \
                                      (axis at 0) */
#define PADDLE_CAL_MIN_DROP 100u   /* button: rest - threshold, at least (room for hysteresis) */
#define PADDLE_CAL_MAX_DROP                                                                                  \
    600u /* button: rest - threshold, at most: the click (about 2 x that drop) must stay above the fault     \
            level, threshold - 700 */
#define PADDLE_CAL_MIN_PRESS                                                                                 \
    (PADDLE_BUTTON_FAULT_BELOW + 100u) /* button: threshold at least here, so a sensor reading 0 stays a     \
                                          fault (released) */
#define PADDLE_CAL_WORDS 12u           /* 16-bit values in a calibration (USB, flash) */

typedef struct {
    uint16_t rest;
    uint16_t full;
    uint16_t dead_rest;
    uint16_t dead_full;
} paddle_axis_cal_t;

typedef struct {
    uint16_t rest;
    uint16_t press;
} paddle_button_cal_t;

typedef struct {
    paddle_axis_cal_t axis_right;  /* bottom right: Z axis */
    paddle_axis_cal_t axis_left;   /* bottom left: Rx axis */
    paddle_button_cal_t top_right; /* top right: button 13 */
    paddle_button_cal_t top_left;  /* top left: button 14 */
} paddles_cal_t;

bool paddles_cal_valid(const paddles_cal_t *c);

/* Applies a valid calibration (axes and buttons restart released) or, with NULL, goes back to automatic
 * calibration (rest taken again PADDLES_SETTLE_MS later). An invalid calibration is ignored (false). */
bool paddles_apply_cal(paddles_t *p, const paddles_cal_t *c);

/* Calibration in use (automatic or set); manual tells which. All 0 before rest is taken. */
void paddles_current_cal(const paddles_t *p, paddles_cal_t *out, bool *manual);

/* Order of the 12 values (USB and flash): bottom right (rest, full, rest deadzone, full deadzone), bottom
 * left (same), top right (rest, threshold), top left (rest, threshold). */
void paddles_cal_to_words(const paddles_cal_t *c, uint16_t w[PADDLE_CAL_WORDS]);
void paddles_cal_from_words(const uint16_t w[PADDLE_CAL_WORDS], paddles_cal_t *c);

#endif
