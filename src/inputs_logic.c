/* See inputs_logic.h. */
#include "inputs_logic.h"

#include <string.h>

void hc165_split(uint16_t raw, uint8_t *sw_left, uint8_t *sw_joy)
{
    uint16_t pressed = (uint16_t)~raw;
    uint8_t joy = (uint8_t)(pressed >> 8);
    *sw_left = (uint8_t)pressed;
    /* As the original: bit 4 dropped, bits 5-7 moved to 4-6. */
    *sw_joy = (uint8_t)((joy & 0x0Fu) | ((joy >> 5) << 4));
}

_Static_assert(JOY_CENTER == SW7_CENTER, "the center rule serves both switches");

enum { SW7_LOCK_NONE, SW7_LOCK_CENTER, SW7_LOCK_DIRECTIONS };

void sw7_filter_init(sw7_filter_t *f, uint8_t rule)
{
    f->lock = SW7_LOCK_NONE;
    f->rule = rule;
}

uint8_t sw7_filter_step(sw7_filter_t *f, uint8_t pressed)
{
    uint8_t other = pressed & (uint8_t)~f->rule;
    uint8_t sw = pressed & f->rule;
    if (sw == 0) {
        f->lock = SW7_LOCK_NONE;
        return other;
    }
    if (f->lock == SW7_LOCK_NONE) {
        f->lock = (sw == SW7_CENTER) ? SW7_LOCK_CENTER : SW7_LOCK_DIRECTIONS;
    }
    if (f->lock == SW7_LOCK_CENTER) {
        return other | (sw & SW7_CENTER);
    }
    return other | (sw & (uint8_t)~SW7_CENTER);
}

void debounce_init(debounce_t *d)
{
    memset(d, 0, sizeof *d);
}

uint32_t debounce_step(debounce_t *d, uint32_t raw)
{
    for (unsigned i = 0; i < 32; i++) {
        uint32_t bit = 1ul << i;
        if (d->lock[i] > 0) {
            d->lock[i]--;
        }
        if (d->lock[i] == 0 && ((d->state ^ raw) & bit)) {
            d->state ^= bit;
            d->lock[i] = DEBOUNCE_LOCK_MS;
        }
    }
    return d->state;
}

#define ENC_REST      3u /* both pins high */
#define ENC_REST_HALF 0u /* both pins low: every other rest position (half_detent) */

/* Quarter step between two positions (bit 0 = first, bit 1 = second): +1 when "first" falls first
 * (3, 2, 0, 1, 3), -1 the other way, 0 when nothing changes or both pins change together. */
static const int8_t quarter_step[16] = {
    /* from 0: */ 0,  +1, -1, 0,
    /* from 1: */ -1, 0,  0,  +1,
    /* from 2: */ +1, 0,  0,  -1,
    /* from 3: */ 0,  -1, +1, 0,
};

void encoder_init(encoder_t *e, bool half_detent)
{
    memset(e, 0, sizeof *e);
    e->half_detent = half_detent;
    e->pin_state = ENC_REST;
    e->pin_candidate = ENC_REST;
    e->pin_count[0] = ENC_DEBOUNCE_SAMPLES;
    e->pin_count[1] = ENC_DEBOUNCE_SAMPLES;
}

void encoder_preset(encoder_t *e, bool first, bool second)
{
    e->pin_state = (uint8_t)((first ? 1u : 0u) | (second ? 2u : 0u));
    e->pin_candidate = e->pin_state;
}

static void enqueue(encoder_t *e, uint8_t button)
{
    if (e->queue_len < ENC_QUEUE_MAX) {
        e->queue[(e->queue_head + e->queue_len) % ENC_QUEUE_MAX] = button;
        e->queue_len++;
    }
}

static void decode(encoder_t *e, uint8_t old_state, uint8_t new_state)
{
    int steps = e->steps + quarter_step[(old_state << 2) | new_state];
    if (steps > 8) {
        steps = 8;
    } else if (steps < -8) {
        steps = -8;
    }
    e->steps = (int8_t)steps;

    if (new_state == ENC_REST || (e->half_detent && new_state == ENC_REST_HALF)) {
        if (e->steps >= 2) {
            enqueue(e, 1);
        } else if (e->steps <= -2) {
            enqueue(e, 2);
        }
        e->steps = 0;
    }
}

static void run_pulses(encoder_t *e)
{
    if (e->in_pulse) {
        if (--e->timer == 0) {
            e->in_pulse = false;
            e->output = 0;
            e->timer = ENC_PULSE_OFF_TICKS;
        }
        return;
    }
    if (e->timer > 0) {
        e->timer--;
    }
    if (e->timer == 0 && e->queue_len > 0) {
        e->output = e->queue[e->queue_head];
        e->queue_head = (uint8_t)((e->queue_head + 1u) % ENC_QUEUE_MAX);
        e->queue_len--;
        e->in_pulse = true;
        e->timer = ENC_PULSE_ON_TICKS;
    }
}

uint8_t encoder_step(encoder_t *e, bool first, bool second)
{
    uint8_t sample = (uint8_t)((first ? 1u : 0u) | (second ? 2u : 0u));
    uint8_t accepted = e->pin_state;

    /* Each pin is debounced on its own, so bounce on one never delays the other and the edge order (the
     * direction) is kept. */
    for (unsigned pin = 0; pin < 2u; pin++) {
        uint8_t bit = (uint8_t)(1u << pin);
        if ((sample ^ e->pin_candidate) & bit) {
            e->pin_candidate ^= bit;
            e->pin_count[pin] = 1;
        } else if (e->pin_count[pin] < 255u) {
            e->pin_count[pin]++;
        }
        if (e->pin_count[pin] >= ENC_DEBOUNCE_SAMPLES) {
            accepted = (uint8_t)((accepted & ~bit) | (e->pin_candidate & bit));
        }
    }
    if (accepted != e->pin_state) {
        uint8_t old_state = e->pin_state;
        e->pin_state = accepted;
        decode(e, old_state, accepted);
    }

    run_pulses(e);
    return e->output;
}

uint32_t buttons_report(uint8_t direct, const uint8_t enc[4], uint8_t sw_left, uint8_t sw_joy)
{
    uint32_t r = direct;
    r |= (uint32_t)(enc[0] & 3u) << 8;  /* buttons 9/10 */
    r |= (uint32_t)(enc[1] & 3u) << 10; /* 11/12 */
    r |= (uint32_t)(enc[2] & 3u) << 14; /* 15/16 */
    r |= (uint32_t)(enc[3] & 3u) << 30; /* 31/32 */

    /* Left switch: bit n is button 17 + n (22 = up, 23 = right). */
    r |= (uint32_t)sw_left << 16;

    /* Right funky (already reshaped): bit n is button 25 + n; bit 6 (31) adds to the wheel's button 31. */
    r |= (uint32_t)(sw_joy & JOY_BITS) << 24;
    return r;
}
