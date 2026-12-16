/* Pure logic for the settings page format and the feature reports shared with the SimHub plugin, tested on
 * the PC. Flash writes are in settings_store.c (pinned by the barrier), USB in
 * usb_hid.c. */
#ifndef SETTINGS_LOGIC_H
#define SETTINGS_LOGIC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "clutch_logic.h"
#include "keys_logic.h"
#include "paddles_logic.h"

/* Settings page (last flash page, see settings_store.h). Version 3, SETTINGS_WORDS 32-bit words:
 * word 0 = SETTINGS_MAGIC, word 1 = SETTINGS_VERSION, words 2-7 = the 12 paddle calibration values (two per
 * word, first in the low half; 0 without calibration), word 8 = bite point (bits 0-7, in %) and
 * SETTINGS_HAS_CAL (bit 8), words 9-24 = the Mode 1 keys (keys_logic.h, two per word, first in the low half),
 * word 25 = CRC-32 of words 0-24.
 * Versions 2 (no keys, CRC-32 in word 9) and 1 (no bite point, CRC-32 in word 8) are still read; what they
 * lack takes its default. An erased, damaged, unknown or out-of-range page is ignored: automatic calibration,
 * default bite point, no keys. */
#define SETTINGS_MAGIC      0x3454474Fu /* "OGT4" in memory */
#define SETTINGS_VERSION    3u
#define SETTINGS_VERSION_V2 2u
#define SETTINGS_VERSION_V1 1u
#define SETTINGS_WORDS      26u
#define SETTINGS_HAS_CAL    0x100u

typedef struct {
    bool has_cal;              /* a paddle calibration is saved */
    paddles_cal_t cal;         /* only if has_cal */
    uint8_t bite;              /* bite point, 0 to CLUTCH_BITE_MAX */
    uint16_t keys[KEYS_COUNT]; /* Mode 1 keys, each valid (keys_valid) */
} settings_t;

/* Settings of an empty page: no calibration, bite point CLUTCH_BITE_DEFAULT, no keys. */
void settings_defaults(settings_t *s);

/* s must be valid: has_cal with a valid calibration (paddles_cal_valid), bite at most CLUTCH_BITE_MAX. */
void settings_encode(const settings_t *s, uint32_t words[SETTINGS_WORDS]);

/* True if the page holds intact, valid settings (version 3, 2 or 1) and fills *s. Otherwise false, *s set to
 * defaults. */
bool settings_decode(const uint32_t words[SETTINGS_WORDS], settings_t *s);

/* CRC-32 (reflected 0x04C11DB7, as in zip) over 32-bit words read low byte first. */
uint32_t settings_crc32(const uint32_t *words, size_t count);

/* Feature report 0x81: CAL_REPORT_SIZE bytes with the ID, 16-bit values low byte first.
 * Written by the plugin (SET_REPORT): byte 1 = command, byte 2 = command number (picked by the plugin), byte
 * 3 = argument, bytes 4-5 = key (CAL_CMD_KEY), bytes 10-33 = calibration (paddles_cal_to_words), rest
 * ignored. Read by the plugin (GET_REPORT): byte 1 = flags (CAL_FLAG_*), bytes 2-9 = raw ADC values of the 4
 * paddles (PADDLE_TOP_RIGHT order), bytes 10-33 = calibration in use, byte 34 = commands handled (mod 256),
 * byte 35 = result of the last answered command (CAL_RESULT_*), byte 36 = CAL_PROTOCOL, byte 37 = that
 * command's number, byte 38 = bite point in %, byte 39 = rear switch position (switch_pos_t), rest 0. The
 * plugin waits for its number to come back: refused and BUSY commands answer too. */
#define CAL_REPORT_ID   0x81u
#define CAL_REPORT_SIZE 40u
/* Protocol versions: 2 bite point and rear switch (bytes 3, 38, 39); 3 stored colors; 4 Mode 1 keys; 5 LED
 * colors (report 0x84); 6 pressed buttons in 0x84; 7 REVERT 1 forgets the saved calibration. */
#define CAL_PROTOCOL 7u

#define CAL_CMD_APPLY 1u /* apply now, without saving */
#define CAL_CMD_SAVE  2u /* apply and save to the settings page */
/* Byte 3 = 0: back to the saved calibration (automatic if none); 1: forget the saved calibration and go back
 * to automatic. */
