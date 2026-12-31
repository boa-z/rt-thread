/*
 * Copyright (c) 2026, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtdevice.h>
#include <riscv_timer.h>
#include "aic_soc.h"
#include "aic_adc.h"

/* D21x User Manual 12.1 and 12.2. CHn registers have a 64-byte stride. */
#define ADCIM_CALCSR       0x19250004UL
#define ADCIM_DCALMASK     (1U << 1)
#define GPAI_MODULE        0x19251000UL
#define GPAI_ENABLE        (1U << 0)
#define GPAI_CHANNEL(n)    (1U << (8 + (n)))
#define GPAI_CONTROL(n)    (GPAI_MODULE + 0x100 + (n) * 0x40)
#define GPAI_FIFO(n)       (GPAI_CONTROL(n) + 0x20)
#define GPAI_DATA(n)       (GPAI_CONTROL(n) + 0x24)
#define GPAI_SINGLE        (1U << 0)
#define GPAI_BUSY          (1U << 2)
#define GPAI_FLUSH         (1U << 0)
#define GPAI_COUNT         (0x7fU << 24)
#define GPAI_FLUSH_TIMEOUT (AIC_CLINT_FREQ / 1000U)

static struct aic_adc gpai;
static struct rt_mutex gpai_lock;

static rt_err_t gpai_enable(rt_int8_t channel, rt_bool_t enabled)
{
    rt_uint32_t value;
    rt_err_t ret;

    if (channel != BSP_GPAI_CHANNEL)
    {
        return -RT_EINVAL;
    }
    ret = rt_mutex_take(&gpai_lock, RT_WAITING_FOREVER);
    if (ret != RT_EOK)
    {
        return ret;
    }
    value = aic_read32(GPAI_MODULE);
    if (enabled)
    {
        value |= GPAI_CHANNEL(channel) | GPAI_ENABLE;
    }
    else
    {
        value &= ~GPAI_CHANNEL(channel);
    }
    aic_write32(GPAI_MODULE, value);
    rt_mutex_release(&gpai_lock);
    return RT_EOK;
}

static rt_err_t gpai_convert(rt_int8_t channel, rt_uint32_t *value, rt_uint64_t timeout)
{
    rt_uint64_t start;
    rt_err_t ret;

    if (channel != BSP_GPAI_CHANNEL || !value)
    {
        return -RT_EINVAL;
    }
    ret = rt_mutex_take(&gpai_lock, RT_WAITING_FOREVER);
    if (ret != RT_EOK)
    {
        return ret;
    }
    if (!(aic_read32(GPAI_MODULE) & GPAI_CHANNEL(channel)) ||
        (aic_read32(GPAI_CONTROL(channel)) & GPAI_BUSY))
    {
        rt_mutex_release(&gpai_lock);
        return -RT_EBUSY;
    }

    ret = -RT_ETIMEOUT;
    start = riscv_timer_rdtime();
    aic_write32(GPAI_FIFO(channel), GPAI_FLUSH);
    while (aic_read32(GPAI_FIFO(channel)) & GPAI_FLUSH)
    {
        if (riscv_timer_rdtime() - start >= GPAI_FLUSH_TIMEOUT)
        {
            goto out;
        }
    }
    /* Select ADC input n and acquire for 48 cycles (2 us at 24 MHz). */
    aic_write32(GPAI_CONTROL(channel), (channel << 16) | (47U << 8) | GPAI_SINGLE);
    /* A preemption during the FIFO flush must not consume the sample
     * timeout. Poll the normal fast path and yield if ADCIM is occupied. */
    start = riscv_timer_rdtime();
    while (1)
    {
        rt_uint64_t elapsed = riscv_timer_rdtime() - start;

        if (aic_read32(GPAI_FIFO(channel)) & GPAI_COUNT)
        {
            *value = aic_read32(GPAI_DATA(channel)) & 0xfffU;
            ret = RT_EOK;
            break;
        }
        if (elapsed >= timeout)
        {
            break;
        }
        if (elapsed >= AIC_CLINT_FREQ / 10000U && timeout - elapsed >= AIC_CLINT_FREQ / 1000U)
        {
            rt_thread_mdelay(1);
        }
    }
out:
    rt_mutex_release(&gpai_lock);
    return ret;
}

static int aic_gpai_init(void)
{
    rt_err_t ret = rt_mutex_init(&gpai_lock, "gpai", RT_IPC_FLAG_PRIO);

    if (ret != RT_EOK)
    {
        return ret;
    }
    /* Report raw codes. Bypass ADCIM's shared offset correction. */
    aic_write32(ADCIM_CALCSR, aic_read32(ADCIM_CALCSR) | ADCIM_DCALMASK);
    ret = aic_adc_register(&gpai, "adc0", 1U << BSP_GPAI_CHANNEL, gpai_enable, gpai_convert);
    if (ret != RT_EOK)
    {
        rt_mutex_detach(&gpai_lock);
    }
    return ret;
}
INIT_DEVICE_EXPORT(aic_gpai_init);
