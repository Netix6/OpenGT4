/* See leds_logic.h. */
#include "leds_logic.h"

static void frame_fill(led_frame_t *f, uint8_t reg, uint8_t len, uint8_t value)
{
    f->reg = reg;
    f->len = len;
    for (unsigned i = 0; i < LED_CHANNELS; i++) {
        f->data[i] = (i < len) ? value : 0u;
    }
}

void leds_default(volatile uint8_t rgb[LED_COUNT][3])
{
    for (unsigned n = 0; n < LED_COUNT; n++) {
        uint8_t v = (n < LED_DEFAULT_COUNT) ? (uint8_t)LED_PWM_MAX : 0u;
        rgb[n][LED_R] = v;
        rgb[n][LED_G] = v;
        rgb[n][LED_B] = v;
    }
}

/* Fill order (LED number - 1, see leds_logic.h): left bottom, 3rd, 2nd, top, then right bottom, 3rd, 2nd,
 * top. */
static const uint8_t k_gauge_order[LED_DEFAULT_COUNT] = {0, 1, 3, 2, 7, 6, 5, 4};

void leds_gauge(uint8_t percent, volatile uint8_t rgb[LED_COUNT][3])
{
    if (percent > 100u) {
        percent = 100u;
    }
    unsigned lit = ((unsigned)percent * LED_DEFAULT_COUNT + 50u) / 100u;
    for (unsigned n = 0; n < LED_COUNT; n++) {
        rgb[n][LED_R] = 0;
        rgb[n][LED_G] = 0;
        rgb[n][LED_B] = 0;
    }
    for (unsigned i = 0; i < lit; i++) {
        rgb[k_gauge_order[i]][LED_G] = (uint8_t)LED_PWM_MAX;
    }
}

void leds_init_frame(unsigned i, led_frame_t *f)
{
    switch (i) {
    case 0:
        frame_fill(f, IS31_REG_RESET, 1u, 0u);
        break;
    case 1:
        frame_fill(f, IS31_REG_PWM, LED_CHANNELS, 0u);
        break;
    case 2:
        frame_fill(f, IS31_REG_CONTROL, LED_CHANNELS, IS31_CONTROL_ON_HALF);
        break;
    case 3:
        frame_fill(f, IS31_REG_GLOBAL, 1u, 0u);
        break;
    case 4:
        frame_fill(f, IS31_REG_FREQ, 1u, 0u);
        break;
    case 5:
        frame_fill(f, IS31_REG_UPDATE, 1u, 0u);
        break;
    default:
        frame_fill(f, IS31_REG_SHUTDOWN, 1u, 1u);
        break;
    }
}

static uint8_t clamp(uint8_t v)
{
    return (v > LED_PWM_MAX) ? (uint8_t)LED_PWM_MAX : v;
}

void leds_pwm_frame(const volatile uint8_t rgb[LED_COUNT][3], led_frame_t *f)
{
    f->reg = IS31_REG_PWM;
    f->len = LED_CHANNELS;
    for (unsigned n = 0; n < LED_COUNT; n++) {
        f->data[3u * n + LED_OFFSET_R] = clamp(rgb[n][LED_R]);
        f->data[3u * n + LED_OFFSET_G] = clamp(rgb[n][LED_G]);
        f->data[3u * n + LED_OFFSET_B] = clamp(rgb[n][LED_B]);
    }
}

void leds_update_frame(led_frame_t *f)
{
    frame_fill(f, IS31_REG_UPDATE, 1u, 0u);
}

void leds_keepalive_frame(unsigned i, led_frame_t *f)
{
    static const uint8_t init_index[LED_KEEPALIVE_FRAMES] = {2u, 3u, 4u, 6u};
    leds_init_frame(init_index[(i < LED_KEEPALIVE_FRAMES) ? i : 0u], f);
}

uint32_t leds_elapsed(uint32_t start, uint32_t now, uint32_t load)
{
    return (start >= now) ? start - now : start + load - now;
}

void leds_report_build(uint8_t report[LEDS_REPORT_SIZE], const volatile uint8_t rgb[LED_COUNT][3],
                       uint32_t pressed)
{
    report[0] = LEDS_REPORT_ID;
    for (unsigned n = 0; n < LED_DEFAULT_COUNT; n++) {
        report[1u + 3u * n] = rgb[n][LED_R];
        report[2u + 3u * n] = rgb[n][LED_G];
        report[3u + 3u * n] = rgb[n][LED_B];
    }
    for (unsigned i = 0; i < 4u; i++) {
        report[1u + 3u * LED_DEFAULT_COUNT + i] = (uint8_t)(pressed >> (8u * i));
    }
}
