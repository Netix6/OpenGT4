/* Configuration the Nations USB driver expects (included by usb_type.h). */
#ifndef USB_CONF_H
#define USB_CONF_H

#include "n32g45x.h"

/* Endpoints: EP0 (control), EP1 (interrupt IN), EP2 (interrupt OUT). */
#define EP_NUM 3

/* Packet memory (PMA): buffer table (8 bytes per endpoint), then the buffers. */
#define BTABLE_ADDRESS 0x00
#define ENDP0_RXADDR   0x18
#define ENDP0_TXADDR   0x58
#define ENDP2_RXADDR   0x98 /* 64 bytes, up to 0xD7 */
#define ENDP1_TXADDR   0x100

/* USB interrupts: transfer done, bus reset, start of frame and suspend (the last two give the LEDs back when
   SimHub is gone). */
#define IMR_MSK (CTRL_CTRSM | CTRL_RSTM | CTRL_SOFM | CTRL_SUSPDM)

#endif
