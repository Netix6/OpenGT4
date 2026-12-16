/* See keys_logic.h. */
#include "keys_logic.h"

#include "clutch_logic.h"

bool keys_valid(uint8_t index, uint16_t key)
{
    if (index >= KEYS_COUNT) {
        return false;
    }
    if (key == KEYS_NONE) {
        return true;
    }
    if ((LAYER_FIXED & (1ul << index)) != 0u) {
        return false;
    }
    uint8_t usage = (uint8_t)(key & 0xFFu);
    return usage == 0u || (usage >= KEYS_USAGE_MIN && usage <= KEYS_USAGE_MAX);
}

uint32_t keys_report(uint32_t buttons, uint8_t pos, const uint16_t keys[KEYS_COUNT],
                     uint8_t kb[KB_REPORT_SIZE])
{
    for (unsigned i = 0; i < KB_REPORT_SIZE; i++) {
        kb[i] = 0;
    }
    kb[0] = KB_REPORT_ID;
    if (pos != (uint8_t)SWITCH_MODE1) {
        return buttons;
    }
    unsigned n = 0;
    for (uint8_t i = 0; i < KEYS_COUNT; i++) {
        uint16_t key = keys[i];
        if ((buttons & (1ul << i)) == 0u || !keys_valid(i, key) || key == KEYS_NONE) {
            continue;
        }
        buttons &= ~(1ul << i);
        kb[1] |= (uint8_t)(key >> 8);
        uint8_t usage = (uint8_t)(key & 0xFFu);
        bool listed = usage == 0u;
        for (unsigned k = 0; k < n && !listed; k++) {
            listed = kb[3u + k] == usage;
        }
        if (!listed && n < KB_KEYS) {
            kb[3u + n] = usage;
            n++;
        }
    }
    return buttons;
}