#define CAL_CMD_REVERT  3u
#define CAL_CMD_SETTING 4u /* byte 3 = 1: plugin starts a bite point setting; 0: ends it */
#define CAL_CMD_BITE    5u /* byte 3 = bite point (at most CLUTCH_BITE_MAX), during a setting */
/* Byte 3 = 1: store what SimHub shows (4 to 24 s of recording, tracked by CAL_FLAG_RECORDING; OK means
 * started; without a loop the last 12 s are kept). 0: forget the stored colors (soft white). */
#define CAL_CMD_COLORS 6u
/* Byte 3 = button (0 = button 1), bytes 4-5 = its Mode 1 key (keys_logic.h; 0: none), applied and saved. */
#define CAL_CMD_KEY 7u

#define CAL_FLAG_MANUAL    0x01u /* the calibration in use came from the plugin */
#define CAL_FLAG_SAVED     0x02u /* a valid calibration is saved in the page */
#define CAL_FLAG_UNSAVED   0x04u /* the calibration in use was tried (APPLY) and not saved */
#define CAL_FLAG_SETTING   0x08u /* bite point setting active (long press or plugin) */
#define CAL_FLAG_PLUGIN    0x10u /* setting started by the plugin */
#define CAL_FLAG_COLORS    0x20u /* stored colors are in flash */
#define CAL_FLAG_RECORDING 0x40u /* colors recording in progress */
#define CAL_FLAG_REC_FAIL                                                                                    \
    0x80u /* last recording kept nothing (SimHub went silent, or flash write failed)                         \
           */

#define CAL_RESULT_OK      0u
#define CAL_RESULT_REFUSED 1u /* invalid: nothing changed */
#define CAL_RESULT_FLASH   2u /* flash write failed (applied anyway) */
#define CAL_RESULT_BUSY    3u /* another command was in progress: nothing done, resend */
#define CAL_RESULT_SILENT  4u /* store colors: SimHub sends no colors, nothing done */

typedef enum {
    CAL_PARSE_IGNORED, /* not report 0x81 (ID or size): no answer */
    CAL_PARSE_REFUSED, /* unknown command or invalid value: answer CAL_RESULT_REFUSED */
    CAL_PARSE_OK,
} cal_parse_t;

/* Parses a received report. CAL_PARSE_OK: known command, with a valid calibration in c (APPLY, SAVE), 0 or 1
 * in arg (REVERT, SETTING, COLORS), a bite point up to CLUTCH_BITE_MAX in arg (BITE), or the button in arg
 * and a key it may take in key (KEY). seq is set for OK and REFUSED; cmd, c, arg and key only for OK. */
cal_parse_t cal_report_parse(const uint8_t *report, size_t len, uint8_t *cmd, paddles_cal_t *c, uint8_t *arg,
                             uint16_t *key, uint8_t *seq);

/* Report read by the plugin. raw: ADC values of the 4 paddles. */
void cal_report_build(uint8_t report[CAL_REPORT_SIZE], uint8_t flags, const uint16_t raw[PADDLE_COUNT],
                      const paddles_cal_t *c, uint8_t count, uint8_t result, uint8_t seq, uint8_t bite,
                      uint8_t switch_pos);

/* Key feature reports, read by the plugin: KEYS_REPORT_ID_LOW for buttons 1-16, KEYS_REPORT_ID_HIGH for
 * 17-32. KEYS_REPORT_SIZE bytes with the ID: bytes 1-2 = first button's key (low byte first), and so on. Two
 * 33-byte reports rather than one of 65, so the largest feature report stays 0x81 (40 bytes), the size
 * Windows may pad bootloader report 0x80 to. */
#define KEYS_REPORT_ID_LOW  0x82u
#define KEYS_REPORT_ID_HIGH 0x83u
#define KEYS_PER_REPORT     16u
#define KEYS_REPORT_SIZE    (1u + 2u * KEYS_PER_REPORT)

/* Fills report id (KEYS_REPORT_ID_LOW or _HIGH) with its 16 keys. */
void keys_report_build(uint8_t report[KEYS_REPORT_SIZE], uint8_t id, const uint16_t keys[KEYS_COUNT]);

#endif
