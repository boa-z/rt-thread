/*
 * Copyright (c) 2026, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "board.h"
#include "aic_gpio_reg.h"

#ifdef BSP_USING_UART
static void uart_pair(unsigned int group, unsigned int tx)
{
    rt_ubase_t reg = AIC_GPIO_BASE + group * AIC_GPIO_GROUP_STRIDE +
                     AIC_GPIO_PIN_CFG_OFFSET + tx * sizeof(rt_uint32_t);
    rt_uint32_t config = 5U | (3U << AIC_GPIO_PIN_DRIVE_SHIFT);

    aic_write32(reg, config);
    aic_write32(reg + sizeof(rt_uint32_t), config | (AIC_GPIO_PIN_PULL_UP << AIC_GPIO_PIN_PULL_SHIFT));
}

void aic_pinmux_uart(void)
{
#ifdef BSP_USING_UART0
    uart_pair(0, 0); /* PA0/PA1 */
#endif
#ifdef BSP_USING_UART1
    uart_pair(3, 2); /* PD2/PD3 */
#endif
#ifdef BSP_USING_UART2
    uart_pair(3, 4); /* PD4/PD5 */
#endif
}
#endif
