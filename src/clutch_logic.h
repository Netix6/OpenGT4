/* Pure logic for the rear switch and the dual clutch, no hardware access, tested on the PC.
 * - Dual clutch: Y axis = max(least pulled paddle, bite point x most pulled paddle), always sent; Z and Rx
 * keep both paddles apart. Same formula as the original.
 * - Rear switch: SET = PA8 low, Mode 1 = PD2 low, Mode 2 = PA9 low. SET is normal, Mode 1 sends keyboard keys
 *   (keys_logic.h), Mode 2 a second layer of buttons (buttons_layer).
 * - Bite point setting, in every switch position: hold the right knob (button 21) for CLUTCH_LONG_MS, then
 * the right encoder (9/10) moves the point by 1 % per detent; a press on 21, or CLUTCH_IDLE_MS without
 * turning, ends it. The plugin can start one too. 21 is never sent as is: a short press goes out on release
 * as a CLUTCH_PULSE_MS pulse, and 9/10 are not sent during the setting. A changed point is saved when it
 * ends. */
#ifndef CLUTCH_LOGIC_H
#define CLUTCH_LOGIC_H

#include <stdbool.h>
#include <stdint.h>

#define CLUTCH_BITE_MAX     100u /* bite point in %, 0 to CLUTCH_BITE_MAX */
#define CLUTCH_BITE_DEFAULT 50u  /* when nothing is saved */
#define CLUTCH_SWITCH_MS    20u  /* a switch position counts after 20 ms unchanged */
#define CLUTCH_LONG_MS      3000u
#define CLUTCH_IDLE_MS      5000u
#define CLUTCH_PULSE_MS     50u

/* Report buttons (bit n = button n + 1). */
#define CLUTCH_BUTTON_DOWN (1ul << 8)  /* 9: right encoder, one way */
#define CLUTCH_BUTTON_UP   (1ul << 9)  /* 10: right encoder, the other way */
#define CLUTCH_BUTTON_HOLD (1ul << 20) /* 21: right encoder press */

typedef enum {
    SWITCH_NONE, /* no pin low, or several: between positions, or no switch */
    SWITCH_SET,
    SWITCH_MODE1,
    SWITCH_MODE2,
} switch_pos_t;

/* Position from the pins (true = pin low). */
switch_pos_t switch_decode(bool pa8_low, bool pa9_low, bool pd2_low);

uint16_t clutch_combine(uint16_t a, uint16_t b, uint8_t bite);

/* Mode 2: second layer of buttons. Buttons move to 33-64, except the top paddles (13 and 14, gear shifts).
 * out[0]: buttons 1-32, out[1]: 33-64. */
#define LAYER_FIXED ((1ul << 12) | (1ul << 13))
void buttons_layer(uint32_t buttons, uint8_t pos, uint32_t out[2]);

typedef struct {
    switch_pos_t pos;       /* position in effect */
    switch_pos_t candidate; /* last position seen */
    uint8_t count;          /* ms since candidate last changed */
    uint8_t bite;           /* current bite point, in % */
    uint8_t bite_at_entry;  /* value when the setting started */
    bool setting;           /* setting active (wheel or plugin) */
    bool wheel_setting;     /* setting started by the long press */
    bool long_done;         /* this press already served as a long press: its release does not count */
    bool hold_mask;         /* 9/10 hidden: setting active, or 9/10 not released since */
    uint16_t hold_ms;       /* how long 21 has been held */
    uint16_t idle_ms;       /* wheel setting time without turning */
    uint8_t pulse_ms;       /* rest of the 21 pulse to send */
    uint32_t prev;          /* buttons at the previous call (9/10 edges) */
} clutch_t;

void clutch_init(clutch_t *c, uint8_t bite);

/* Every 1 ms. raw: switch_decode of the pins. plugin_set: setting asked by the plugin. buttons: report mask.
 * Returns the mask to send. *save turns true when a setting ends with a changed bite point, for the main loop
 * to save. */
uint32_t clutch_step(clutch_t *c, switch_pos_t raw, bool plugin_set, uint32_t buttons, bool *save);

/* Bite point sent by the plugin: taken only during a setting (otherwise false, nothing changes). Restarts the
 * CLUTCH_IDLE_MS count, like a detent. */
bool clutch_set_bite(clutch_t *c, uint8_t bite);

#endif
