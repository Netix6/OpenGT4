/* Paddle ADC and DMA. The logic (calibration, deadzones, thresholds) is in paddles_logic.c, tested on the PC.
   Analog Hall sensors:
     PC0 = top right (channel 6)      PC1 = bottom right (channel 7)
     PC2 = bottom left (channel 8)    PC3 = top left (channel 9)
   Settings from the original firmware: ADC clock = HCLK / 16 = 9 MHz, continuous conversion of the 4
   channels, 55.5 sampling cycles, circular copy by DMA1 channel 1. */

#include "paddles_hw.h"

#include <stddef.h>

#include "n32g45x.h"
#include "paddles_logic.h"

/* One channel: (55.5 + 12.5) cycles at 9 MHz = 7.6 us; 4 channels: 30 us. 32 rounds = about 1 ms of samples,
   averaged at each paddles_scan. */
#define ADC_ROUNDS 32u

/* Longest wait for ADC ready, calibration and the first DMA copy (about 0.1 s each at 144 MHz, only reached
   if something does not respond). */
#define ADC_WAIT_LOOPS 1000000u

static volatile uint16_t s_dma_buf[ADC_ROUNDS * PADDLE_COUNT];
static paddles_t s_paddles;
static bool s_adc_ok;
static volatile uint16_t s_axis_z;
static volatile uint16_t s_axis_rx;
static volatile uint32_t s_buttons;

/* Calibration handoff from the main loop (paddles_request_cal) to paddles_scan in the SysTick interrupt. The
   main loop writes s_req_* only while s_req_mode is REQ_NONE, and s_req_mode last; paddles_scan reads them
   only when it is not, and sets it back to REQ_NONE last. */
enum { REQ_NONE, REQ_CAL, REQ_AUTO };
static volatile uint8_t s_req_mode;
static volatile uint16_t s_req_words[PADDLE_CAL_WORDS];

/* Published at each paddles_scan for the plugin (read by the USB interrupt): raw values and the calibration
   in use. A read during an update may mix two states; harmless, the plugin reads again soon. */
static volatile uint16_t s_raw[PADDLE_COUNT];
static volatile uint16_t s_cur_words[PADDLE_CAL_WORDS];
static volatile bool s_cur_manual;

static void publish_cal(void)
{
    paddles_cal_t cur;
    bool manual;
    paddles_current_cal(&s_paddles, &cur, &manual);
    uint16_t w[PADDLE_CAL_WORDS];
    paddles_cal_to_words(&cur, w);
    for (unsigned i = 0; i < PADDLE_CAL_WORDS; i++) {
        s_cur_words[i] = w[i];
    }
    s_cur_manual = manual;
}

static bool adc_ready(void)
{
    for (uint32_t i = 0; i < ADC_WAIT_LOOPS; i++) {
        if (ADC_GetFlagStatusNew(ADC1, ADC_FLAG_RDY) != RESET) {
            return true;
        }
    }
    return false;
}

static bool adc_calibrated(void)
{
    ADC_StartCalibration(ADC1);
    /* The compiler removes the ~8 us delay inside ADC_StartCalibration (non-volatile loop), so it is redone
       here before polling the calibration bit. */
    for (volatile uint32_t i = 0; i < 0x500u; i++) {
    }
    for (uint32_t i = 0; i < ADC_WAIT_LOOPS; i++) {
        if (ADC_GetCalibrationStatus(ADC1) == RESET) {
            return true;
        }
    }
    return false;
}

/* True if the DMA is copying samples: its counter moves (one conversion every 7.6 us). */
static bool dma_running(void)
{
    uint16_t first = DMA_GetCurrDataCounter(DMA1_CH1);
    for (uint32_t i = 0; i < ADC_WAIT_LOOPS; i++) {
        if (DMA_GetCurrDataCounter(DMA1_CH1) != first) {
            return true;
        }
    }
    return false;
}

