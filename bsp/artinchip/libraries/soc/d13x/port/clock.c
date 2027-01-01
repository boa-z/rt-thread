/*
 * Copyright (c) 2026, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtthread.h>
#include <rthw.h>
#include "aic_soc.h"
#include "aic_cmu_reg.h"

/* D13x CMU register map. The bootloader supplies PLL_INT1 at 1.2 GHz. */
#define CLK_WDOG     (AIC_CMU_BASE + 0x20c)
#define CLK_AUD_SCLK (AIC_CMU_BASE + 0x230)
#define CLK_GPIO     (AIC_CMU_BASE + 0x83c)
#define CLK_UART(n)  (AIC_CMU_BASE + 0x840 + 4U * (n))
#define CLK_RTC      (AIC_CMU_BASE + 0x908)
#define CLK_GTC      (AIC_CMU_BASE + 0x90c)
#define MOD_RSTN     (1U << 13)
#define MOD_BUS_EN   (1U << 12)
#define MOD_CLK_EN   (1U << 8)
#define UART_DIV     (1200000000U / AIC_UART_FREQ - 1U)
#define GTC_CNTCR    0x19050000UL

void aic_gtc_init(void)
{
    /* Enable the 4 MHz timebase without resetting a running counter. */
    aic_write32(CLK_GTC, MOD_RSTN | MOD_BUS_EN);
    aic_write32(GTC_CNTCR, 1);
}

#ifdef BSP_USING_UART
static void uart_clock_init(unsigned int index)
{
    aic_write32(CLK_UART(index), MOD_BUS_EN | MOD_CLK_EN | UART_DIV);
    rt_hw_us_delay(30);
    aic_write32(CLK_UART(index), MOD_RSTN | MOD_BUS_EN | MOD_CLK_EN | UART_DIV);
}
#endif

#ifdef BSP_USING_AUDIO
rt_err_t aic_audio_clock_enable(void)
{
    rt_ubase_t codec = AIC_CMU_BASE + AIC_CMU_AUDIO_REG;

    /* D13x User Manual 8.1.5.22. Select PLL_INT1 / 49 for the 48 kHz
     * family. The nominal 48 kHz rate is about 47.83 kHz on D13x. */
    aic_write32(codec, 0);
    aic_write32(CLK_AUD_SCLK, 0);
    aic_cmu_enable(codec, AIC_CMU_BUS_GATE | AIC_CMU_MODULE_GATE);
    return RT_EOK;
}
#endif

void aic_clock_init(void)
{
    aic_write32(CLK_GPIO, MOD_RSTN | MOD_BUS_EN);
    aic_peripheral_clock_init();
#ifdef BSP_USING_UART0
    uart_clock_init(0);
#endif
#ifdef BSP_USING_UART1
    uart_clock_init(1);
#endif
#ifdef BSP_USING_UART2
    uart_clock_init(2);
#endif
#ifdef BSP_USING_UART3
    uart_clock_init(3);
#endif
#ifdef BSP_USING_UART4
    uart_clock_init(4);
#endif
#ifdef BSP_USING_UART5
    uart_clock_init(5);
#endif
#ifdef BSP_USING_UART6
    uart_clock_init(6);
#endif
#ifdef BSP_USING_UART7
    uart_clock_init(7);
#endif
    /* Preserve an active watchdog and the always-on RTC across handoff. */
#ifdef BSP_USING_WDT
    aic_write32(CLK_WDOG, aic_read32(CLK_WDOG) | MOD_RSTN | MOD_BUS_EN | MOD_CLK_EN);
#endif
#if defined(BSP_USING_RTC) && !defined(RT_USING_SOFT_RTC)
    aic_write32(CLK_RTC, aic_read32(CLK_RTC) | MOD_RSTN | MOD_BUS_EN);
#endif
}

static void aic_wdog_clock_reset(void)
{
    aic_write32(CLK_WDOG, MOD_BUS_EN | MOD_CLK_EN);
    rt_hw_us_delay(30);
    aic_write32(CLK_WDOG, MOD_RSTN | MOD_BUS_EN | MOD_CLK_EN);
}

/* D13x WDOG configuration 0, D13x User Manual 11.2. */
#define WDOG_CTL      (AIC_WDOG_BASE + 0x00)
#define WDOG_IRQ_THD0 (AIC_WDOG_BASE + 0x44)
#define WDOG_RST_THD0 (AIC_WDOG_BASE + 0x48)

#ifdef RT_USING_DM
void aic_machine_reset(void)
#else
void rt_hw_cpu_reset(void)
#endif
{
    rt_base_t level = rt_hw_interrupt_disable();

    /* CLK_WDOG_WR_DIS prevents the reset and clock sequence below. */
    if (aic_read32(CLK_WDOG) & (1U << 28))
    {
        rt_hw_interrupt_enable(level);
        rt_kprintf("Watchdog clock locked\n");
        return;
    }
    aic_wdog_clock_reset();
    /* XTAL / 750 = 32 kHz. Request a reset after 10 ms. */
    aic_write32(WDOG_IRQ_THD0, 159);
    aic_write32(WDOG_RST_THD0, 319);
    aic_write32(WDOG_CTL, 1);
    while (1)
    {
    }
}

#ifdef RT_USING_FINSH
MSH_CMD_EXPORT_ALIAS(rt_hw_cpu_reset, reboot, Reset the board);
#endif
