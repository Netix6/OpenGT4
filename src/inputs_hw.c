/* Button pins. The logic (debounce, encoders, center rule, button numbers) is in inputs_logic.c and the dual
   clutch in clutch_logic.c, both tested on the PC. Pinout, read from the original firmware:
     PA0-PA7  direct buttons, active low
     PB0      74HC165 SH/LD (output)     PB1  CLK (output)     PB5  QH (input)
     encoders PC10/PC9, PC12/PC13, PC7/PB6, PC8/PC11 ("first" / "second")
     rear switch PA8 (SET), PD2 (Mode 1), PA9 (Mode 2), active low
   PA13/PA14 (SWD) are never touched. */

#include "inputs_hw.h"

#include "clutch_logic.h"
#include "inputs_logic.h"
#include "n32g45x.h"
#include "paddles_hw.h"

#define SAMPLE_HZ (1000000u / ENC_TICK_US) /* encoders: 10 kHz */
#define TICKS_PER_SCAN                                                                                       \
    (SAMPLE_HZ / 1000u) /* buttons and paddles: every 1 ms (DEBOUNCE_LOCK_MS counts these) */

static encoder_t s_enc[4];
static debounce_t s_debounce;
static sw7_filter_t s_sw_left;
static sw7_filter_t s_sw_joy;
static uint8_t s_enc_out[4];
static volatile uint32_t s_buttons;
static volatile uint32_t s_ms;

/* Dual clutch state (SysTick only), and what USB and the main loop read from it. */
static clutch_t s_clutch;
static volatile uint16_t s_axis_y;
static volatile uint8_t s_bite;
static volatile uint8_t s_switch;
static volatile bool s_setting;
/* Written by the main loop, read by SysTick. s_bite_request: bite point sent by the plugin, or -1. */
static volatile bool s_plugin_setting;
static volatile int16_t s_bite_request = -1;
/* Written by SysTick, read by the main loop: bite point to save. */
static volatile bool s_save_pending;
static volatile uint8_t s_save_bite;

/* A few hundred ns: plenty for a 74HC165 at 3.3 V. */
static void hc165_delay(void)
{
    for (volatile uint32_t i = 0; i < 10u; i++) {
    }
}

/* As the original: load with SH/LD low, then shift 16 bits, the first one into bit 15. */
static uint16_t hc165_read(void)
{
    uint16_t raw = 0;

    GPIO_ResetBits(GPIOB, GPIO_PIN_0);
    hc165_delay();
    GPIO_SetBits(GPIOB, GPIO_PIN_0);
    hc165_delay();
    for (unsigned i = 0; i < 16u; i++) {
        GPIO_ResetBits(GPIOB, GPIO_PIN_1);
        hc165_delay();
        raw = (uint16_t)((raw << 1) | GPIO_ReadInputDataBit(GPIOB, GPIO_PIN_5));
        GPIO_SetBits(GPIOB, GPIO_PIN_1);
        hc165_delay();
    }
    GPIO_ResetBits(GPIOB, GPIO_PIN_0);
    return raw;
}

