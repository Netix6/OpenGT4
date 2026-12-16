/* See paddles_logic.h. */
#include "paddles_logic.h"

#include <stddef.h>

/* Values measured on the wheel (original firmware, ADC buffer read over SWD). */
#define TOP_RIGHT_REST    3390u /* PC0 */
#define BOTTOM_RIGHT_REST 3750u /* PC1 */
#define BOTTOM_RIGHT_FULL 1842u
#define BOTTOM_LEFT_REST  3770u /* PC2 */
#define BOTTOM_LEFT_FULL  1782u
#define TOP_LEFT_REST     3420u /* PC3 */

#define BUTTON_13 (1ul << 12)
#define BUTTON_14 (1ul << 13)

uint16_t paddle_average(const volatile uint16_t *buf, unsigned rounds, unsigned channels, unsigned channel)
{
    uint32_t sum = 0;
    for (unsigned r = 0; r < rounds; r++) {
        sum += buf[r * channels + channel];
    }
    return (uint16_t)((sum + rounds / 2u) / rounds);
}

/* Startup rest if plausible (capped a little above the measured value), else the measured value. */
static uint16_t pick_rest(uint16_t startup, uint16_t default_rest, uint16_t tolerance)
{
    if ((uint32_t)startup + tolerance < default_rest) {
        return default_rest;
    }
    uint32_t cap = (uint32_t)default_rest + PADDLE_REST_ABOVE;
    return (startup > cap) ? (uint16_t)cap : startup;
}

void paddle_axis_init(paddle_axis_t *p, uint16_t startup, uint16_t default_rest, uint16_t default_full)
{
    p->rest = pick_rest(startup, default_rest, PADDLE_REST_TOLERANCE);
    p->full = default_full;
    p->full_limit =
        (default_full > PADDLE_FULL_EXTENSION) ? (uint16_t)(default_full - PADDLE_FULL_EXTENSION) : 0u;
    p->dead_rest = PADDLE_DEADZONE;
    p->dead_full = PADDLE_DEADZONE;
    p->fixed = false;
    p->widen_candidate = 0;
    p->widen_count = 0;
}

/* Valid calibration: fixed values, same fault limit as automatic calibration. */
static void axis_init_cal(paddle_axis_t *p, const paddle_axis_cal_t *c)
{
    p->rest = c->rest;
    p->full = c->full;
    p->full_limit = (c->full > PADDLE_FULL_EXTENSION) ? (uint16_t)(c->full - PADDLE_FULL_EXTENSION) : 0u;
    p->dead_rest = c->dead_rest;
    p->dead_full = c->dead_full;
    p->fixed = true;
    p->widen_candidate = 0;
    p->widen_count = 0;
}

uint16_t paddle_axis_step(paddle_axis_t *p, uint16_t adc)
{
    /* Below the limit: fault (unplugged sensor, dead ADC). Axis at 0, range unchanged. */
    if (adc < p->full_limit) {
        p->widen_count = 0;
        return 0;
    }

    /* The range grows when the paddle stays past full for PADDLE_WIDEN_MS in a row: the new full is the
       highest value of that run, so a single spike does not count. */
    if (adc < p->full && !p->fixed) {
        if (p->widen_count == 0 || adc > p->widen_candidate) {
            p->widen_candidate = adc;
        }
        if (++p->widen_count >= PADDLE_WIDEN_MS) {
            p->full = p->widen_candidate;
            p->widen_count = 0;
        }
    } else {
        p->widen_count = 0;
    }

    /* Useful travel, deadzones removed. If it is empty (absurd rest), the axis stays 0. */
    int32_t hi = (int32_t)p->rest - (int32_t)p->dead_rest;
    int32_t lo = (int32_t)p->full + (int32_t)p->dead_full;
    if (hi <= lo || (int32_t)adc >= hi) {
        return 0;
    }
    if ((int32_t)adc <= lo) {
        return PADDLE_AXIS_MAX;
    }
    return (uint16_t)((uint32_t)(hi - (int32_t)adc) * PADDLE_AXIS_MAX / (uint32_t)(hi - lo));
}

void paddle_button_init(paddle_button_t *b, uint16_t startup, uint16_t default_rest)
{
    b->rest = pick_rest(startup, default_rest, PADDLE_BUTTON_TOLERANCE);
    b->press = (b->rest > PADDLE_PRESS_DROP) ? (uint16_t)(b->rest - PADDLE_PRESS_DROP) : 0u;
    b->pressed = false;
}

/* Thresholds as ADC values, see paddles_logic.h. */
bool paddle_button_step(paddle_button_t *b, uint16_t adc)
{
    int32_t press = (int32_t)b->press;
    int32_t release = press + ((int32_t)b->rest - press) / 3;
    int32_t level = (int32_t)adc;
    if (level < press - (int32_t)PADDLE_BUTTON_FAULT_BELOW) {
        b->pressed = false; /* fault: never a stuck button */
    } else if (!b->pressed && level < press) {
        b->pressed = true;
    } else if (b->pressed && level > release) {
        b->pressed = false;
    }
    return b->pressed;
}

void paddles_init(paddles_t *p)
{
    p->settle = 0;
    p->ready = false;
    p->manual = false;
    p->axis_z = 0;
    p->axis_rx = 0;
    p->buttons = 0;
}

