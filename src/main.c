/* OpenGT4 firmware for the Simagic GT4-C wheel. It lives at 0x08008000 and is started by the Simagic
   bootloader left in the wheel (bootloader.c). Pins used: PB7, USB (PA11/PA12), buttons and rear switch
   (inputs_hw.c), paddles PC0-PC3 (paddles_hw.c), LEDs PC4-PC6 (leds_hw.c). Every other pin stays an input,
   and PA13/PA14 keep their SWD function from reset. */

#include "board.h"
#include "bootloader.h"
#include "colors.h"
#include "colors_logic.h"
#include "inputs_hw.h"
#include "leds_hw.h"
#include "paddles_hw.h"
#include "settings_logic.h"
#include "settings_store.h"
#include "usb_hid.h"

_Static_assert(SETTINGS_STORE_WORDS == SETTINGS_WORDS, "settings page size");
_Static_assert(COLORS_IMAGE_WORDS <= SETTINGS_STORE_COLORS_WORDS, "stored colors area size");

/* The plugin reads report 0x81 every 50 ms while its tab is open. A bite point setting it started ends after
   2 s without a read, so a closed or crashed SimHub never leaves the wheel stuck in that setting. */
#define PLUGIN_TIMEOUT_MS 2000u

/* Runs a plugin command without touching flash. What must be saved goes into *want, with *write set.
 *unsaved: the calibration in use was tried (APPLY) and not saved. */
static uint8_t handle_cal(uint8_t cmd, const paddles_cal_t *c, uint8_t arg, uint16_t key, settings_t *want,
                          bool *write, bool *unsaved)
{
    if (cmd == CAL_CMD_KEY) {
        want->keys[arg] = key; /* arg < KEYS_COUNT, checked by cal_report_parse */
        *write = true;
        return CAL_RESULT_OK;
    }
    if (cmd == CAL_CMD_REVERT) {
        /* arg 1 forgets the saved calibration (cal_report_parse only lets 0 or 1 through). The paddles take
           what the page holds after the write, in the main loop. */
        if (arg != 0u && want->has_cal) {
            want->has_cal = false;
            *write = true;
        }
        *unsaved = false;
        return CAL_RESULT_OK;
    }
    if (cmd == CAL_CMD_SETTING) {
        inputs_set_plugin_setting(arg != 0u);
        return CAL_RESULT_OK;
    }
    if (cmd == CAL_CMD_BITE) {
        if (!inputs_setting()) {
            return CAL_RESULT_REFUSED;
        }
        inputs_request_bite(arg);
        return CAL_RESULT_OK;
    }
    if (!paddles_request_cal(c)) {
        return CAL_RESULT_REFUSED;
    }
    if (cmd == CAL_CMD_APPLY) {
        *unsaved = true;
    } else {
        want->has_cal = true;
        want->cal = *c;
        *write = true;
    }
    return CAL_RESULT_OK;
}

/* Rescue: button 4 and right funky up (button 29) held for RESCUE_MS while plugging in switch to update mode,
   before the rest of the startup can fail. The combo must show up within RESCUE_SETTLE_MS, otherwise the
   wheel starts normally without waiting. */
#define RESCUE_BUTTONS   ((1u << 3) | (1u << 28))
#define RESCUE_SETTLE_MS 50u
#define RESCUE_MS        2000u

static bool rescue_held(void)
{
    uint32_t start = inputs_ms();
    while ((inputs_buttons() & RESCUE_BUTTONS) != RESCUE_BUTTONS) {
        if (inputs_ms() - start >= RESCUE_SETTLE_MS) {
            return false;
        }
    }
    start = inputs_ms();
    while (inputs_ms() - start < RESCUE_MS) {
        if ((inputs_buttons() & RESCUE_BUTTONS) != RESCUE_BUTTONS) {
            return false;
        }
    }
    return true;
}

/* Reads the stored colors from flash, checks them and plays them whenever SimHub is silent. Returns the
   number of frames (0: none, soft white). */
static unsigned load_colors(void)
{
    uint32_t *image = colors_image();
    settings_store_colors_read(0, image, COLORS_HEADER_WORDS);
    unsigned count = colors_header_count(image);
    if (count != 0u) {
        settings_store_colors_read(COLORS_HEADER_WORDS, &image[COLORS_HEADER_WORDS],
                                   COLORS_FRAME_WORDS * count);
        if (!colors_image_valid(image, &image[COLORS_HEADER_WORDS])) {
            count = 0;
        }
    }
    colors_play(count);
    return count;
}

