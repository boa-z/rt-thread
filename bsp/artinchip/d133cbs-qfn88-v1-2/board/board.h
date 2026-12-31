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

#ifdef BSP_USING_LVDS0
#include "aic_panel.h"
#define BSP_LCD_ENABLE_PIN "PE.13"
#endif

#define BSP_GMAC0_MAC_PREFIX 0x02, 0xd1, 0x33
#define BSP_PWM_CHANNEL      0U
#define BSP_GT911_BUS        "i2c2"
#define BSP_GT911_RESET      "PA.10"
#define BSP_GT911_INT        "PA.11"

void rt_hw_serial_init(void);
void aic_pinmux_init(void);

#endif /* __BOARD_H__ */
