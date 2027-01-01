/*
 * Copyright (c) 2026, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtdevice.h>
#include "board.h"

#include "pwm_reg.h"

#define PWM_CHANNEL    BSP_PWM_CHANNEL
#define PWM_BIT        (1U << PWM_CHANNEL)
#define PWM_TBCTL      PWM_CHANNEL_BASE(PWM_CHANNEL)
#define PWM_TBPRD      (PWM_TBCTL + 0x14)
#define PWM_CMPCTL     (PWM_TBCTL + 0x18)
#define PWM_CMPB       (PWM_TBCTL + 0x24)
#define PWM_AQCTLB     (PWM_TBCTL + 0x2c)
#define CMPB_IMMEDIATE (1U << 6)
#define LOW_AT_ZERO    1U
#define HIGH_AT_ZERO   2U
#define LOW_AT_CMPB_UP (1U << 8)
#define NS_PER_SECOND  1000000000ULL

static struct rt_device_pwm pwm;
static rt_uint32_t period_ns;
static rt_uint32_t pulse_ns;
static rt_bool_t running;

static rt_uint32_t pwm_cycles(rt_uint32_t ns)
{
    return (rt_uint64_t)ns * aic_pwm_clock_rate() / NS_PER_SECOND;
}

static rt_uint32_t pwm_divider(void)
{
    return (pwm_cycles(period_ns) - 1) / PWM_MAX_TICKS + 1;
}

static rt_uint32_t pwm_duration(rt_uint32_t ns, rt_uint32_t div)
{
    return pwm_cycles(ns) / div * div * NS_PER_SECOND / aic_pwm_clock_rate();
}

static void pwm_start(void)
{
    rt_uint32_t div = pwm_divider();
    rt_uint32_t period = pwm_cycles(period_ns) / div;
    rt_uint32_t pulse = pwm_cycles(pulse_ns) / div;
    rt_uint32_t actions = HIGH_AT_ZERO;
    rt_uint32_t channels = aic_read32(PWM_MCTL);

    if (!pulse)
    {
        actions = LOW_AT_ZERO;
    }
    else if (pulse < period)
    {
        actions |= LOW_AT_CMPB_UP;
    }

    /* Stop before changing the divider. Up-count mode includes count zero. */
    aic_write32(PWM_MCTL, channels & ~PWM_BIT);
    aic_write32(PWM_TBCTL, ((div - 1) << 16) | PWM_PRD_IMMEDIATE);
    aic_write32(PWM_TBPRD, period - 1);
    aic_write32(PWM_CMPCTL, CMPB_IMMEDIATE);
    aic_write32(PWM_CMPB, pulse < period ? pulse : 0);
    aic_write32(PWM_AQCTLB, actions);
    aic_write32(PWM_MCTL, channels | PWM_BIT);
}

static rt_err_t pwm_control(struct rt_device_pwm *device, int cmd, void *arg)
{
    struct rt_pwm_configuration *cfg = arg;
    rt_err_t ret = RT_EOK;
    rt_uint32_t period;
    rt_uint32_t pulse;
    rt_base_t level;

    /* rt_pwm_enable/disable mark channel zero as complementary because
     * zero has no positive sign. PWM0_B is the only routed output there. */
    if (!cfg || cfg->channel != PWM_CHANNEL || (PWM_CHANNEL && cfg->complementary))
    {
        return -RT_EINVAL;
    }
    level = rt_hw_interrupt_disable();
    switch (cmd)
    {
    case PWM_CMD_SET:
    case PWM_CMD_SET_PERIOD:
    case PWM_CMD_SET_PULSE:
        period = cmd == PWM_CMD_SET_PULSE ? period_ns : cfg->period;
        pulse = cmd == PWM_CMD_SET_PERIOD ? pulse_ns : cfg->pulse;
        if (pwm_cycles(period) < 2 || pwm_cycles(period) > PWM_MAX_DIV * PWM_MAX_TICKS ||
            pulse > period)
        {
            ret = -RT_EINVAL;
            break;
        }
        period_ns = period;
        pulse_ns = pulse;
        if (running)
        {
            pwm_start();
        }
        break;
    case PWM_CMD_GET:
    {
        /* Keep the requested values for period-only and pulse-only updates. */
        rt_uint32_t div = period_ns ? pwm_divider() : 1;

        cfg->period = pwm_duration(period_ns, div);
        cfg->pulse = pwm_duration(pulse_ns, div);
        break;
    }
    case PWM_CMD_ENABLE:
        if (!period_ns)
        {
            ret = -RT_EINVAL;
            break;
        }
        pwm_start();
        running = RT_TRUE;
        break;
    case PWM_CMD_DISABLE:
        aic_write32(PWM_MCTL, aic_read32(PWM_MCTL) & ~PWM_BIT);
        running = RT_FALSE;
        break;
    default:
        ret = -RT_ENOSYS;
        break;
    }
    rt_hw_interrupt_enable(level);
    return ret;
}

static const struct rt_pwm_ops pwm_ops = {
    .control = pwm_control,
};

static int aic_pwm_init(void)
{
    if (!aic_pwm_clock_rate())
    {
        return -RT_EIO;
    }
    /* Channel registers are accessible only with module and channel clocks on. */
    aic_write32(PWM_CTL, 1);
    aic_write32(PWM_CKCTL, aic_read32(PWM_CKCTL) | PWM_BIT);
    aic_write32(PWM_MCTL, aic_read32(PWM_MCTL) & ~PWM_BIT);
    return rt_device_pwm_register(&pwm, "pwm0", &pwm_ops, RT_NULL);
}
INIT_DEVICE_EXPORT(aic_pwm_init);
