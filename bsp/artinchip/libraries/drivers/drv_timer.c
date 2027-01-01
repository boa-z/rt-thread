/*
 * Copyright (c) 2026, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtdevice.h>
#include <interrupt.h>
#include <drivers/misc.h>
#include <drivers/clock_time.h>
#include "aic_soc.h"
#include "pwm_reg.h"

/* Luban-Lite drv_hrtimer_pwm uses the period event of the ordinary PWM
 * block. Leave channels 0 and 3 available for the board backlights. */
#define TIMER_IRQ     AIC_IRQ_VECTOR(90)
#define TIMER_MASK    ((1U << 1) | (1U << 2))
#define TBCTL         0x00
#define TBCTR         0x10
#define TBPRD         0x14
#define ETSEL         0x44
#define IRQ_ON_PERIOD ((1U << 3) | 2U)

struct aic_timer
{
    rt_clock_timer_t device;
    rt_uint32_t channel;
    const char *name;
};

static struct aic_timer timers[] = {
    { .channel = 1, .name = "timer1" },
    { .channel = 2, .name = "timer2" },
};

static const struct rt_clock_timer_info timer_info = {
    .minfreq = 25000,
    .maxfreq = 1000000,
    .maxcnt = PWM_MAX_TICKS,
    .cntmode = CLOCK_TIMER_CNTMODE_UP,
};

static rt_uint32_t timer_channel(rt_clock_timer_t *timer)
{
    return rt_container_of(timer, struct aic_timer, device)->channel;
}

static void timer_stop(rt_clock_timer_t *timer)
{
    rt_uint32_t bit = 1U << timer_channel(timer);
    rt_base_t level = rt_hw_interrupt_disable();

    aic_write32(PWM_INTCTL, aic_read32(PWM_INTCTL) & ~bit);
    aic_write32(PWM_MCTL, aic_read32(PWM_MCTL) & ~bit);
    aic_write32(PWM_INTSTS, bit);
    rt_hw_interrupt_enable(level);
}

static void timer_init(rt_clock_timer_t *timer, rt_uint32_t state)
{
    rt_uint32_t bit = 1U << timer_channel(timer);
    rt_base_t level = rt_hw_interrupt_disable();

    timer_stop(timer);
    if (state)
    {
        aic_write32(PWM_CKCTL, aic_read32(PWM_CKCTL) | bit);
    }
    else
    {
        aic_write32(PWM_CKCTL, aic_read32(PWM_CKCTL) & ~bit);
    }
    rt_hw_interrupt_enable(level);
}

static rt_err_t timer_start(rt_clock_timer_t *timer, rt_uint32_t count, rt_clock_timer_mode_t mode)
{
    rt_uint32_t channel = timer_channel(timer);
    rt_uint32_t bit = 1U << channel;
    rt_ubase_t base = PWM_CHANNEL_BASE(channel);
    rt_uint32_t div = aic_pwm_clock_rate() / timer->freq;
    rt_base_t level;

    /* The event core rechecks the absolute deadline on wakeup. Split long
     * sleeps at the counter limit. Device writes are split by clock_timer. */
    if (count > PWM_MAX_TICKS && timer != &timers[0].device)
    {
        return -RT_EINVAL;
    }
    if (count < 2 && mode == CLOCK_TIMER_MODE_PERIOD)
    {
        return -RT_EINVAL;
    }
    if (count > PWM_MAX_TICKS)
    {
        count = PWM_MAX_TICKS;
    }
    else if (count < 2)
    {
        count = 2;
    }
    level = rt_hw_interrupt_disable();
    aic_write32(PWM_MCTL, aic_read32(PWM_MCTL) & ~bit);
    aic_write32(base + TBCTL, ((div - 1) << 16) | PWM_PRD_IMMEDIATE);
    aic_write32(base + TBPRD, count - 1);
    aic_write32(base + TBCTR, 0);
    aic_write32(base + ETSEL, IRQ_ON_PERIOD);
    aic_write32(PWM_INTSTS, bit);
    aic_write32(PWM_INTCTL, aic_read32(PWM_INTCTL) | bit);
    aic_write32(PWM_MCTL, aic_read32(PWM_MCTL) | bit);
    rt_hw_interrupt_enable(level);
    return RT_EOK;
}

static rt_uint32_t timer_count(rt_clock_timer_t *timer)
{
    return aic_read32(PWM_CHANNEL_BASE(timer_channel(timer)) + TBCTR) & 0xffffU;
}

static rt_err_t timer_control(rt_clock_timer_t *timer, rt_uint32_t cmd, void *args)
{
    rt_int32_t hz;

    if (cmd != CLOCK_TIMER_CTRL_FREQ_SET)
    {
        return -RT_ENOSYS;
    }
    hz = *(rt_int32_t *)args;
    if (hz < timer_info.minfreq || hz > timer_info.maxfreq || aic_pwm_clock_rate() % hz)
    {
        return -RT_EINVAL;
    }
    if (aic_read32(PWM_MCTL) & (1U << timer_channel(timer)))
    {
        return -RT_EBUSY;
    }
    return RT_EOK;
}

static const struct rt_clock_timer_ops timer_ops = {
    .init = timer_init,
    .start = timer_start,
    .stop = timer_stop,
    .count_get = timer_count,
    .control = timer_control,
};

static void timer_isr(int vector, void *param)
{
    for (rt_size_t i = 0; i < RT_ARRAY_SIZE(timers); i++)
    {
        rt_uint32_t bit = 1U << timers[i].channel;

        if (aic_read32(PWM_INTSTS) & aic_read32(PWM_INTCTL) & bit)
        {
            aic_write32(PWM_INTSTS, bit);
            rt_clock_timer_isr(&timers[i].device);
        }
    }
}

static int aic_timer_init(void)
{
    if (!aic_pwm_clock_rate() || aic_pwm_clock_rate() % 1000000U)
    {
        return -RT_EINVAL;
    }
    aic_write32(PWM_CTL, 1);
    aic_write32(PWM_INTCTL, aic_read32(PWM_INTCTL) & ~TIMER_MASK);
    aic_write32(PWM_MCTL, aic_read32(PWM_MCTL) & ~TIMER_MASK);
    aic_write32(PWM_INTSTS, TIMER_MASK);
    rt_hw_interrupt_install(TIMER_IRQ, timer_isr, RT_NULL, "timer");
    rt_hw_interrupt_umask(TIMER_IRQ);
    for (rt_size_t i = 0; i < RT_ARRAY_SIZE(timers); i++)
    {
        rt_clock_timer_t *timer = &timers[i].device;
        rt_err_t ret;

        timer->ops = &timer_ops;
        timer->info = &timer_info;
        ret = rt_clock_timer_register(timer, timers[i].name, RT_NULL);
        if (ret != RT_EOK)
        {
            return ret;
        }
        /* The first clock timer is the framework's dedicated event source. */
        if (i == 0 && !timer->parent.ref_count)
        {
            ret = rt_device_open(&timer->parent, RT_DEVICE_OFLAG_RDWR);
            if (ret != RT_EOK)
            {
                return ret;
            }
        }
    }
    return RT_EOK;
}
INIT_DEVICE_EXPORT(aic_timer_init);
