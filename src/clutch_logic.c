/* See clutch_logic.h. */
#include "clutch_logic.h"

switch_pos_t switch_decode(bool pa8_low, bool pa9_low, bool pd2_low)
{
    if (pa8_low && !pa9_low && !pd2_low) {
        return SWITCH_SET;
    }
    if (pd2_low && !pa8_low && !pa9_low) {
        return SWITCH_MODE1;
    }
    if (pa9_low && !pa8_low && !pd2_low) {
        return SWITCH_MODE2;
    }
    return SWITCH_NONE;
}

uint16_t clutch_combine(uint16_t a, uint16_t b, uint8_t bite)
{
    uint16_t hi = a > b ? a : b;
    uint16_t lo = a > b ? b : a;
    if (bite > CLUTCH_BITE_MAX) {
        bite = CLUTCH_BITE_MAX;
    }
    uint16_t scaled = (uint16_t)((uint32_t)hi * bite / CLUTCH_BITE_MAX);
    return lo > scaled ? lo : scaled;
}

void clutch_init(clutch_t *c, uint8_t bite)
{
    c->pos = SWITCH_NONE;
    c->candidate = SWITCH_NONE;
    c->count = 0;
    c->bite = bite > CLUTCH_BITE_MAX ? (uint8_t)CLUTCH_BITE_DEFAULT : bite;
    c->bite_at_entry = c->bite;
    c->setting = false;
    c->wheel_setting = false;
    c->long_done = false;
    c->hold_mask = false;
    c->hold_ms = 0;
    c->idle_ms = 0;
    c->pulse_ms = 0;
    c->prev = 0;
}

/* Press on 21: long starts a setting; short ends it, or sends the 21 pulse outside a setting. */
static void hold_step(clutch_t *c, bool hold, bool plugin_set)
{
    if (hold) {
        if (c->hold_ms < CLUTCH_LONG_MS) {
            c->hold_ms++;
        }
        if (c->hold_ms >= CLUTCH_LONG_MS && !c->long_done && !c->wheel_setting) {
            c->wheel_setting = true;
            c->long_done = true;
            c->idle_ms = 0;
        }
        return;
    }
    if (c->hold_ms > 0u && !c->long_done) {
        if (c->wheel_setting) {
            c->wheel_setting = false;
        } else if (!plugin_set) {
            c->pulse_ms = CLUTCH_PULSE_MS;
        }
    }
    c->hold_ms = 0;
    c->long_done = false;
}

uint32_t clutch_step(clutch_t *c, switch_pos_t raw, bool plugin_set, uint32_t buttons, bool *save)
{
    *save = false;
    if (raw != c->candidate) {
        c->candidate = raw;
        c->count = 1;
    } else if (c->count < CLUTCH_SWITCH_MS) {
        c->count++;
    }
    if (c->count >= CLUTCH_SWITCH_MS) {
        c->pos = c->candidate;
    }

    hold_step(c, (buttons & CLUTCH_BUTTON_HOLD) != 0u, plugin_set);
    uint32_t pressed = buttons & ~c->prev;
    c->prev = buttons;
    if (c->wheel_setting) {
        if ((pressed & (CLUTCH_BUTTON_UP | CLUTCH_BUTTON_DOWN)) != 0u) {
            c->idle_ms = 0;
        } else if (++c->idle_ms >= CLUTCH_IDLE_MS) {
            c->wheel_setting = false;
        }
    }

    bool setting = c->wheel_setting || plugin_set;
    if (setting && !c->setting) {
        c->bite_at_entry = c->bite;
    } else if (!setting && c->setting && c->bite != c->bite_at_entry) {
        *save = true;
    }
    c->setting = setting;

    if (setting) {
        c->hold_mask = true;
        if ((pressed & CLUTCH_BUTTON_UP) != 0u && c->bite < CLUTCH_BITE_MAX) {
            c->bite++;
        }
        if ((pressed & CLUTCH_BUTTON_DOWN) != 0u && c->bite > 0u) {
            c->bite--;
        }
    } else if ((buttons & (CLUTCH_BUTTON_UP | CLUTCH_BUTTON_DOWN)) == 0u) {
        c->hold_mask = false; /* setting over and pulse done: 9/10 go to the PC again */
    }

    uint32_t out = buttons & ~CLUTCH_BUTTON_HOLD;
    if (c->hold_mask) {
        out &= ~(CLUTCH_BUTTON_UP | CLUTCH_BUTTON_DOWN);
    }
    if (c->pulse_ms > 0u) {
        c->pulse_ms--;
        out |= CLUTCH_BUTTON_HOLD;
    }
    return out;
}

bool clutch_set_bite(clutch_t *c, uint8_t bite)
{
    if (!c->setting || bite > CLUTCH_BITE_MAX) {
        return false;
    }
    c->bite = bite;
    c->idle_ms = 0; /* the plugin's slider counts as turning, so a wheel setting stays open */
    return true;
}

void buttons_layer(uint32_t buttons, uint8_t pos, uint32_t out[2])
{
    if (pos == (uint8_t)SWITCH_MODE2) {
        out[0] = buttons & LAYER_FIXED;
        out[1] = buttons & ~LAYER_FIXED;
    } else {
        out[0] = buttons;
        out[1] = 0;
    }
}
