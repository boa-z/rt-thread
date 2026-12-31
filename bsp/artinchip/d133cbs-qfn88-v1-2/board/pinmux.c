/*
 * Copyright (c) 2026, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "board.h"
#include "aic_gpio_reg.h"

static inline void mux_pin(rt_uint32_t group, rt_uint32_t pin, rt_uint32_t func, rt_uint32_t pull)
{
    rt_ubase_t base = AIC_GPIO_BASE + group * AIC_GPIO_GROUP_STRIDE;

    aic_write32(base + AIC_GPIO_PIN_CFG_OFFSET + pin * sizeof(rt_uint32_t),
                func | (3U << AIC_GPIO_PIN_DRIVE_SHIFT) | (pull << AIC_GPIO_PIN_PULL_SHIFT));
}

void aic_pinmux_init(void)
{
#ifdef BSP_USING_UART0
    mux_pin(0, 0, 5, AIC_GPIO_PIN_PULL_NONE);
    mux_pin(0, 1, 5, AIC_GPIO_PIN_PULL_UP);
#endif
#ifdef BSP_USING_UART1
    mux_pin(3, 2, 5, AIC_GPIO_PIN_PULL_NONE);
    mux_pin(3, 3, 5, AIC_GPIO_PIN_PULL_UP);
#endif
#ifdef BSP_USING_UART2
    mux_pin(3, 4, 5, AIC_GPIO_PIN_PULL_NONE);
    mux_pin(3, 5, 5, AIC_GPIO_PIN_PULL_UP);
#endif
#ifdef BSP_USING_UART3
    mux_pin(4, 0, 5, AIC_GPIO_PIN_PULL_NONE);
    mux_pin(4, 1, 5, AIC_GPIO_PIN_PULL_UP);
#endif
#ifdef BSP_USING_UART4
    mux_pin(4, 2, 5, AIC_GPIO_PIN_PULL_NONE);
    mux_pin(4, 3, 5, AIC_GPIO_PIN_PULL_UP);
#endif
#ifdef BSP_USING_UART5
    mux_pin(4, 4, 5, AIC_GPIO_PIN_PULL_NONE);
    mux_pin(4, 5, 5, AIC_GPIO_PIN_PULL_UP);
#endif
#ifdef BSP_USING_UART6
    mux_pin(4, 6, 5, AIC_GPIO_PIN_PULL_NONE);
    mux_pin(4, 7, 5, AIC_GPIO_PIN_PULL_UP);
#endif
#ifdef BSP_USING_UART7
    mux_pin(4, 8, 5, AIC_GPIO_PIN_PULL_NONE);
    mux_pin(4, 9, 5, AIC_GPIO_PIN_PULL_UP);
#endif
#ifdef BSP_USING_I2C0
    mux_pin(3, 0, 4, AIC_GPIO_PIN_PULL_NONE);
    mux_pin(3, 1, 4, AIC_GPIO_PIN_PULL_NONE);
#endif
#ifdef BSP_USING_I2C1
    mux_pin(0, 2, 4, AIC_GPIO_PIN_PULL_NONE);
    mux_pin(0, 3, 4, AIC_GPIO_PIN_PULL_NONE);
#endif
#ifdef BSP_USING_I2C2
    mux_pin(0, 8, 4, AIC_GPIO_PIN_PULL_NONE);
    mux_pin(0, 9, 4, AIC_GPIO_PIN_PULL_NONE);
#endif
#ifdef BSP_USING_CAN0
    mux_pin(0, 4, 4, AIC_GPIO_PIN_PULL_NONE);
    mux_pin(0, 5, 4, AIC_GPIO_PIN_PULL_NONE);
#endif
#ifdef BSP_USING_AUDIO
    mux_pin(4, 12, 5, AIC_GPIO_PIN_PULL_NONE);
#endif
#ifdef BSP_USING_PWM
    mux_pin(3, 7, 4, AIC_GPIO_PIN_PULL_NONE);
#endif
#if defined(BSP_USING_GPAI) && defined(RT_USING_ADC_V1)
    mux_pin(0, BSP_GPAI_CHANNEL, 2, AIC_GPIO_PIN_PULL_NONE);
#endif
#ifdef BSP_USING_LVDS0
    for (int pin = 18; pin <= 27; pin++)
    {
        mux_pin(3, pin, 3, AIC_GPIO_PIN_PULL_NONE);
    }
#endif
#ifdef BSP_USING_USBH0
    /* PU.0 and PU.1 are in pin controller bank O, outside GPIO A-E. */
    mux_pin(14, 0, 2, AIC_GPIO_PIN_PULL_NONE);
    mux_pin(14, 1, 2, AIC_GPIO_PIN_PULL_NONE);
#endif
#ifdef BSP_USING_GMAC0
    /* RMII, MDC/MDIO and CLK_OUT2. PE.6 is the active-low PHY reset. */
    for (int pin = 0; pin <= 10; pin++)
    {
        if (pin != 6)
        {
            mux_pin(4, pin, 2, AIC_GPIO_PIN_PULL_NONE);
        }
    }
#endif
#ifdef BSP_USING_SDMC1
    /* TF card CLK, CMD and DAT[3:0]. Probe once at boot. */
    for (int pin = 0; pin <= 5; pin++)
    {
        mux_pin(2, pin, 2, AIC_GPIO_PIN_PULL_UP);
    }
#endif
#ifdef BSP_USING_SPI0
    for (int pin = 0; pin <= 5; pin++)
    {
        mux_pin(1, pin, 2, AIC_GPIO_PIN_PULL_UP);
    }
#endif
}
