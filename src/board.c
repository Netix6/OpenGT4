#include "board.h"

#include "n32g45x.h"

void board_init_pb7(void)
{
    RCC_EnableAPB2PeriphClk(RCC_APB2_PERIPH_GPIOB, ENABLE);

    /* Set the level before switching to output, so the pin never pulses low. */
    GPIO_SetBits(GPIOB, GPIO_PIN_7);

    GPIO_InitType init;
    GPIO_InitStruct(&init);
    init.Pin = GPIO_PIN_7;
    init.GPIO_Speed = GPIO_Speed_2MHz;
    init.GPIO_Mode = GPIO_Mode_Out_PP;
    GPIO_InitPeripheral(GPIOB, &init);
}

bool board_clock_on_pll(void)
{
    return (RCC->CFG & RCC_CFG_SCLKSTS) == RCC_CFG_SCLKSTS_PLL;
}

void board_init_usb(void)
{
    /* 144 MHz / 3 = 48 MHz. Must be set before the USB peripheral clock is enabled. */
    RCC_ConfigUsbClk(RCC_USBCLK_SRC_PLLCLK_DIV3);
    RCC_EnableAPB1PeriphClk(RCC_APB1_PERIPH_USB, ENABLE);
    /* usb_hid_start enables the USB interrupt, after USB_Init. */
}
