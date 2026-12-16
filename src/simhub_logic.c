/* See simhub_logic.h. */
#include "simhub_logic.h"

void simhub_init(simhub_t *s)
{
    for (unsigned n = 0; n < LED_COUNT; n++) {
        s->pending[n][LED_R] = 0u;
        s->pending[n][LED_G] = 0u;
        s->pending[n][LED_B] = 0u;
    }
    s->active = false;
    s->last_ms = 0u;
}

uint8_t simhub_scale(uint8_t v)
{
    return (uint8_t)(((uint32_t)v * LED_PWM_MAX + 127u) / 255u);
}

simhub_action_t simhub_packet(simhub_t *s, const uint8_t *pkt, uint32_t len, uint32_t now_ms)
{
    if (len < SIMHUB_HEADER_SIZE || len > SIMHUB_REPORT_SIZE || pkt[0] != SIMHUB_REPORT_ID) {
        return SIMHUB_NONE;
    }
    uint32_t first = pkt[1];
    uint32_t count = pkt[2];
    uint32_t flag = pkt[3];

    if (flag == SIMHUB_FLAG_DISCONNECT) {
        return simhub_release(s);
    }
    if (flag == SIMHUB_FLAG_CONNECT) {
        return SIMHUB_NONE; /* SimHub takes over with its first frame */
    }
    if (flag != SIMHUB_FLAG_MORE && flag != SIMHUB_FLAG_LAST) {
        return SIMHUB_NONE;
    }
    if (count > (len - SIMHUB_HEADER_SIZE) / 3u) {
        return SIMHUB_NONE; /* truncated packet */
    }

    for (uint32_t i = 0; i < count; i++) {
        uint32_t led = first + i;
        if (led >= LED_COUNT) {
            break;
        }
        const uint8_t *c = &pkt[SIMHUB_HEADER_SIZE + 3u * i];
        s->pending[led][LED_R] = simhub_scale(c[0]);
        s->pending[led][LED_G] = simhub_scale(c[1]);
        s->pending[led][LED_B] = simhub_scale(c[2]);
    }
    s->last_ms = now_ms;

    if (flag == SIMHUB_FLAG_LAST) {
        s->active = true;
        return SIMHUB_SHOW;
    }
    return SIMHUB_NONE;
}

simhub_action_t simhub_tick(simhub_t *s, uint32_t now_ms)
{
    if (s->active && (uint32_t)(now_ms - s->last_ms) > SIMHUB_TIMEOUT_MS) {
        s->active = false;
        return SIMHUB_RELEASE;
    }
    return SIMHUB_NONE;
}

simhub_action_t simhub_release(simhub_t *s)
{
    bool was_active = s->active;
    s->active = false;
    return was_active ? SIMHUB_RELEASE : SIMHUB_NONE;
}

void simhub_copy(const simhub_t *s, volatile uint8_t rgb[LED_COUNT][3])
{
    for (unsigned n = 0; n < LED_COUNT; n++) {
        rgb[n][LED_R] = s->pending[n][LED_R];
        rgb[n][LED_G] = s->pending[n][LED_G];
        rgb[n][LED_B] = s->pending[n][LED_B];
    }
}
