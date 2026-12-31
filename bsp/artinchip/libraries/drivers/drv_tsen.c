/*
 * Copyright (c) 2026, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtdevice.h>
#include <riscv_timer.h>
#include "aic_soc.h"
#include "aic_adc.h"

/* D13x User Manual 13.4.6. Both sensors share THS control and ADCIM.
 * Return raw codes, leaving calibration and alarm policy to the board. */
#define THS_MCR        0x19253000UL
#define THS_ENABLE     (1U << 0)
#define THS_CHANNEL(n) ((1U << (16 + (n))) | (1U << (20 + (n))))
#define THS_ACQ        (0xffU << 8)
#define THS_CFG(n)     (THS_MCR + 0x100 + (n) * 0x20)
#define THS_DATA(n)    (THS_CFG(n) + 0x0c)
#define THS_INT(n)     (THS_CFG(n) + 0x10)
#define THS_SINGLE     (1U << 0)
#define THS_PERIODIC   (1U << 1)
#define THS_BUSY       (1U << 2)
#define THS_READY      (1U << 16)
#define THS_OVERRUN    (1U << 17)

static struct aic_adc tsen;
static struct rt_mutex tsen_lock;

static rt_err_t tsen_enable(rt_int8_t channel, rt_bool_t enabled)
{
    rt_uint32_t control;
    rt_err_t ret;

    if (channel < 0 || channel > 1)
    {
        return -RT_EINVAL;
    }
    ret = rt_mutex_take(&tsen_lock, RT_WAITING_FOREVER);
    if (ret != RT_EOK)
    {
        return ret;
    }
    control = aic_read32(THS_MCR);
    if (aic_read32(THS_CFG(channel)) & (THS_PERIODIC | THS_BUSY | THS_SINGLE))
    {
        ret = -RT_EBUSY;
    }
    else if (enabled)
    {
        aic_write32(THS_MCR, control | THS_ENABLE | THS_ACQ | THS_CHANNEL(channel));
    }
    else
    {
        control &= ~THS_CHANNEL(channel);
        if (!(control & (THS_CHANNEL(0) | THS_CHANNEL(1))))
        {
            control &= ~THS_ENABLE;
        }
        aic_write32(THS_MCR, control);
    }
    rt_mutex_release(&tsen_lock);
    return ret;
}

static rt_err_t tsen_convert(rt_int8_t channel, rt_uint32_t *value, rt_uint64_t timeout)
{
    rt_uint64_t start;
    rt_uint32_t cfg;
    rt_err_t ret;

    if (channel < 0 || channel > 1 || !value)
    {
        return -RT_EINVAL;
    }
    ret = rt_mutex_take(&tsen_lock, RT_WAITING_FOREVER);
    if (ret != RT_EOK)
    {
        return ret;
    }
    cfg = aic_read32(THS_CFG(channel));
    if (!(aic_read32(THS_MCR) & (1U << (16 + channel))) ||
        (cfg & (THS_SINGLE | THS_PERIODIC | THS_BUSY)))
    {
        rt_mutex_release(&tsen_lock);
        return -RT_EBUSY;
    }

    /* Discard stale data before starting a new single conversion. */
    aic_write32(THS_INT(channel), THS_READY | THS_OVERRUN);
    start = riscv_timer_rdtime();
    aic_write32(THS_CFG(channel), cfg | THS_ACQ | THS_SINGLE);
    while (1)
    {
        if (aic_read32(THS_INT(channel)) & THS_READY)
        {
            *value = aic_read32(THS_DATA(channel)) & 0xfffU;
            aic_write32(THS_INT(channel), THS_READY);
            ret = RT_EOK;
            break;
        }
        if (riscv_timer_rdtime() - start >= timeout)
        {
            ret = -RT_ETIMEOUT;
            break;
        }
        /* Let other ADC clients run while waiting for the shared ADCIM. */
        rt_thread_mdelay(1);
    }
    rt_mutex_release(&tsen_lock);
    return ret;
}

static int aic_tsen_init(void)
{
    rt_err_t ret;

    /* Do not take ownership of a running thermal monitor. */
    if (aic_read32(THS_MCR) & THS_ENABLE)
    {
        return -RT_EBUSY;
    }
    ret = rt_mutex_init(&tsen_lock, "tsen", RT_IPC_FLAG_PRIO);
    if (ret != RT_EOK)
    {
        return ret;
    }
    ret = aic_adc_register(&tsen, "tsen", 3U, tsen_enable, tsen_convert);
    if (ret != RT_EOK)
    {
        rt_mutex_detach(&tsen_lock);
    }
    return ret;
}
INIT_DEVICE_EXPORT(aic_tsen_init);