int main(void)
{
    bootloader_start_app(); /* first: vector table and interrupts */
    usb_hid_disconnect();   /* the bootloader leaves USB running: reset it, pull-up off */
    board_init_pb7();

    /* No crystal means no accurate 48 MHz, so no USB: wait here, SWD stays usable. */
    if (!board_clock_on_pll()) {
        for (;;) {
        }
    }

    /* Saved settings (paddle calibration, bite point, Mode 1 keys), or defaults. */
    settings_t saved;
    uint32_t words[SETTINGS_WORDS];
    settings_store_read(words);
    (void)settings_decode(words, &saved);
    paddles_start(saved.has_cal ? &saved.cal : NULL); /* before inputs_start: its SysTick reads the paddles */
    usb_hid_set_saved(saved.has_cal);
    usb_hid_set_keys(saved.keys);
    bool colors_saved = load_colors() != 0u;
    bool colors_failed = false;
    inputs_start(saved.bite);
    if (rescue_held()) {
        bootloader_enter(); /* erases the magic word and resets: the wheel stays in GT4BOOT */
    }
    /* After inputs_start (its delays read the SysTick counter) and before USB, so its startup colors never
       overwrite a frame already received from SimHub. */
    leds_start();
    board_init_usb();
    usb_hid_start();

    /* Main loop, everything that may be interrupted: LED I2C, the magic word once USB is configured (proof
       the firmware works), the switch to the bootloader asked by the PC, plugin commands and flash writes,
       and the bite point gauge. */
    bool confirmed = false;
    bool unsaved = false;
    for (;;) {
        if (!confirmed && usb_hid_configured()) {
            bootloader_confirm();
            confirmed = true;
        }
        if (usb_hid_boot_requested()) {
            bootloader_enter();
        }

        /* At most one settings page write per pass, and none when the page already holds the same words
           (wear). Writing stalls the whole core for the erase (2 ms typical, 100 ms max, since code and
           interrupts run from flash); USB answers NAK meanwhile and the PC retries. */
        paddles_cal_t cal;
        uint8_t cmd = 0;
        uint8_t arg = 0;
        uint16_t key = KEYS_NONE;
        /* While colors are being recorded, the next command waits in the USB box (later ones get BUSY and the
           plugin resends them). */
        bool has_cmd = !colors_recording() && usb_hid_cal_take(&cmd, &cal, &arg, &key);
        uint8_t result = CAL_RESULT_OK;
        settings_t want = saved;
        bool write = false;
        if (has_cmd && cmd == CAL_CMD_COLORS && arg != 0u) {
            if (colors_record_start(usb_hid_simhub_active())) {
                colors_failed = false;
            } else {
                result = CAL_RESULT_SILENT;
            }
        } else if (has_cmd && cmd == CAL_CMD_COLORS) {
            result = settings_store_colors_write(colors_image(), 0) ? CAL_RESULT_OK : CAL_RESULT_FLASH;
            colors_saved = load_colors() != 0u;
            colors_failed = false;
        } else if (has_cmd) {
            result = handle_cal(cmd, &cal, arg, key, &want, &write, &unsaved);
        }

        /* Recording done: the loop found (or the last 12 s) is written to flash, which stalls the core for
           about 0.2 s. If SimHub went silent, nothing changes. Either way, the stored colors are read back
           and played. */
        unsigned frames = 0;
        colors_record_t rec = colors_recording() ? colors_record_poll(&frames) : COLORS_RECORDING;
        if (rec == COLORS_FOUND) {
            colors_failed = !settings_store_colors_write(colors_record_image(),
                                                         COLORS_HEADER_WORDS + COLORS_FRAME_WORDS * frames);
        } else if (rec != COLORS_RECORDING) {
            colors_failed = true;
        }
        if (rec != COLORS_RECORDING) {
            colors_saved = load_colors() != 0u;
        }
        usb_hid_set_colors_flags((uint8_t)((colors_saved ? CAL_FLAG_COLORS : 0u)
                                           | (colors_recording() ? CAL_FLAG_RECORDING : 0u)
                                           | (colors_failed ? CAL_FLAG_REC_FAIL : 0u)));
        uint8_t bite;
        if (inputs_take_bite_save(&bite)) {
            want.bite = bite;
            write = true;
        }
        if (write) {
            uint32_t stored[SETTINGS_WORDS];
            settings_encode(&want, words);
            settings_store_read(stored);
            bool same = true;
            for (unsigned i = 0; i < SETTINGS_WORDS; i++) {
                if (stored[i] != words[i]) {
                    same = false;
                }
            }
            bool ok = same || settings_store_write(words);
            settings_store_read(stored);
            (void)settings_decode(stored, &saved);
            usb_hid_set_keys(saved.keys);
            if (has_cmd && cmd == CAL_CMD_SAVE) {
                result = ok ? CAL_RESULT_OK : CAL_RESULT_FLASH;
                unsaved = !ok;
            }
            if (has_cmd && (cmd == CAL_CMD_KEY || cmd == CAL_CMD_REVERT) && !ok) {
                result = CAL_RESULT_FLASH; /* nothing saved: the wheel keeps what the page holds */
            }
        }
        if (has_cmd && cmd == CAL_CMD_REVERT) {
            (void)paddles_request_cal(saved.has_cal ? &saved.cal : NULL);
        }
        if (has_cmd) {
            usb_hid_cal_done(result, saved.has_cal, unsaved);
        }

        if (inputs_plugin_setting() && inputs_ms() - usb_hid_cal_read_ms() > PLUGIN_TIMEOUT_MS) {
            inputs_set_plugin_setting(false);
        }
        leds_show_gauge(inputs_setting() ? (int16_t)inputs_bite() : -1);
        leds_poll();
    }
}
