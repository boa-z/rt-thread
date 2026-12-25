/*
 * Copyright (c) 2026, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef __AIC_SOC_H__
#define __AIC_SOC_H__

/* D126 User Manual, address map and E907 interrupt sources. */
#define AIC_GPIO_BASE       0x10700000UL
#define AIC_CMU_BASE        0x18020000UL
#define AIC_UART0_BASE      0x18710000UL
#define AIC_CLINT_BASE      0x20000000UL
#define AIC_CLIC_BASE       0x20800000UL
#define AIC_UART0_IRQ       78
#define AIC_CLINT_FREQ      4000000U
#define AIC_UART_FREQ       48000000U

void aic_gtc_init(void);
void aic_interrupt_init(void);
void aic_uart_clock_init(void);

#endif /* __AIC_SOC_H__ */