static void scan_buttons(void)
{
    uint16_t pa = GPIO_ReadInputData(GPIOA);
    uint8_t direct = (uint8_t)~pa; /* PA0-PA7, active low */
    switch_pos_t pos = switch_decode((pa & GPIO_PIN_8) == 0u, (pa & GPIO_PIN_9) == 0u,
                                     GPIO_ReadInputDataBit(GPIOD, GPIO_PIN_2) == Bit_RESET);
    uint8_t left, joy;
    hc165_split(hc165_read(), &left, &joy);

    uint32_t raw = (uint32_t)direct | ((uint32_t)left << 8) | ((uint32_t)joy << 16);
    uint32_t stable = debounce_step(&s_debounce, raw);

    uint8_t sw_left = sw7_filter_step(&s_sw_left, (uint8_t)(stable >> 8));
    uint8_t sw_joy = sw7_filter_step(&s_sw_joy, (uint8_t)(stable >> 16));
    paddles_scan();
    uint32_t buttons = buttons_report((uint8_t)stable, s_enc_out, sw_left, sw_joy) | paddles_buttons();

    int16_t request = s_bite_request;
    if (request >= 0) {
        (void)clutch_set_bite(&s_clutch, (uint8_t)request);
        s_bite_request = -1;
    }
    bool save;
    s_buttons = clutch_step(&s_clutch, pos, s_plugin_setting, buttons, &save);
    if (save) {
        s_save_bite = s_clutch.bite;
        s_save_pending = true;
    }
    s_axis_y = clutch_combine(paddles_axis_z(), paddles_axis_rx(), s_clutch.bite);
    s_bite = s_clutch.bite;
    s_switch = (uint8_t)s_clutch.pos;
    s_setting = s_clutch.setting;
}

void SysTick_Handler(void);
void SysTick_Handler(void)
{
    static unsigned ticks;

    uint16_t pb = GPIO_ReadInputData(GPIOB);
    uint16_t pc = GPIO_ReadInputData(GPIOC);
    s_enc_out[0] = encoder_step(&s_enc[0], pc & GPIO_PIN_10, pc & GPIO_PIN_9);
    s_enc_out[1] = encoder_step(&s_enc[1], pc & GPIO_PIN_12, pc & GPIO_PIN_13);
    s_enc_out[2] = encoder_step(&s_enc[2], pc & GPIO_PIN_7, pb & GPIO_PIN_6);
    s_enc_out[3] = encoder_step(&s_enc[3], pc & GPIO_PIN_8, pc & GPIO_PIN_11);

    if (++ticks >= TICKS_PER_SCAN) {
        ticks = 0;
        s_ms++;
        scan_buttons();
    }
}

uint32_t inputs_buttons(void)
{
    return s_buttons;
}

uint32_t inputs_ms(void)
{
    return s_ms;
}

uint16_t inputs_axis_y(void)
{
    return s_axis_y;
}

uint8_t inputs_bite(void)
{
    return s_bite;
}

uint8_t inputs_switch(void)
{
    return s_switch;
}

bool inputs_setting(void)
{
    return s_setting;
}

bool inputs_plugin_setting(void)
{
    return s_plugin_setting;
}

void inputs_set_plugin_setting(bool on)
{
    s_plugin_setting = on;
}

void inputs_request_bite(uint8_t bite)
{
    s_bite_request = (int16_t)bite;
}

bool inputs_take_bite_save(uint8_t *bite)
{
    if (!s_save_pending) {
        return false;
    }
    *bite = s_save_bite;
    s_save_pending = false;
    return true;
}

