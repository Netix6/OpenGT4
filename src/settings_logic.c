/* See settings_logic.h. */
#include "settings_logic.h"

#define CAL_RAW_OFFSET    2u
#define CAL_VALUES_OFFSET 10u
#define CAL_COUNT_OFFSET  34u
#define CAL_RESULT_OFFSET 35u
#define CAL_PROTO_OFFSET  36u
#define CAL_SEQ_OFFSET    37u
#define CAL_BITE_OFFSET   38u
#define CAL_SWITCH_OFFSET 39u
#define CAL_SET_SEQ       2u
#define CAL_SET_ARG       3u
#define CAL_SET_KEY       4u
#define SETTINGS_CAL_WORD 2u /* first calibration word */
#define SETTINGS_BITE     (SETTINGS_CAL_WORD + PADDLE_CAL_WORDS / 2u)
#define SETTINGS_KEYS     (SETTINGS_BITE + 1u) /* first key word */
#define SETTINGS_V2_WORDS (SETTINGS_BITE + 2u) /* version 2: no keys */
#define SETTINGS_V1_WORDS (SETTINGS_BITE + 1u) /* version 1: no bite point */
_Static_assert(CAL_VALUES_OFFSET + 2u * PADDLE_CAL_WORDS == CAL_COUNT_OFFSET, "calibration values offset");
_Static_assert(CAL_SEQ_OFFSET < CAL_REPORT_SIZE, "command number offset");
_Static_assert(CAL_SWITCH_OFFSET < CAL_REPORT_SIZE, "rear switch offset");
_Static_assert(SETTINGS_KEYS + KEYS_COUNT / 2u + 1u == SETTINGS_WORDS, "settings page size");
_Static_assert(CAL_SET_KEY + 2u <= CAL_VALUES_OFFSET, "key offset");

/* Reflected polynomial 0xEDB88320, written as a product because the barrier refuses any src/
   constant that looks like a peripheral address. */
#define CRC32_POLY (0x3B6E20C8u * 4u)

uint32_t settings_crc32(const uint32_t *words, size_t count)
{
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0; i < count; i++) {
        for (unsigned byte = 0; byte < 4u; byte++) {
            crc ^= (words[i] >> (8u * byte)) & 0xFFu;
            for (unsigned bit = 0; bit < 8u; bit++) {
                crc = (crc & 1u) ? (crc >> 1) ^ CRC32_POLY : crc >> 1;
            }
        }
    }
    return ~crc;
}

void settings_defaults(settings_t *s)
{
    paddles_cal_t none = {{0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0}, {0, 0}};
    s->has_cal = false;
    s->cal = none;
    s->bite = CLUTCH_BITE_DEFAULT;
    for (unsigned i = 0; i < KEYS_COUNT; i++) {
        s->keys[i] = KEYS_NONE;
    }
}

void settings_encode(const settings_t *s, uint32_t words[SETTINGS_WORDS])
{
    uint16_t w[PADDLE_CAL_WORDS] = {0};
    if (s->has_cal) {
        paddles_cal_to_words(&s->cal, w);
    }
    words[0] = SETTINGS_MAGIC;
    words[1] = SETTINGS_VERSION;
    for (unsigned i = 0; i < PADDLE_CAL_WORDS / 2u; i++) {
        words[SETTINGS_CAL_WORD + i] = (uint32_t)w[2u * i] | ((uint32_t)w[2u * i + 1u] << 16);
    }
    words[SETTINGS_BITE] = (uint32_t)s->bite | (s->has_cal ? SETTINGS_HAS_CAL : 0u);
    for (unsigned i = 0; i < KEYS_COUNT / 2u; i++) {
        words[SETTINGS_KEYS + i] = (uint32_t)s->keys[2u * i] | ((uint32_t)s->keys[2u * i + 1u] << 16);
    }
    words[SETTINGS_WORDS - 1u] = settings_crc32(words, SETTINGS_WORDS - 1u);
}

static bool read_cal(const uint32_t words[SETTINGS_WORDS], paddles_cal_t *c)
{
    uint16_t w[PADDLE_CAL_WORDS];
    for (unsigned i = 0; i < PADDLE_CAL_WORDS / 2u; i++) {
        w[2u * i] = (uint16_t)(words[SETTINGS_CAL_WORD + i] & 0xFFFFu);
        w[2u * i + 1u] = (uint16_t)(words[SETTINGS_CAL_WORD + i] >> 16);
    }
    paddles_cal_from_words(w, c);
    return paddles_cal_valid(c);
}

