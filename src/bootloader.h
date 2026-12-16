#ifndef BOOTLOADER_H
#define BOOTLOADER_H

/* Living with the Simagic USB bootloader (GT4BOOT, 0x08000000-0x08005000), which stays in the wheel. It jumps
   to our firmware at 0x08008000 when the magic word 0x12345678 is at 0x08007820 (flag page 0x08007800).
   With settings_store.c, the only code that writes flash: pinned by the barrier (tools/check.sh) and called
   only from main.c. */

/* Call first in main. The bootloader jumps here with interrupts masked (PRIMASK) and its own setup: this sets
   our vector table, stops SysTick, disables and clears every interrupt, then unmasks interrupts. The USB
   peripheral it leaves running is reset by usb_hid_disconnect. */
void bootloader_start_app(void);

/* Writes the magic word if it is missing, as the original firmware does; without it the wheel would stay in
   GT4BOOT at the next power-up. Call only once the PC has configured USB: a firmware that crashes earlier is
   never started again, so the wheel stays in GT4BOOT and can be updated. */
void bootloader_confirm(void);

/* PC command 80 0C 54: erases the flag page and resets. The bootloader no longer finds the magic word and
   stays in GT4BOOT, ready for an update (our SimHub plugin, or SimPro to put the Simagic firmware back).
   Does not return. */
void bootloader_enter(void) __attribute__((noreturn));

#endif
