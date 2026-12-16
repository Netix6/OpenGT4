/* Paddle reading on the wheel: ADC1 and DMA1. */
#ifndef PADDLES_HW_H
#define PADDLES_HW_H

#include <stdbool.h>
#include <stdint.h>

#include "paddles_logic.h"

/* Sets PC0-PC3 as analog inputs and runs ADC1 continuously, copied to memory by DMA. Needs the core at 144
   MHz and the crystal running. Call before inputs_start, which calls paddles_scan. saved: calibration stored
   in the wheel, or NULL (automatic calibration). */
void paddles_start(const paddles_cal_t *saved);

/* Every 1 ms: averages the latest samples, then updates axes and buttons. Does nothing if the ADC failed. */
void paddles_scan(void);

/* Latest results: axes 0-4095, buttons 13/14 in the report mask (bit n = button n + 1). */
uint16_t paddles_axis_z(void);
uint16_t paddles_axis_rx(void);
uint32_t paddles_buttons(void);

/* Calibration from the plugin, main loop only. Applied by the next paddles_scan (waits for it, 1 ms at most);
   axes and buttons restart released. NULL: back to automatic calibration. False, nothing changed, if the
   calibration is invalid. */
bool paddles_request_cal(const paddles_cal_t *c);

/* For the plugin, read from the USB interrupt: latest ADC values of the 4 paddles (PADDLE_TOP_RIGHT order),
   and the calibration in use (true if it came from the plugin). */
void paddles_raw(uint16_t raw[PADDLE_COUNT]);
bool paddles_cal_in_use(paddles_cal_t *c);

#endif