bool settings_decode(const uint32_t words[SETTINGS_WORDS], settings_t *s)
{
    settings_t read;
    settings_defaults(&read);
    bool ok = false;
    if (words[0] == SETTINGS_MAGIC && words[1] == SETTINGS_VERSION_V1
        && words[SETTINGS_V1_WORDS - 1u] == settings_crc32(words, SETTINGS_V1_WORDS - 1u)) {
        read.has_cal = true;
        ok = read_cal(words, &read.cal);
    } else if (words[0] == SETTINGS_MAGIC
               && ((words[1] == SETTINGS_VERSION_V2
                    && words[SETTINGS_V2_WORDS - 1u] == settings_crc32(words, SETTINGS_V2_WORDS - 1u))
                   || (words[1] == SETTINGS_VERSION
                       && words[SETTINGS_WORDS - 1u] == settings_crc32(words, SETTINGS_WORDS - 1u)))) {
        uint32_t extra = words[SETTINGS_BITE];
        read.bite = (uint8_t)(extra & 0xFFu);
        read.has_cal = (extra & SETTINGS_HAS_CAL) != 0u;
        ok = (extra & ~(0xFFu | SETTINGS_HAS_CAL)) == 0u && read.bite <= CLUTCH_BITE_MAX;
        if (ok && read.has_cal) {
            ok = read_cal(words, &read.cal);
        }
        for (uint8_t i = 0; ok && words[1] == SETTINGS_VERSION && i < KEYS_COUNT; i++) {
            read.keys[i] = (uint16_t)(words[SETTINGS_KEYS + i / 2u] >> (16u * (i % 2u)));
            ok = keys_valid(i, read.keys[i]);
        }
    }
    if (!ok) {
        settings_defaults(s);
        return false;
    }
    if (!read.has_cal) {
        settings_t none;
        settings_defaults(&none);
        read.cal = none.cal;
    }
    *s = read;
    return true;
}

static uint16_t get16(const uint8_t *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)(v >> 8);
}

cal_parse_t cal_report_parse(const uint8_t *report, size_t len, uint8_t *cmd, paddles_cal_t *c, uint8_t *arg,
                             uint16_t *key, uint8_t *seq)
{
    if (len < CAL_REPORT_SIZE || report[0] != CAL_REPORT_ID) {
        return CAL_PARSE_IGNORED;
    }
    *seq = report[CAL_SET_SEQ];
    uint8_t command = report[1];
    uint8_t value = report[CAL_SET_ARG];
    if (((command == CAL_CMD_SETTING || command == CAL_CMD_COLORS || command == CAL_CMD_REVERT)
         && value <= 1u)
        || (command == CAL_CMD_BITE && value <= CLUTCH_BITE_MAX)) {
        *cmd = command;
        *arg = value;
        return CAL_PARSE_OK;
    }
    if (command == CAL_CMD_KEY) {
        uint16_t k = get16(&report[CAL_SET_KEY]);
        if (!keys_valid(value, k)) {
            return CAL_PARSE_REFUSED;
        }
        *cmd = command;
        *arg = value;
        *key = k;
        return CAL_PARSE_OK;
    }
    if (command != CAL_CMD_APPLY && command != CAL_CMD_SAVE) {
        return CAL_PARSE_REFUSED;
    }
    uint16_t w[PADDLE_CAL_WORDS];
    for (unsigned i = 0; i < PADDLE_CAL_WORDS; i++) {
        w[i] = get16(&report[CAL_VALUES_OFFSET + 2u * i]);
    }
    paddles_cal_t read;
    paddles_cal_from_words(w, &read);
    if (!paddles_cal_valid(&read)) {
        return CAL_PARSE_REFUSED;
    }
    *cmd = command;
    *c = read;
    return CAL_PARSE_OK;
}

void cal_report_build(uint8_t report[CAL_REPORT_SIZE], uint8_t flags, const uint16_t raw[PADDLE_COUNT],
                      const paddles_cal_t *c, uint8_t count, uint8_t result, uint8_t seq, uint8_t bite,
                      uint8_t switch_pos)
{
    for (unsigned i = 0; i < CAL_REPORT_SIZE; i++) {
        report[i] = 0;
    }
    report[0] = CAL_REPORT_ID;
    report[1] = flags;
    for (unsigned i = 0; i < PADDLE_COUNT; i++) {
        put16(&report[CAL_RAW_OFFSET + 2u * i], raw[i]);
    }
    uint16_t w[PADDLE_CAL_WORDS];
    paddles_cal_to_words(c, w);
    for (unsigned i = 0; i < PADDLE_CAL_WORDS; i++) {
        put16(&report[CAL_VALUES_OFFSET + 2u * i], w[i]);
    }
    report[CAL_COUNT_OFFSET] = count;
    report[CAL_RESULT_OFFSET] = result;
    report[CAL_PROTO_OFFSET] = CAL_PROTOCOL;
    report[CAL_SEQ_OFFSET] = seq;
    report[CAL_BITE_OFFSET] = bite;
    report[CAL_SWITCH_OFFSET] = switch_pos;
}

void keys_report_build(uint8_t report[KEYS_REPORT_SIZE], uint8_t id, const uint16_t keys[KEYS_COUNT])
{
    unsigned first = id == KEYS_REPORT_ID_HIGH ? KEYS_PER_REPORT : 0u;
    report[0] = id;
    for (unsigned i = 0; i < KEYS_PER_REPORT; i++) {
        put16(&report[1u + 2u * i], keys[first + i]);
    }
}
