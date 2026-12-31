/*
 * Copyright (c) 2026, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef AIC_ADC_H
#define AIC_ADC_H

#include <rtdevice.h>

typedef rt_err_t (*aic_adc_enable_t)(rt_int8_t channel, rt_bool_t enable);
typedef rt_err_t (*aic_adc_convert_t)(rt_int8_t channel, rt_uint32_t *value, rt_uint64_t timeout);

struct aic_adc
{
    struct rt_adc_device device;
    aic_adc_enable_t enable;
    aic_adc_convert_t convert;
#ifdef RT_USING_ADC_V2
    rt_uint32_t supported;
    rt_uint32_t pending;
#endif
};

rt_err_t aic_adc_register(struct aic_adc *adc, const char *name, rt_uint32_t supported,
                          aic_adc_enable_t enable, aic_adc_convert_t convert);

#endif
