/*
 * Copyright (c) 2026, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef AIC_D13X_SOC_H
#define AIC_D13X_SOC_H

#include "aic_io.h"

/* D13x E907 peripheral aperture and interrupt table. */
#ifndef RT_USING_DM
#define MAX_HANDLERS 128
#define INTC_TYPE    INTC_TYPE_CLIC
#endif
#define AIC_CLINT_BASE 0x20000000UL
#define AIC_CLIC_BASE  0x20800000UL
#define AIC_CLINT_FREQ 4000000U
#ifdef RT_USING_DM
void aic_pic_init(void);
void aic_machine_reset(void);
int aic_irq_vector(int hwirq);
#define AIC_IRQ_VECTOR(n) aic_irq_vector(n)
#else
#define AIC_IRQ_VECTOR(n) IRQ_CLIC(n)
#endif
#define AIC_WDOG_BASE           0x19000000UL
#define AIC_CMU_BASE            0x18020000UL
#define AIC_GPIO_BASE           0x18700000UL
#define AIC_GPIO_GROUP_COUNT    5U
#define AIC_GPIO_PINS_PER_GROUP 32U
#define AIC_GPIO_IRQ_GROUPS     5U
#define AIC_GPIO_IRQ(n)         (68 + (n))
#define AIC_UART_BASE(n)        (0x18710000UL + (n) * 0x1000UL)
#define AIC_UART_IRQ(n)         (76 + (n))
#define AIC_UART_FREQ           48000000U

#define AIC_I2C_BASE(n) (0x19220000UL + (n) * 0x1000UL)

#define AIC_CAN_BASE(n) (0x19230000UL + (n) * 0x1000UL)

rt_err_t aic_ge_reset(void);
rt_err_t aic_lvds_clock_enable(void);
rt_err_t aic_audio_clock_enable(void);
rt_uint32_t aic_storage_clock_enable(rt_uint32_t reg, rt_uint32_t max_hz);
void aic_e907_init(void);
void aic_gtc_init(void);
void aic_clock_init(void);

#endif /* AIC_D13X_SOC_H */
