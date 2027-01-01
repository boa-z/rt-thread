/*
 * Copyright (c) 2026, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef AIC_PWM_REG_H
#define AIC_PWM_REG_H

#include "aic_cmu_reg.h"

/* D21x User Manual 10.4.5. Channel registers require CKCTL. */
#define PWM_CTL             0x19240000UL
#define PWM_MCTL            (PWM_CTL + 0x04)
#define PWM_CKCTL           (PWM_CTL + 0x08)
#define PWM_INTCTL          (PWM_CTL + 0x0c)
#define PWM_INTSTS          (PWM_CTL + 0x10)
#define PWM_CHANNEL_BASE(n) (PWM_CTL + 0x300 + (n) * 0x100)
#define PWM_PRD_IMMEDIATE   (1U << 3)
#define PWM_MAX_TICKS       65536U
#define PWM_MAX_DIV         4096U

#endif