void inputs_start(uint8_t bite)
{
    clutch_init(&s_clutch, bite);
    s_bite = s_clutch.bite;

    /* Rotary encoders: one full cycle per detent. Funky wheels: half a cycle per detent. */
    encoder_init(&s_enc[0], false);
    encoder_init(&s_enc[1], false);
    encoder_init(&s_enc[2], true);
    encoder_init(&s_enc[3], true);
    debounce_init(&s_debounce);
    sw7_filter_init(&s_sw_left, SW7_RULE);
    sw7_filter_init(&s_sw_joy, JOY_RULE);

    RCC_EnableAPB2PeriphClk(RCC_APB2_PERIPH_GPIOA | RCC_APB2_PERIPH_GPIOB | RCC_APB2_PERIPH_GPIOC
                                | RCC_APB2_PERIPH_GPIOD,
                            ENABLE);

    /* Every pin setup is a complete block written the same way: the barrier accepts only
       this form. */

    /* Direct buttons PA0-PA7: inputs with internal pull-up. */
    GPIO_InitType buttons_pa;
    GPIO_InitStruct(&buttons_pa);
    buttons_pa.Pin =
        GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_2 | GPIO_PIN_3 | GPIO_PIN_4 | GPIO_PIN_5 | GPIO_PIN_6 | GPIO_PIN_7;
    buttons_pa.GPIO_Speed = GPIO_Speed_2MHz;
    buttons_pa.GPIO_Mode = GPIO_Mode_IPU;
    GPIO_InitPeripheral(GPIOA, &buttons_pa);

    /* Rear switch (SET, Mode 1, Mode 2): PA8, PA9 and PD2, inputs with pull-up as in the original. */
    GPIO_InitType switch_pa;
    GPIO_InitStruct(&switch_pa);
    switch_pa.Pin = GPIO_PIN_8 | GPIO_PIN_9;
    switch_pa.GPIO_Speed = GPIO_Speed_2MHz;
    switch_pa.GPIO_Mode = GPIO_Mode_IPU;
    GPIO_InitPeripheral(GPIOA, &switch_pa);

    GPIO_InitType switch_pd;
    GPIO_InitStruct(&switch_pd);
    switch_pd.Pin = GPIO_PIN_2;
    switch_pd.GPIO_Speed = GPIO_Speed_2MHz;
    switch_pd.GPIO_Mode = GPIO_Mode_IPU;
    GPIO_InitPeripheral(GPIOD, &switch_pd);

    /* 74HC165 QH (PB5) and one encoder pin (PB6). */
    GPIO_InitType inputs_pb;
    GPIO_InitStruct(&inputs_pb);
    inputs_pb.Pin = GPIO_PIN_5 | GPIO_PIN_6;
    inputs_pb.GPIO_Speed = GPIO_Speed_2MHz;
    inputs_pb.GPIO_Mode = GPIO_Mode_IPU;
    GPIO_InitPeripheral(GPIOB, &inputs_pb);

    /* Encoders PC7-PC13. */
    GPIO_InitType encoders_pc;
    GPIO_InitStruct(&encoders_pc);
    encoders_pc.Pin =
        GPIO_PIN_7 | GPIO_PIN_8 | GPIO_PIN_9 | GPIO_PIN_10 | GPIO_PIN_11 | GPIO_PIN_12 | GPIO_PIN_13;
    encoders_pc.GPIO_Speed = GPIO_Speed_2MHz;
    encoders_pc.GPIO_Mode = GPIO_Mode_IPU;
    GPIO_InitPeripheral(GPIOC, &encoders_pc);

    /* SH/LD and CLK low before switching to output: no glitch at startup. */
    GPIO_ResetBits(GPIOB, GPIO_PIN_0 | GPIO_PIN_1);
    GPIO_InitType hc165_pb;
    GPIO_InitStruct(&hc165_pb);
    hc165_pb.Pin = GPIO_PIN_0 | GPIO_PIN_1;
    hc165_pb.GPIO_Speed = GPIO_Speed_2MHz;
    hc165_pb.GPIO_Mode = GPIO_Mode_Out_PP;
    GPIO_InitPeripheral(GPIOB, &hc165_pb);

    /* Encoders start from their actual pin levels (the pull-ups settled while the other pins were set up). */
    uint16_t pb = GPIO_ReadInputData(GPIOB);
    uint16_t pc = GPIO_ReadInputData(GPIOC);
    encoder_preset(&s_enc[0], pc & GPIO_PIN_10, pc & GPIO_PIN_9);
    encoder_preset(&s_enc[1], pc & GPIO_PIN_12, pc & GPIO_PIN_13);
    encoder_preset(&s_enc[2], pc & GPIO_PIN_7, pb & GPIO_PIN_6);
    encoder_preset(&s_enc[3], pc & GPIO_PIN_8, pc & GPIO_PIN_11);

    /* Lower priority than USB (1): a report never waits for the button scan. */
    SysTick_Config(SystemCoreClock / SAMPLE_HZ);
    NVIC_SetPriority(SysTick_IRQn, 2);
}