void paddles_start(const paddles_cal_t *saved)
{
    paddles_init(&s_paddles);
    if (saved != NULL) {
        (void)paddles_apply_cal(&s_paddles, saved);
    }
    publish_cal();

    RCC_EnableAPB2PeriphClk(RCC_APB2_PERIPH_GPIOC, ENABLE);
    RCC_EnableAHBPeriphClk(RCC_AHB_PERIPH_DMA1 | RCC_AHB_PERIPH_ADC1, ENABLE);
    /* The Simagic bootloader sets up ADC1 and DMA1 channel 1 itself and, after an update, jumps here without
       a reset: the ADC was still running and the channels landed shifted in the buffer. Reset ADC1 through
       the RCC; DMA_DeInit resets the DMA channel below. */
    RCC_EnableAHBPeriphReset(RCC_AHB_PERIPH_ADC1, ENABLE);
    RCC_EnableAHBPeriphReset(RCC_AHB_PERIPH_ADC1, DISABLE);

    GPIO_InitType init;
    GPIO_InitStruct(&init);
    init.Pin = GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_2 | GPIO_PIN_3;
    init.GPIO_Speed = GPIO_Speed_2MHz;
    init.GPIO_Mode = GPIO_Mode_AIN;
    GPIO_InitPeripheral(GPIOC, &init);

    /* ADC1 clocks only (the library's ADC_ConfigClk would also write ADC2-4, whose clocks are off): HCLK / 16
       = 9 MHz as the original, and the 1 MHz clock (8 MHz crystal / 8) as in the Nations examples. */
    RCC_ConfigAdcPllClk(RCC_ADCPLLCLK_DIV1, DISABLE);
    RCC_ConfigAdcHclk(RCC_ADCHCLK_DIV16);
    ADC1->CTRL3 &= ADC_CLOCK_AHB; /* what ADC_AHB_Clock_Mode_Config does; missing from the header */
    RCC_ConfigAdc1mClk(RCC_ADC1MCLK_SRC_HSE, RCC_ADC1MCLK_DIV8);

    DMA_InitType dma;
    DMA_StructInit(&dma);
    dma.PeriphAddr = (uint32_t)&ADC1->DAT;
    dma.MemAddr = (uint32_t)s_dma_buf;
    dma.Direction = DMA_DIR_PERIPH_SRC;
    dma.BufSize = sizeof(s_dma_buf) / sizeof(s_dma_buf[0]);
    dma.PeriphInc = DMA_PERIPH_INC_DISABLE;
    dma.DMA_MemoryInc = DMA_MEM_INC_ENABLE;
    dma.PeriphDataSize = DMA_PERIPH_DATA_SIZE_HALFWORD;
    dma.MemDataSize = DMA_MemoryDataSize_HalfWord;
    dma.CircularMode = DMA_MODE_CIRCULAR;
    dma.Priority = DMA_PRIORITY_HIGH;
    dma.Mem2Mem = DMA_M2M_DISABLE;
    DMA_DeInit(DMA1_CH1);
    DMA_Init(DMA1_CH1, &dma);

    ADC_InitType adc;
    ADC_InitStruct(&adc);
    adc.WorkMode = ADC_WORKMODE_INDEPENDENT;
    adc.MultiChEn = ENABLE;
    adc.ContinueConvEn = ENABLE;
    adc.ExtTrigSelect = ADC_EXT_TRIGCONV_NONE;
    adc.DatAlign = ADC_DAT_ALIGN_R;
    adc.ChsNumber = PADDLE_COUNT;
    ADC_Init(ADC1, &adc);
    ADC_SetConvResultBitNum(ADC1, ADC_RST_BIT_12); /* 12 bits, 0-4095: do not rely on the reset state */

    /* Each channel's rank is its slot in a round: same order as PADDLE_TOP_RIGHT... */
    ADC_ConfigRegularChannel(ADC1, ADC1_Channel_06_PC0, PADDLE_TOP_RIGHT + 1, ADC_SAMP_TIME_55CYCLES5);
    ADC_ConfigRegularChannel(ADC1, ADC1_Channel_07_PC1, PADDLE_BOTTOM_RIGHT + 1, ADC_SAMP_TIME_55CYCLES5);
    ADC_ConfigRegularChannel(ADC1, ADC1_Channel_08_PC2, PADDLE_BOTTOM_LEFT + 1, ADC_SAMP_TIME_55CYCLES5);
    ADC_ConfigRegularChannel(ADC1, ADC1_Channel_09_PC3, PADDLE_TOP_LEFT + 1, ADC_SAMP_TIME_55CYCLES5);

    ADC_Enable(ADC1, ENABLE);

    /* The DMA is connected only after calibration, just before the first conversion, so no stray request can
       shift the channels in the buffer. If the ADC or the DMA fails, paddles_scan does nothing and the
       paddles stay at 0. */
    if (adc_ready() && adc_calibrated()) {
        DMA_EnableChannel(DMA1_CH1, ENABLE);
        ADC_EnableDMA(ADC1, ENABLE);
        ADC_EnableSoftwareStartConv(ADC1, ENABLE);
        s_adc_ok = dma_running();
    }
}

