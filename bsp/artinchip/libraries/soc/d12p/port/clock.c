/*
 * Copyright (c) 2026, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rthw.h>
#include <rtthread.h>
#include "aic_soc.h"

/* D126 User Manual 7.1.6, CMU clock gates and resets. */
#define CLK_GTC         (AIC_CMU_BASE + 0x90c)
#define GTC_CNTCR       0x19050000UL
#define CLK_GPIO        (AIC_CMU_BASE + 0x83c)
#define CLK_UART0       (AIC_CMU_BASE + 0x840)
#define MOD_RSTN        (1U << 24)
#define AHB_CLK_EN      (1U << 21)
#define APB_CLK_EN      (1U << 20)
#define MOD_CLK_PRE_EN  (1U << 17)
#define MOD_CLK_EN      (1U << 16)
#define UART_DIV        (1200000000U / AIC_UART_FREQ - 1U)

void aic_gtc_init(void)
{
    /* GTC feeds CLINT mtime. Select 4 MHz and preserve the running count. */
    HWREG32(CLK_GTC) |= MOD_RSTN | APB_CLK_EN;
    HWREG32(GTC_CNTCR) = 1;
}

/* tinySPL supplies PLL_INT1 at 1.2 GHz. */
void aic_uart_clock_init(void)
{
    HWREG32(CLK_GPIO) |= MOD_RSTN | AHB_CLK_EN;
    HWREG32(CLK_UART0) = APB_CLK_EN | MOD_CLK_PRE_EN | MOD_CLK_EN | UART_DIV;
    HWREG32(CLK_UART0) |= MOD_RSTN;
}

/* D126 User Manual 10.2. Use watchdog configuration 0 after module reset. */
#define CLK_WDOG        (AIC_CMU_BASE + 0x20c)
#define WDOG_BASE       0x19000000UL
#define WDOG_CTL        (WDOG_BASE + 0x00)
#define WDOG_IRQ_THD0   (WDOG_BASE + 0x44)
#define WDOG_RST_THD0   (WDOG_BASE + 0x48)

void rt_hw_cpu_reset(void)
{
    rt_hw_interrupt_disable();
    HWREG32(CLK_WDOG) = APB_CLK_EN | MOD_CLK_EN;
    HWREG32(CLK_WDOG) |= MOD_RSTN;
    /* XTAL / 750 = 32 kHz. Request a reset after 10 ms. */
    HWREG32(WDOG_IRQ_THD0) = 160;
    HWREG32(WDOG_RST_THD0) = 320;
    HWREG32(WDOG_CTL) = 1;
    while (1)
    {
    }
}
#ifdef RT_USING_FINSH
MSH_CMD_EXPORT_ALIAS(rt_hw_cpu_reset, reboot, Reset the board);
#endif
