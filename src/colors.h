/* Stored colors: records what SimHub shows and loops it when SimHub is silent, instead of soft white. Frames
 * are taken and played in the USB interrupt (start of frame, once per ms), like SimHub packets, so the LED
 * table never has two writers at once. Loop search and flash writes run in the main loop (main.c). Format and
 * search: colors_logic.h. */
#ifndef COLORS_H
#define COLORS_H

#include <stdbool.h>
#include <stdint.h>

#include "leds_logic.h"

typedef enum {
    COLORS_RECORDING, /* recording, no loop yet */
    COLORS_FOUND,     /* done: *count frames to keep, ready in colors_record_image() (the loop, or
                         the last COLORS_MAX_FRAMES frames without one) */
    COLORS_STOPPED,   /* SimHub went silent during the recording */
} colors_record_t;

/* USB interrupt, at each start of frame. simhub_active: SimHub drives the LEDs. */
void colors_tick(bool simhub_active);

/* USB interrupt, when SimHub lets go: puts the stored colors into rgb at once (true), or false if there are
 * none (set soft white). */
bool colors_show(volatile uint8_t rgb[LED_COUNT][3]);

/* Main loop. Colors image (header then frames, COLORS_IMAGE_WORDS words at most), to read from or write to
 * flash. Do not touch it during a recording. */
uint32_t *colors_image(void);

/* Main loop. Plays the count frames of colors_image() (already checked) or, with 0, sets soft white unless
 * SimHub drives the LEDs. Stops a recording. */
void colors_play(unsigned count);

/* Main loop. Starts a recording (stops playback). False, nothing changed, if SimHub is not driving the LEDs.
 */
bool colors_record_start(bool simhub_active);

/* Main loop, while recording: looks for the loop every 10 frames. After COLORS_FOUND or COLORS_STOPPED the
 * recording is over: call colors_play. */
colors_record_t colors_record_poll(unsigned *count);

/* Main loop, after COLORS_FOUND: image to write to flash (header then the kept loop), inside the recording
 * buffer. */
uint32_t *colors_record_image(void);

/* True while recording. */
bool colors_recording(void);

#endif