void paddles_step(paddles_t *p, const uint16_t adc[PADDLE_COUNT])
{
    if (p->settle < PADDLES_SETTLE_MS) {
        p->settle++;
        return;
    }
    if (!p->ready) {
        paddle_axis_init(&p->axis_right, adc[PADDLE_BOTTOM_RIGHT], BOTTOM_RIGHT_REST, BOTTOM_RIGHT_FULL);
        paddle_axis_init(&p->axis_left, adc[PADDLE_BOTTOM_LEFT], BOTTOM_LEFT_REST, BOTTOM_LEFT_FULL);
        paddle_button_init(&p->top_right, adc[PADDLE_TOP_RIGHT], TOP_RIGHT_REST);
        paddle_button_init(&p->top_left, adc[PADDLE_TOP_LEFT], TOP_LEFT_REST);
        p->ready = true;
    }

    p->axis_z = paddle_axis_step(&p->axis_right, adc[PADDLE_BOTTOM_RIGHT]);
    p->axis_rx = paddle_axis_step(&p->axis_left, adc[PADDLE_BOTTOM_LEFT]);

    uint32_t buttons = 0;
    if (paddle_button_step(&p->top_right, adc[PADDLE_TOP_RIGHT])) {
        buttons |= BUTTON_13;
    }
    if (paddle_button_step(&p->top_left, adc[PADDLE_TOP_LEFT])) {
        buttons |= BUTTON_14;
    }
    p->buttons = buttons;
}

static bool axis_cal_valid(const paddle_axis_cal_t *a)
{
    if (a->rest > PADDLE_AXIS_MAX || a->full < PADDLE_CAL_MIN_FULL
        || (uint32_t)a->full + PADDLE_CAL_MIN_RANGE > a->rest) {
        return false;
    }
    if (a->dead_rest < PADDLE_CAL_MIN_DEAD_REST) {
        return false;
    }
    if (a->dead_rest > PADDLE_CAL_MAX_DEADZONE || a->dead_full > PADDLE_CAL_MAX_DEADZONE) {
        return false;
    }
    return (uint32_t)a->dead_rest + a->dead_full + PADDLE_CAL_MIN_USEFUL <= (uint32_t)(a->rest - a->full);
}

static bool button_cal_valid(const paddle_button_cal_t *b)
{
    if (b->rest > PADDLE_AXIS_MAX || b->press >= b->rest || b->press < PADDLE_CAL_MIN_PRESS) {
        return false;
    }
    uint32_t drop = (uint32_t)(b->rest - b->press);
    return drop >= PADDLE_CAL_MIN_DROP && drop <= PADDLE_CAL_MAX_DROP;
}

bool paddles_cal_valid(const paddles_cal_t *c)
{
    return axis_cal_valid(&c->axis_right) && axis_cal_valid(&c->axis_left) && button_cal_valid(&c->top_right)
           && button_cal_valid(&c->top_left);
}

bool paddles_apply_cal(paddles_t *p, const paddles_cal_t *c)
{
    if (c == NULL) {
        paddles_init(p);
        return true;
    }
    if (!paddles_cal_valid(c)) {
        return false;
    }
    axis_init_cal(&p->axis_right, &c->axis_right);
    axis_init_cal(&p->axis_left, &c->axis_left);
    p->top_right.rest = c->top_right.rest;
    p->top_right.press = c->top_right.press;
    p->top_right.pressed = false;
    p->top_left.rest = c->top_left.rest;
    p->top_left.press = c->top_left.press;
    p->top_left.pressed = false;
    p->manual = true;
    p->ready = true;
    p->axis_z = 0;
    p->axis_rx = 0;
    p->buttons = 0;
    return true;
}

static void axis_current(const paddle_axis_t *a, paddle_axis_cal_t *out)
{
    out->rest = a->rest;
    out->full = a->full;
    out->dead_rest = a->dead_rest;
    out->dead_full = a->dead_full;
}

void paddles_current_cal(const paddles_t *p, paddles_cal_t *out, bool *manual)
{
    *manual = p->manual;
    if (!p->ready) {
        paddle_axis_cal_t zero_axis = {0, 0, 0, 0};
        paddle_button_cal_t zero_button = {0, 0};
        out->axis_right = zero_axis;
        out->axis_left = zero_axis;
        out->top_right = zero_button;
        out->top_left = zero_button;
        return;
    }
    axis_current(&p->axis_right, &out->axis_right);
    axis_current(&p->axis_left, &out->axis_left);
    out->top_right.rest = p->top_right.rest;
    out->top_right.press = p->top_right.press;
    out->top_left.rest = p->top_left.rest;
    out->top_left.press = p->top_left.press;
}

void paddles_cal_to_words(const paddles_cal_t *c, uint16_t w[PADDLE_CAL_WORDS])
{
    const paddle_axis_cal_t *axes[2] = {&c->axis_right, &c->axis_left};
    for (unsigned i = 0; i < 2u; i++) {
        w[4u * i] = axes[i]->rest;
        w[4u * i + 1u] = axes[i]->full;
        w[4u * i + 2u] = axes[i]->dead_rest;
        w[4u * i + 3u] = axes[i]->dead_full;
    }
    w[8] = c->top_right.rest;
    w[9] = c->top_right.press;
    w[10] = c->top_left.rest;
    w[11] = c->top_left.press;
}

void paddles_cal_from_words(const uint16_t w[PADDLE_CAL_WORDS], paddles_cal_t *c)
{
    paddle_axis_cal_t *axes[2] = {&c->axis_right, &c->axis_left};
    for (unsigned i = 0; i < 2u; i++) {
        axes[i]->rest = w[4u * i];
        axes[i]->full = w[4u * i + 1u];
        axes[i]->dead_rest = w[4u * i + 2u];
        axes[i]->dead_full = w[4u * i + 3u];
    }
    c->top_right.rest = w[8];
    c->top_right.press = w[9];
    c->top_left.rest = w[10];
    c->top_left.press = w[11];
}
