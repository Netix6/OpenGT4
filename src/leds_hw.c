/* Button LEDs: IS31FL3236A over software I2C. Frame content is in leds_logic.c, tested on the PC; this file
   only drives the pins and the I2C protocol. Pinout, from the original firmware:
     PC4 = SCL (output)    PC5 = SDA (output, input while reading ACK)    PC6 = SDB (output)
   As the original, SCL, SDA and SDB are push-pull and SDA is released only for the ACK (the chip is write
   only). Unlike it, a NACK stops the transfer, SDA is released right after bit 8 instead of being driven high
   against the ACK, and PC5's pull-up is on during the ACK so a NACK reads 1 even without a board pull-up.
   About 90 kHz (the chip allows 400 kHz). */

#include "leds_hw.h"

#include <stdbool.h>

#include "n32g45x.h"

volatile uint8_t g_led_rgb[LED_COUNT][3];

#define HALF_US         5u    /* half clock period: SCL high for 5 us (0.7 us min) */
#define HOLD_US         1u    /* after SCL low, before changing SDA (SCL low 6 us in all, 1.3 us min) */
#define SEND_TRIES      3u    /* tries per frame before giving up on the LEDs */
#define IDLE_WAITS      200u  /* wait when nothing changes: 200 x 5 us = 1 ms */
#define REFRESH_PERIODS 1000u /* resend setup and PWM even unchanged: every 1000 waits, about 1 s */

static bool s_ok;
static uint8_t s_sent[LED_CHANNELS];
static unsigned s_idle;
static volatile int16_t s_gauge = -1; /* bite point shown as a gauge, or -1 (the table) */

/* Waits at least us microseconds (must stay under the 100 us SysTick period), reading the SysTick counter
   without changing it. An interrupt can only make it longer. If SysTick were stopped, the loop bound still
   gives the wait (one turn takes at least one cycle) and returns. */
static void delay_us(uint32_t us)
{
    uint32_t cycles = us * (SystemCoreClock / 1000000u);
    uint32_t load = SysTick->LOAD + 1u;
    uint32_t start = SysTick->VAL;
    for (uint32_t guard = 0; guard < cycles; guard++) {
        uint32_t now = SysTick->VAL;
        if (leds_elapsed(start, now, load) >= cycles) {
            return;
        }
    }
}

static void sda_output(void)
{
    GPIO_InitType init;
    GPIO_InitStruct(&init);
    init.Pin = GPIO_PIN_5;
    init.GPIO_Speed = GPIO_Speed_2MHz;
    init.GPIO_Mode = GPIO_Mode_Out_PP;
    GPIO_InitPeripheral(GPIOC, &init);
}

/* Releases SDA without driving it, then turns the internal pull-up on. Two steps because GPIO_InitPeripheral
   writes the pull-up bit (output high) before the mode, which would drive SDA high for a few cycles while
   still an output. */
static void sda_release(void)
{
    GPIO_InitType init;
    GPIO_InitStruct(&init);
    init.Pin = GPIO_PIN_5;
    init.GPIO_Speed = GPIO_Speed_2MHz;
    init.GPIO_Mode = GPIO_Mode_IN_FLOATING;
    GPIO_InitPeripheral(GPIOC, &init);
}

static void sda_pullup(void)
{
    GPIO_InitType init;
    GPIO_InitStruct(&init);
    init.Pin = GPIO_PIN_5;
    init.GPIO_Speed = GPIO_Speed_2MHz;
    init.GPIO_Mode = GPIO_Mode_IPU;
    GPIO_InitPeripheral(GPIOC, &init);
}

/* START: SDA falls while SCL is high. Starts from an idle bus. */
static void bus_start(void)
{
    GPIO_SetBits(GPIOC, GPIO_PIN_5);
    GPIO_SetBits(GPIOC, GPIO_PIN_4);
    delay_us(HALF_US);
    GPIO_ResetBits(GPIOC, GPIO_PIN_5);
    delay_us(HALF_US);
    GPIO_ResetBits(GPIOC, GPIO_PIN_4);
    delay_us(HOLD_US);
}

/* STOP: SDA rises while SCL is high. Leaves the bus idle. */
static void bus_stop(void)
{
    GPIO_ResetBits(GPIOC, GPIO_PIN_5);
    delay_us(HALF_US);
    GPIO_SetBits(GPIOC, GPIO_PIN_4);
    delay_us(HALF_US);
    GPIO_SetBits(GPIOC, GPIO_PIN_5);
    delay_us(HALF_US); /* bus free time between STOP and START: 1.3 us min */
}