void paddles_scan(void)
{
    /* Before the ADC check: a request is always taken, so the main loop never waits forever. */
    if (s_req_mode != REQ_NONE) {
        if (s_req_mode == REQ_CAL) {
            uint16_t w[PADDLE_CAL_WORDS];
            for (unsigned i = 0; i < PADDLE_CAL_WORDS; i++) {
                w[i] = s_req_words[i];
            }
            paddles_cal_t c;
            paddles_cal_from_words(w, &c);
            (void)paddles_apply_cal(&s_paddles, &c);
        } else {
            (void)paddles_apply_cal(&s_paddles, NULL);
        }
        s_axis_z = 0;
        s_axis_rx = 0;
        s_buttons = 0;
        s_req_mode = REQ_NONE;
    }
    if (!s_adc_ok) {
        publish_cal();
        return;
    }

    uint16_t adc[PADDLE_COUNT];
    for (unsigned ch = 0; ch < PADDLE_COUNT; ch++) {
        adc[ch] = paddle_average(s_dma_buf, ADC_ROUNDS, PADDLE_COUNT, ch);
        s_raw[ch] = adc[ch];
    }
    paddles_step(&s_paddles, adc);
    publish_cal();

    s_axis_z = s_paddles.axis_z;
    s_axis_rx = s_paddles.axis_rx;
    s_buttons = s_paddles.buttons;
}

uint16_t paddles_axis_z(void)
{
    return s_axis_z;
}

uint16_t paddles_axis_rx(void)
{
    return s_axis_rx;
}

uint32_t paddles_buttons(void)
{
    return s_buttons;
}

bool paddles_request_cal(const paddles_cal_t *c)
{
    if (c != NULL && !paddles_cal_valid(c)) {
        return false;
    }
    /* A previous request not taken yet (1 ms at most): wait for it. */
    while (s_req_mode != REQ_NONE) {
    }
    if (c != NULL) {
        uint16_t w[PADDLE_CAL_WORDS];
        paddles_cal_to_words(c, w);
        for (unsigned i = 0; i < PADDLE_CAL_WORDS; i++) {
            s_req_words[i] = w[i];
        }
        s_req_mode = REQ_CAL;
    } else {
        s_req_mode = REQ_AUTO;
    }
    /* The next paddles_scan takes it (1 ms at most, even without ADC): on return, the calibration published
       for the plugin is already the new one. */
    while (s_req_mode != REQ_NONE) {
    }
    return true;
}

void paddles_raw(uint16_t raw[PADDLE_COUNT])
{
    for (unsigned i = 0; i < PADDLE_COUNT; i++) {
        raw[i] = s_raw[i];
    }
}

bool paddles_cal_in_use(paddles_cal_t *c)
{
    uint16_t w[PADDLE_CAL_WORDS];
    for (unsigned i = 0; i < PADDLE_CAL_WORDS; i++) {
        w[i] = s_cur_words[i];
    }
    paddles_cal_from_words(w, c);
    return s_cur_manual;
}
