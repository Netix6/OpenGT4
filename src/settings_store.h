#ifndef SETTINGS_STORE_H
#define SETTINGS_STORE_H

/* Settings page: the last flash page, 0x0807F800 (2 KB). Stored colors area: the 8 pages just below,
   0x0807B800-0x0807F7FF (16 KB). Neither the Simagic bootloader (it erases only 0x08008000-0x0801E7FF), the
   Simagic firmware (its settings page is 0x0801E800) nor make flash (only the .elf sectors) touch them. This
   half of the flash is rated for 100,000 erases (datasheet, table 4-22). With bootloader.c, the only code
   that writes flash: pinned by the barrier (tools/check.sh) and called only from main.c. Format:
   settings_logic.h. */

#include <stdbool.h>
#include <stdint.h>

/* Words read and written: SETTINGS_WORDS of settings_logic.h, checked in main.c. No other src/ header here,
   so the meaning of this file depends only on itself and the library. */
#define SETTINGS_STORE_WORDS 26u

/* Copies the first SETTINGS_STORE_WORDS words of the page. */
void settings_store_read(uint32_t words[SETTINGS_STORE_WORDS]);

/* Erases the page, writes the SETTINGS_STORE_WORDS words and reads them back. True if they match. Stalls the
   core during the erase (2 ms typical, 100 ms max). Main loop only, never from an interrupt. */
bool settings_store_write(const uint32_t words[SETTINGS_STORE_WORDS]);

/* Size of the stored colors area, in words. */
#define SETTINGS_STORE_COLORS_WORDS 4096u

/* Copies count words of the colors area from word first. Does nothing if first + count goes past
   SETTINGS_STORE_COLORS_WORDS. */
void settings_store_colors_read(uint32_t first, uint32_t *words, uint32_t count);

/* Erases the 8 colors pages, writes the first count words (0: erase only) and reads them back. True if they
   match. False, with nothing erased, if count exceeds SETTINGS_STORE_COLORS_WORDS. Stalls the core during the
   erases (16 ms typical, 800 ms max) and the writes (about 50 us per word). Main loop only. */
bool settings_store_colors_write(const uint32_t *words, uint32_t count);

#endif
