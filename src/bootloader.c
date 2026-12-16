/* See bootloader.h. Allowed flash writes, and only these: erase the flag page 0x08007800, write the magic
   word 0x12345678 at 0x08007820. No other address, never the option bytes. The flash registers are written
   directly, with the unlock keys from Nations' n32g45x_flash.c, so the library FLASH_ functions stay out of
   the binary. The barrier (tools/check.sh) pins this file's compiled code, not only its text. */

#include "bootloader.h"

#include <stdbool.h>
#include <stdint.h>

#include "n32g45x.h"

/* Vector table from the Nations startup code, placed at 0x08008000 by ld/n32g455re.ld. */
extern const uint32_t g_pfnVectors[];

static void flash_wait(void)
{
    while ((FLASH->STS & FLASH_STS_BUSY) != 0u) {
    }
}

/* Unlocks the flash (keys only when locked: writing them again can fault), clears the error flags and drops
   any PG, PER or MER mode the bootloader left, with the flash idle. Returns false, flash locked again, if it
   stays locked or an option byte mode is active: then nothing is written. */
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

static void erase_flag_page(void)
{
    FLASH->CTRL |= FLASH_CTRL_PER;
    FLASH->ADD = 0x08007800u;
    FLASH->CTRL |= FLASH_CTRL_START;
    flash_wait();
    FLASH->CTRL &= ~(uint32_t)FLASH_CTRL_PER;
}

void bootloader_start_app(void)
{
    SCB->VTOR = (uint32_t)g_pfnVectors;
    SysTick->CTRL = 0u;
    SCB->ICSR = SCB_ICSR_PENDSTCLR_Msk | SCB_ICSR_PENDSVCLR_Msk;
    /* 8 words of 32 interrupts: every one the Cortex-M4 core supports. */
    for (unsigned i = 0; i < 8u; i++) {
        NVIC->ICER[i] = 0xFFFFFFFFu;
        NVIC->ICPR[i] = 0xFFFFFFFFu;
    }
    __enable_irq();
}

void bootloader_confirm(void)
{
    volatile uint32_t *magic = (volatile uint32_t *)0x08007820u;
    if (*magic == 0x12345678u || !flash_ready()) {
        return;
    }
    /* Same write as program_word in settings_store.c: __DSB() before reading BUSY, or the word can be lost,
       then read back, 3 tries at most. A damaged word (power cut, failed write) needs the page erased first.
     */
    for (unsigned attempt = 0; attempt < 3u && *magic != 0x12345678u; attempt++) {
        if (*magic != 0xFFFFFFFFu) {
            erase_flag_page();
        }
        FLASH->STS = FLASH_STS_PGERR | FLASH_STS_PVERR | FLASH_STS_WRPERR | FLASH_STS_EOP | FLASH_STS_EVERR;
        FLASH->CTRL |= FLASH_CTRL_PG;
        *magic = 0x12345678u;
        __DSB();
        flash_wait();
        FLASH->CTRL &= ~(uint32_t)FLASH_CTRL_PG;
    }
    FLASH->CTRL |= FLASH_CTRL_LOCK;
}

void bootloader_enter(void)
{
    if (flash_ready()) {
        erase_flag_page();
    }
    NVIC_SystemReset();
}
