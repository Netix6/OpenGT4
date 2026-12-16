#ifndef BOOTLOADER_LOGIC_H
#define BOOTLOADER_LOGIC_H

/* Pure logic for the switch to the Simagic USB bootloader (GT4BOOT), tested on the PC.
   The PC sends feature report BOOTLOADER_REPORT_ID (BOOTLOADER_REPORT_SIZE bytes,
   ID included) as to the original firmware: 80 0C 54, then bytes the original ignores (SimPro sends
   80 0C 54 02 00...). */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define BOOTLOADER_REPORT_ID   0x80u
#define BOOTLOADER_REPORT_SIZE 11u

/* True if the report starts with 80 0C 54; the rest is ignored, as the original does. False below 3 bytes. */
bool bootloader_is_request(const uint8_t *report, size_t len);

#endif
