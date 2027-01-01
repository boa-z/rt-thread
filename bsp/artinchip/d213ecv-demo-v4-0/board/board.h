/*
 * Copyright (c) 2026, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef __BOARD_H__
#define __BOARD_H__

#include <rtthread.h>
#include <interrupt.h>
#include "aic_soc.h"

#ifdef BSP_USING_LVDS1
#include "aic_panel.h"
#endif

#ifndef RT_USING_DM
#define MAX_HANDLERS 128
#define INTC_TYPE    INTC_TYPE_RISCV
#endif

#define BSP_GMAC0_MAC_PREFIX 0x02, 0xd2, 0x13
#define BSP_PWM_CHANNEL      3U
#define BSP_GT911_BUS        "i2c3"
#define BSP_GT911_RESET      "PA.8"
#define BSP_GT911_INT        "PA.9"

void rt_hw_serial_init(void);
void aic_pinmux_init(void);

#endif /* __BOARD_H__ */
