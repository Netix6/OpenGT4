/* Pure logic for the SimHub link: parses LED packets of SimHub's standard HID protocol, scales the colors,
 * and gives the LEDs back when SimHub goes silent. Tested on the PC; USB receive is in
 * usb_hid.c. Format checked against SimHub 9.13.11 (BA63Driver.StandardHIDLedDriver). */
#ifndef SIMHUB_LOGIC_H
#define SIMHUB_LOGIC_H

#include <stdbool.h>
#include <stdint.h>

#include "leds_logic.h"

/* Packet: ID, first LED (0 = LED 1), LED count, flag, then R, G, B per LED, rest zero. 64 bytes with the ID
 * (size set in the SimHub device definition): 20 LEDs at most per packet. */
#define SIMHUB_REPORT_ID   0x68u
#define SIMHUB_REPORT_SIZE 64u
#define SIMHUB_HEADER_SIZE 4u

#define SIMHUB_FLAG_MORE       0u /* more packets follow for the same frame */
#define SIMHUB_FLAG_LAST       1u /* last packet: the frame is complete */
#define SIMHUB_FLAG_CONNECT    2u /* SimHub starts (optional, no LEDs) */
#define SIMHUB_FLAG_DISCONNECT 3u /* SimHub stops (optional, not guaranteed) */

/* SimHub resends every LED at least every 5 s, even unchanged: after 6 s without a packet it is gone. */
#define SIMHUB_TIMEOUT_MS 6000u

typedef struct {
    uint8_t pending[LED_COUNT][3]; /* frame being received, already scaled to 0-LED_PWM_MAX */
    bool active;                   /* SimHub drives the LEDs */
    uint32_t last_ms;              /* time of the last valid LED packet */
} simhub_t;

typedef enum {
    SIMHUB_NONE,    /* nothing to change */
    SIMHUB_SHOW,    /* show pending (simhub_copy) */
    SIMHUB_RELEASE, /* SimHub let go: restore the wheel's own colors */
} simhub_action_t;

void simhub_init(simhub_t *s);

/* SimHub color (0-255) scaled to 0-LED_PWM_MAX, rounded to nearest. */
uint8_t simhub_scale(uint8_t v);

/* One received packet of len bytes (may be shorter than SIMHUB_REPORT_SIZE). A malformed packet (too short,
 * other ID, unknown flag, more LEDs than data) changes nothing. LEDs past LED_COUNT are ignored. now_ms:
 * millisecond counter (may wrap). */
simhub_action_t simhub_packet(simhub_t *s, const uint8_t *pkt, uint32_t len, uint32_t now_ms);

/* Call regularly: SIMHUB_RELEASE if SimHub drove the LEDs and has been silent for over SIMHUB_TIMEOUT_MS. */
simhub_action_t simhub_tick(simhub_t *s, uint32_t now_ms);

/* SimHub can no longer reach the wheel (bus reset, suspend, unconfigured): SIMHUB_RELEASE if it drove the
 * LEDs. */
simhub_action_t simhub_release(simhub_t *s);

/* Copies the received frame into the LED table. */
void simhub_copy(const simhub_t *s, volatile uint8_t rgb[LED_COUNT][3]);

#endif
