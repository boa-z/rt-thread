/*
 * Copyright (c) 2026, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "aic_adc.h"
#include "aic_soc.h"

#define ADC_RESOLUTION 12U

static struct aic_adc *adc_context(rt_adc_device_t dev)
{
    return rt_container_of(dev, struct aic_adc, device);
}

#ifdef RT_USING_ADC_V2
/* The framework serializes each finite sequence. Only power a channel
 * for its conversion, including when both thermal sensors are selected. */
static rt_err_t adc_reset(rt_adc_device_t dev)
{
    adc_context(dev)->pending = 0;
    return RT_EOK;
}

static rt_err_t adc_session(rt_adc_device_t dev, rt_uint32_t channels)
{
    return channels && !(channels & ~adc_context(dev)->supported) ? RT_EOK : -RT_EINVAL;
}

static rt_err_t adc_control(rt_adc_device_t dev, int cmd, void *args)
{
    switch (cmd)
    {
    case RT_ADC_CMD_GET_RESOLUTION:
        if (!args)
        {
            return -RT_EINVAL;
        }
        *(rt_uint8_t *)args = ADC_RESOLUTION;
        return RT_EOK;
    case RT_ADC_CMD_CLEAR_CHANNEL_CONFIG:
        return adc_reset(dev);
    default:
        return -RT_ENOSYS;
    }
}

static rt_err_t adc_start(rt_adc_device_t dev, rt_uint32_t channels, const struct rt_adc_sequence_cfg *cfg)
{
    adc_context(dev)->pending = channels;
    return RT_EOK;
}

static rt_err_t adc_read_sample(rt_adc_device_t dev, rt_uint32_t *value, rt_int32_t timeout_ms)
{
    struct aic_adc *adc = adc_context(dev);
    rt_uint64_t timeout = timeout_ms < 0 ? RT_UINT64_MAX : (rt_uint64_t)timeout_ms * AIC_CLINT_FREQ / 1000;
    rt_uint8_t channel = rt_adc_channel_mask_take_lsb(&adc->pending);
    rt_err_t ret, cleanup;

    if (channel == 0xff)
    {
        return -RT_EINVAL;
    }
    ret = adc->enable(channel, RT_TRUE);
    if (ret != RT_EOK)
    {
        return ret;
    }
    ret = adc->convert(channel, value, timeout);
    cleanup = adc->enable(channel, RT_FALSE);
    return ret != RT_EOK ? ret : cleanup;
}

static const struct rt_adc_core_ops adc_core = {
    .open = adc_reset,
    .close = adc_reset,
    .session_config = adc_session,
    .control = adc_control,
};

static const struct rt_adc_sequence_ops adc_sequence = {
    .start = adc_start,
    .read = adc_read_sample,
    .stop = adc_reset,
};

static const struct rt_adc_ops adc_ops = {
    .core = &adc_core,
    .sequence = &adc_sequence,
};
#else
static rt_err_t adc_enable(rt_adc_device_t dev, rt_int8_t channel, rt_bool_t enabled)
{
    return adc_context(dev)->enable(channel, enabled);
}

static rt_err_t adc_convert(rt_adc_device_t dev, rt_int8_t channel, rt_uint32_t *value)
{
    return adc_context(dev)->convert(channel, value, AIC_CLINT_FREQ / 50U);
}

static rt_uint8_t adc_resolution(rt_adc_device_t dev)
{
    return ADC_RESOLUTION;
}

static const struct rt_adc_ops adc_ops = {
    .enabled = adc_enable,
    .convert = adc_convert,
    .get_resolution = adc_resolution,
};
#endif

rt_err_t aic_adc_register(struct aic_adc *adc, const char *name, rt_uint32_t supported,
                          aic_adc_enable_t enable, aic_adc_convert_t convert)
{
    adc->enable = enable;
    adc->convert = convert;
#ifdef RT_USING_ADC_V2
    adc->supported = supported;
#endif
    return rt_hw_adc_register(&adc->device, name, &adc_ops, RT_NULL);
}
