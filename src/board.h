#ifndef BOARD_H
#define BOARD_H

#include <stdbool.h>

/* PB7 as an output at 1: holds the CAN transceiver (VP230, Rs pin) in standby, since it shares the USB data
   lines. The original firmware does the same in USB mode. */
void board_init_pb7(void);

/* True if the core runs from the PLL (8 MHz crystal x 18 = 144 MHz). False if the crystal did not start and
   SystemInit stayed on the internal oscillator. */
bool board_clock_on_pll(void);

/* USB clock = PLL / 3 = 48 MHz, then the USB peripheral clock. The USB interrupt is enabled by
   usb_hid_start. */
void board_init_usb(void);

#endif
