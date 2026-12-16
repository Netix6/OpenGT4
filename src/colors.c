/* See colors.h. */

#include "colors.h"

#include "colors_logic.h"
#include "leds_hw.h"

enum {
    MODE_IDLE,    /* nothing to play, LED table untouched */
    MODE_RESET,   /* set soft white unless SimHub drives the LEDs, then MODE_IDLE */
    MODE_PLAY,    /* play the stored colors while SimHub is silent */
    MODE_RECORD,  /* take a frame of what SimHub shows every COLORS_TICK_MS */
    MODE_STOPPED, /* SimHub went silent during the recording */
};

/* Recording, then colors image (colors_logic.h). The interrupt writes it only in MODE_RECORD, past the first
   s_n frames, and reads it only in MODE_PLAY. */
static uint32_t s_buf[COLORS_BUF_WORDS];
static volatile uint8_t s_mode;
static volatile unsigned s_n;     /* frames recorded */
static volatile unsigned s_count; /* frames in the loop being played */
static volatile unsigned s_index; /* frame being played */
static unsigned s_ms;             /* interrupt only: ms since the last frame */
static colors_finder_t s_finder;  /* main loop only */
static unsigned s_checked;        /* main loop only: frames seen at the last search */
static unsigned s_start;          /* main loop only: start of the kept loop (1 or more) */

static const uint32_t *play_frame(unsigned i)
{
    return &s_buf[COLORS_IMAGE_START + COLORS_HEADER_WORDS + COLORS_FRAME_WORDS * i];
}

void colors_tick(bool simhub_active)
{
    if (++s_ms < COLORS_TICK_MS) {
        return;
    }
    s_ms = 0;
    uint8_t mode = s_mode;
    if (mode == MODE_RECORD) {
        if (!simhub_active) {
            s_mode = MODE_STOPPED;
            return;
        }
        unsigned n = s_n;
        if (n < COLORS_MAX_SAMPLES) {
            colors_pack(g_led_rgb, &s_buf[COLORS_FRAME_WORDS * n]);
            s_n = n + 1u;
        }
    } else if (mode == MODE_PLAY) {
        unsigned i = s_index;
        if (!simhub_active) {
            colors_unpack(play_frame(i), g_led_rgb);
        }
        s_index = (i + 1u < s_count) ? i + 1u : 0u;
    } else if (mode == MODE_RESET) {
        if (!simhub_active) {
            leds_default(g_led_rgb);
        }
        s_mode = MODE_IDLE;
    }
}

bool colors_show(volatile uint8_t rgb[LED_COUNT][3])
{
    if (s_mode != MODE_PLAY) {
        return false;
    }
    colors_unpack(play_frame(s_index), rgb);
    return true;
}

uint32_t *colors_image(void)
{
    return &s_buf[COLORS_IMAGE_START];
}

void colors_play(unsigned count)
{
    s_mode = MODE_IDLE;
    if (count == 0u || count > COLORS_MAX_FRAMES) {
        s_mode = MODE_RESET;
        return;
    }
    s_count = count;
    s_index = 0;
    s_mode = MODE_PLAY;
}

bool colors_record_start(bool simhub_active)
{
    if (!simhub_active) {
        return false;
    }
    s_mode = MODE_IDLE;
    s_n = 0;
    colors_finder_init(&s_finder);
    s_checked = 0;
    s_start = 1;
    s_mode = MODE_RECORD;
    return true;
}

colors_record_t colors_record_poll(unsigned *count)
{
    if (s_mode == MODE_STOPPED) {
        return COLORS_STOPPED;
    }
    unsigned n = s_n;
    if (n < s_checked + 10u && n < COLORS_MAX_SAMPLES) {
        return COLORS_RECORDING;
    }
    s_checked = n;
    unsigned p = colors_finder_run(&s_finder, s_buf, n);
    if (p != 0u) {
        s_mode = MODE_IDLE;
        s_start = colors_best_start(s_buf, n, p);
        colors_header(colors_record_image(), &s_buf[COLORS_FRAME_WORDS * s_start], p);
        *count = p;
        return COLORS_FOUND;
    }
    if (n >= COLORS_MAX_SAMPLES) {
        /* No loop (random effect, or a loop over 12 s): keep the last 12 s and loop them. */
        s_mode = MODE_IDLE;
        s_start = n - COLORS_MAX_FRAMES;
        colors_header(colors_record_image(), &s_buf[COLORS_FRAME_WORDS * s_start], COLORS_MAX_FRAMES);
        *count = COLORS_MAX_FRAMES;
        return COLORS_FOUND;
    }
    return COLORS_RECORDING;
}

uint32_t *colors_record_image(void)
{
    return &s_buf[COLORS_FRAME_WORDS * s_start - COLORS_HEADER_WORDS];
}

bool colors_recording(void)
{
    uint8_t mode = s_mode;
    return mode == MODE_RECORD || mode == MODE_STOPPED;
}
