/* Pure logic for stored colors: flash format of the colors area, and the loop search in a recording of what
 * SimHub shows. Tested on the PC; recording and playback are in colors.c, flash writes
 * in settings_store.c. The wheel takes a frame of the 8 LEDs every COLORS_TICK_MS, finds the shortest period
 * that repeats, keeps one loop and plays it when SimHub is silent. Fixed colors give a one-frame loop. */
#ifndef COLORS_LOGIC_H
#define COLORS_LOGIC_H

#include <stdbool.h>
#include <stdint.h>

#include "leds_logic.h"

#define COLORS_LEDS        LED_DEFAULT_COUNT /* the 8 button LEDs */
#define COLORS_FRAME_WORDS 6u                /* 8 LEDs x R, G, B = 24 bytes, 4 per word, low first */
#define COLORS_TICK_MS     20u               /* one frame every 20 ms */

/* Loops last 12 s at most. A loop is trusted only once seen twice in full and with COLORS_MIN_WINDOW more
 * frames (4 s), so an animation that pauses is not taken for fixed colors. */
#define COLORS_MAX_FRAMES  600u
#define COLORS_MIN_WINDOW  200u
#define COLORS_MAX_SAMPLES (2u * COLORS_MAX_FRAMES)

/* Two frames match if no color moved more than COLORS_TOLERANCE (out of LED_PWM_MAX). Frames are compared
 * within
 * +/- COLORS_JITTER frames: SimHub does not send at our pace, and the real period is rarely a multiple of 20
 * ms. */
#define COLORS_TOLERANCE 10u
#define COLORS_JITTER    3u

/* A loop is compared to the COLORS_LOOKBACK loops around it; a frame equal to the previous one (a step SimHub
 * dropped) is accepted COLORS_HOLD_MAX times in a row at most (200 ms). */
#define COLORS_LOOKBACK 3u
#define COLORS_HOLD_MAX 10u
#define COLORS_SPREAD   (2u * COLORS_JITTER + COLORS_HOLD_MAX) /* periods tried after the shortest */

/* Colors area (8 pages, see settings_store.h): word 0 = COLORS_MAGIC, word 1 = COLORS_VERSION, word 2 = frame
 * count (1 to COLORS_MAX_FRAMES), word 3 = CRC-32 of the frames, then the frames. Empty, damaged or another
 * version: no stored colors (soft white). */
#define COLORS_MAGIC        0x3143474Fu /* "OGC1" in memory */
#define COLORS_VERSION      1u
#define COLORS_HEADER_WORDS 4u
#define COLORS_IMAGE_WORDS  (COLORS_HEADER_WORDS + COLORS_FRAME_WORDS * COLORS_MAX_FRAMES)

/* Recording buffer: frame k at word COLORS_FRAME_WORDS * k. Once the loop and its start s are found
 * (colors_best_start), the header goes into the last 4 words of frame s - 1, where the image to write starts.
 * For playback, the image starts at word COLORS_IMAGE_START (header in frame 0, frames from frame 1). */
#define COLORS_BUF_WORDS   (COLORS_FRAME_WORDS * COLORS_MAX_SAMPLES)
#define COLORS_IMAGE_START (COLORS_FRAME_WORDS - COLORS_HEADER_WORDS)

/* Frame of LEDs 1-8 from the table (values 0 to LED_PWM_MAX). */
void colors_pack(const volatile uint8_t rgb[LED_COUNT][3], uint32_t frame[COLORS_FRAME_WORDS]);

/* Frame back into the table: LEDs 1-8 capped at LED_PWM_MAX, LEDs 9-12 off. */
void colors_unpack(const uint32_t frame[COLORS_FRAME_WORDS], volatile uint8_t rgb[LED_COUNT][3]);

/* True if none of the 24 colors differs by more than COLORS_TOLERANCE. */
bool colors_close(const uint32_t a[COLORS_FRAME_WORDS], const uint32_t b[COLORS_FRAME_WORDS]);

/* Periods already ruled out: a period that stopped matching never matches again. */
typedef struct {
    uint8_t dead[COLORS_MAX_FRAMES / 8u + 1u];
} colors_finder_t;

void colors_finder_init(colors_finder_t *f);

/* buf: n recorded frames (at most COLORS_MAX_SAMPLES). Returns a period P (frames, 1 to COLORS_MAX_FRAMES),
 * or 0 for none yet (call again with more frames, same f and buf). P needs n - P >= P and n - P >=
 * COLORS_MIN_WINDOW; every frame k >= P matches the same place in one of the nearby loops (+/- COLORS_JITTER,
 * or a repeat of the previous frame up to COLORS_HOLD_MAX times), and the last frames match the first loop (a
 * quarter off at most). Of the shortest period and the next COLORS_SPREAD, returns the one that fits best. */
unsigned colors_finder_run(colors_finder_t *f, const uint32_t *buf, unsigned n);

/* Start (1 or more) of the p-frame loop to keep out of n frames: the one closest to its neighbours, so a step
 * SimHub dropped is not kept. */
unsigned colors_best_start(const uint32_t *buf, unsigned n, unsigned p);

/* Header for a loop of count frames (1 to COLORS_MAX_FRAMES) stored in frames. */
void colors_header(uint32_t header[COLORS_HEADER_WORDS], const uint32_t *frames, unsigned count);

/* Frame count of an intact header (right magic and version, 1 to COLORS_MAX_FRAMES), else 0. */
unsigned colors_header_count(const uint32_t header[COLORS_HEADER_WORDS]);

/* True if the header is intact and the frames have its checksum. */
bool colors_image_valid(const uint32_t header[COLORS_HEADER_WORDS], const uint32_t *frames);

#endif