/* One byte, MSB first, then the chip's ACK. True if it answered (SDA low). */
static bool bus_write(uint8_t byte)
{
    for (unsigned i = 0; i < 8u; i++) {
        if ((byte & 0x80u) != 0u) {
            GPIO_SetBits(GPIOC, GPIO_PIN_5);
        } else {
            GPIO_ResetBits(GPIOC, GPIO_PIN_5);
        }
        byte = (uint8_t)(byte << 1);
        delay_us(HALF_US);
        GPIO_SetBits(GPIOC, GPIO_PIN_4);
        delay_us(HALF_US);
        GPIO_ResetBits(GPIOC, GPIO_PIN_4);
        if (i < 7u) {
            delay_us(HOLD_US);
        }
    }

    /* The chip pulls SDA low right after bit 8: release SDA at once, with no driven edge near the SCL fall
       (the mode change itself takes a few hundred ns). */
    sda_release();
    sda_pullup();
    delay_us(HALF_US);
    GPIO_SetBits(GPIOC, GPIO_PIN_4);
    delay_us(HALF_US);
    bool ack = GPIO_ReadInputDataBit(GPIOC, GPIO_PIN_5) == (uint8_t)Bit_RESET;
    GPIO_ResetBits(GPIOC, GPIO_PIN_4);
    delay_us(HOLD_US);
    /* Take SDA back low: SCL is low, so the chip reads nothing; it is pulling low too or has let go. */
    GPIO_ResetBits(GPIOC, GPIO_PIN_5);
    sda_output();
    return ack;
}

/* Address, register, data, with a STOP in every case. True if every byte got its ACK. */
static bool send_frame(const led_frame_t *f)
{
    bus_start();
    bool ok = bus_write(IS31_ADDR_WRITE) && bus_write(f->reg);
    for (unsigned i = 0; ok && i < f->len && i < LED_CHANNELS; i++) {
        ok = bus_write(f->data[i]);
    }
    bus_stop();
    return ok;
}

static bool send(const led_frame_t *f)
{
    for (unsigned t = 0; t < SEND_TRIES; t++) {
        if (send_frame(f)) {
            return true;
        }
    }
    return false;
}

/* The chip does not answer: SDB low (hardware shutdown, LEDs off), and stop sending. */
static void leds_stop(void)
{
    GPIO_ResetBits(GPIOC, GPIO_PIN_6);
    s_ok = false;
}

static void wait_ms(unsigned ms)
{
    for (unsigned i = 0; i < ms * IDLE_WAITS; i++) {
        delay_us(HALF_US);
    }
}

void leds_start(void)
{
    leds_default(g_led_rgb);

    RCC_EnableAPB2PeriphClk(RCC_APB2_PERIPH_GPIOC, ENABLE);

    /* Idle bus (SCL, SDA high) and SDB low before the pins become outputs: no glitch, chip held in shutdown.
     */
    GPIO_SetBits(GPIOC, GPIO_PIN_4 | GPIO_PIN_5);
    GPIO_ResetBits(GPIOC, GPIO_PIN_6);
    GPIO_InitType init;
    GPIO_InitStruct(&init);
    init.Pin = GPIO_PIN_4 | GPIO_PIN_6;
    init.GPIO_Speed = GPIO_Speed_2MHz;
    init.GPIO_Mode = GPIO_Mode_Out_PP;
    GPIO_InitPeripheral(GPIOC, &init);
    sda_output();

    /* SDB rising edge: resets the chip's I2C (useful if a reflash cut a frame) and leaves shutdown. */
    wait_ms(1u);
    GPIO_SetBits(GPIOC, GPIO_PIN_6);
    wait_ms(1u);

    s_ok = true;
    for (unsigned i = 0; i < LED_INIT_FRAMES; i++) {
        led_frame_t f;
        leds_init_frame(i, &f);
        if (!send(&f)) {
            leds_stop();
            return;
        }
    }
    /* s_sent is all 0 and the table is not: the first leds_poll sends the PWM. */
}

void leds_show_gauge(int16_t percent)
{
    s_gauge = percent;
}

void leds_shown(volatile uint8_t rgb[LED_COUNT][3])
{
    int16_t gauge = s_gauge;
    if (gauge >= 0) {
        leds_gauge((uint8_t)gauge, rgb);
        return;
    }
    for (unsigned n = 0; n < LED_COUNT; n++) {
        rgb[n][LED_R] = g_led_rgb[n][LED_R];
        rgb[n][LED_G] = g_led_rgb[n][LED_G];
        rgb[n][LED_B] = g_led_rgb[n][LED_B];
    }
}

void leds_poll(void)
{
    if (!s_ok) {
        return;
    }

    led_frame_t pwm;
    volatile uint8_t rgb[LED_COUNT][3];
    leds_shown(rgb);
    leds_pwm_frame(rgb, &pwm);
    bool changed = false;
    for (unsigned k = 0; k < LED_CHANNELS; k++) {
        if (pwm.data[k] != s_sent[k]) {
            changed = true;
        }
    }

    if (!changed && s_idle < REFRESH_PERIODS) {
        wait_ms(1u);
        s_idle++;
        return;
    }

    /* Periodic resend includes the setup too, in case the chip fell back to its defaults (power glitch, noise
       on SDB). No reset, so no flicker. */
    if (s_idle >= REFRESH_PERIODS) {
        for (unsigned i = 0; i < LED_KEEPALIVE_FRAMES; i++) {
            led_frame_t f;
            leds_keepalive_frame(i, &f);
            if (!send(&f)) {
                leds_stop();
                return;
            }
        }
    }

    led_frame_t update;
    leds_update_frame(&update);
    if (!send(&pwm) || !send(&update)) {
        leds_stop();
        return;
    }
    for (unsigned k = 0; k < LED_CHANNELS; k++) {
        s_sent[k] = pwm.data[k];
    }
    s_idle = 0;
}
