#include "bootloader_logic.h"

bool bootloader_is_request(const uint8_t *report, size_t len)
{
    return len >= 3u && report[0] == BOOTLOADER_REPORT_ID && report[1] == 0x0Cu && report[2] == 0x54u;
}
