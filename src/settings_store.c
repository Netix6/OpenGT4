/* See settings_store.h. Allowed flash writes, here and in bootloader.c only: erase page 0x0807F800 and write
   its first SETTINGS_STORE_WORDS words; erase the 8 pages 0x0807B800-0x0807F7FF and write at most
   SETTINGS_STORE_COLORS_WORDS words there. No other address, never the option bytes. Flash registers are
   written directly, as in bootloader.c. The barrier (tools/check.sh) pins this file's compiled code too. */

#include "settings_store.h"

#include "n32g45x.h"

static void flash_wait(void)
{
    while ((FLASH->STS & FLASH_STS_BUSY) != 0u) {
    }
}

/* As in bootloader.c: unlock, clear the flags, drop leftover write modes. Returns false, flash locked again,
   if it stays locked or an option byte mode is active. */
static bool flash_ready(void)
{
    flash_wait();
    if ((FLASH->CTRL & FLASH_CTRL_LOCK) != 0u) {
        FLASH->KEY = 0x45670123u;
        FLASH->KEY = 0xCDEF89ABu;
    }
    FLASH->STS = FLASH_STS_PGERR | FLASH_STS_PVERR | FLASH_STS_WRPERR | FLASH_STS_EOP | FLASH_STS_EVERR;
    FLASH->CTRL &= ~(uint32_t)(FLASH_CTRL_PG | FLASH_CTRL_PER | FLASH_CTRL_MER);
    if ((FLASH->CTRL & (FLASH_CTRL_LOCK | FLASH_CTRL_OPTPG | FLASH_CTRL_OPTER | FLASH_CTRL_OPTWRE)) != 0u) {
        FLASH->CTRL |= FLASH_CTRL_LOCK;
        return false;
    }
    return true;
}

void settings_store_read(uint32_t words[SETTINGS_STORE_WORDS])
{
    const volatile uint32_t *page = (const volatile uint32_t *)0x0807F800u;
    for (unsigned i = 0; i < SETTINGS_STORE_WORDS; i++) {
        words[i] = page[i];
    }
}

/* One word, like FLASH_ProgramWord, plus __DSB(): the store must reach the flash before BUSY is read, or PG
   can be cleared too early and the word is lost (seen with a ST-Link: some words stayed 0xFFFFFFFF). PG is
   set only for one word, so an interrupt never finds the flash ready to program. A word still erased is
   written again, 3 tries at most; a partly written word fails (it needs an erase). */
static bool program_word(volatile uint32_t *addr, uint32_t value)
{
    for (unsigned attempt = 0; attempt < 3u; attempt++) {
        flash_wait();
        FLASH->STS = FLASH_STS_PGERR | FLASH_STS_PVERR | FLASH_STS_WRPERR | FLASH_STS_EOP | FLASH_STS_EVERR;
        FLASH->CTRL |= FLASH_CTRL_PG;
        *addr = value;
        __DSB();
        flash_wait();
        FLASH->CTRL &= ~(uint32_t)FLASH_CTRL_PG;
        if (*addr == value) {
            return true;
        }
        if (*addr != 0xFFFFFFFFu) {
            return false;
        }
    }
    return false;
}

bool settings_store_write(const uint32_t words[SETTINGS_STORE_WORDS])
{
    if (!flash_ready()) {
        return false;
    }
    FLASH->CTRL |= FLASH_CTRL_PER;
    FLASH->ADD = 0x0807F800u;
    FLASH->CTRL |= FLASH_CTRL_START;
    flash_wait();
    FLASH->CTRL &= ~(uint32_t)FLASH_CTRL_PER;

    volatile uint32_t *page = (volatile uint32_t *)0x0807F800u;
    bool same = true;
    for (unsigned i = 0; i < SETTINGS_STORE_WORDS && same; i++) {
        same = program_word(&page[i], words[i]);
    }
    FLASH->CTRL |= FLASH_CTRL_LOCK;

    for (unsigned i = 0; i < SETTINGS_STORE_WORDS; i++) {
        if (page[i] != words[i]) {
            same = false;
        }
    }
    return same;
}

void settings_store_colors_read(uint32_t first, uint32_t *words, uint32_t count)
{
    if (first > SETTINGS_STORE_COLORS_WORDS || count > SETTINGS_STORE_COLORS_WORDS - first) {
        return;
    }
    const volatile uint32_t *area = (const volatile uint32_t *)0x0807B800u;
    for (uint32_t i = 0; i < count; i++) {
        words[i] = area[first + i];
    }
}

bool settings_store_colors_write(const uint32_t *words, uint32_t count)
{
    if (count > SETTINGS_STORE_COLORS_WORDS || !flash_ready()) {
        return false;
    }
    for (uint32_t page = 0x0807B800u; page < 0x0807F800u; page += 0x800u) {
        FLASH->CTRL |= FLASH_CTRL_PER;
        FLASH->ADD = page;
        FLASH->CTRL |= FLASH_CTRL_START;
        flash_wait();
        FLASH->CTRL &= ~(uint32_t)FLASH_CTRL_PER;
    }

    volatile uint32_t *area = (volatile uint32_t *)0x0807B800u;
    bool same = true;
    for (uint32_t i = 0; i < count && same; i++) {
        same = program_word(&area[i], words[i]);
    }
    FLASH->CTRL |= FLASH_CTRL_LOCK;

    for (uint32_t i = 0; i < count; i++) {
        if (area[i] != words[i]) {
            same = false;
        }
    }
    return same;
}
