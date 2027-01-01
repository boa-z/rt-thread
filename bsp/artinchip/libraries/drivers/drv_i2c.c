/*
 * Copyright (c) 2026, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtdevice.h>
#include <drivers/misc.h>
#include <riscv_timer.h>
#include "aic_soc.h"

/* D21x User Manual, 11.5.6. Interrupt status is polled even when masked. */
#define I2C_CTL       0x00
#define I2C_TARGET    0x04
#define I2C_DATA      0x10
#define I2C_SS_HIGH   0x20
#define I2C_SS_LOW    0x24
#define I2C_FS_HIGH   0x28
#define I2C_FS_LOW    0x2c
#define I2C_SDA_HOLD  0x30
#define I2C_IRQ_MASK  0x38
#define I2C_IRQ_CLEAR 0x3c
#define I2C_IRQ_RAW   0x40
#define I2C_ENABLE    0x48
#define I2C_ENABLED   0x4c
#define I2C_STATUS    0x50
#define I2C_ABORT_SRC 0x54
#define I2C_SPIKE_LEN 0xb0

#define CTL_MASTER      (1U << 0)
#define CTL_SLAVE_OFF   (1U << 1)
#define CTL_STANDARD    (1U << 4)
#define CTL_FAST        (2U << 4)
#define CTL_RESTART     (1U << 6)
#define DATA_READ       (1U << 8)
#define DATA_STOP       (1U << 9)
#define DATA_RESTART    (1U << 10)
#define IRQ_ABORT       (1U << 6)
#define ARB_LOST        (1U << 12)
#define IRQ_STOP        (1U << 9)
#define STATUS_TX_SPACE (1U << 1)
#define STATUS_RX_DATA  (1U << 3)
#define ENABLE_ON       (1U << 0)
#define ENABLE_ABORT    (1U << 1)
#define I2C_TIMEOUT     (AIC_CLINT_FREQ / 20U) /* 50 ms per FIFO or bus event */

struct aic_i2c
{
    struct rt_i2c_bus_device bus;
    rt_ubase_t base;
    const char *name;
};

static struct aic_i2c controllers[] = {
#ifdef BSP_USING_I2C0
    { .base = AIC_I2C_BASE(0), .name = "i2c0" },
#endif
#ifdef BSP_USING_I2C1
    { .base = AIC_I2C_BASE(1), .name = "i2c1" },
#endif
#ifdef BSP_USING_I2C2
    { .base = AIC_I2C_BASE(2), .name = "i2c2" },
#endif
#ifdef BSP_USING_I2C3
    { .base = AIC_I2C_BASE(3), .name = "i2c3" },
#endif
};

static rt_err_t i2c_enable(rt_ubase_t base, rt_uint32_t enable)
{
    rt_uint64_t start = riscv_timer_rdtime();

    aic_write32(base + I2C_ENABLE, enable);
    while ((aic_read32(base + I2C_ENABLED) & ENABLE_ON) != enable)
    {
        if (riscv_timer_rdtime() - start >= I2C_TIMEOUT)
        {
            return -RT_ETIMEOUT;
        }
    }
    return RT_EOK;
}

static rt_err_t i2c_wait(rt_ubase_t base, rt_uint32_t reg, rt_uint32_t mask)
{
    rt_uint64_t start = riscv_timer_rdtime();

    do
    {
        rt_uint32_t status = aic_read32(base + reg);

        if (aic_read32(base + I2C_IRQ_RAW) & IRQ_ABORT)
        {
            return (aic_read32(base + I2C_ABORT_SRC) & ARB_LOST) ? -RT_EBUSY : -RT_EIO;
        }
        if (status & mask)
        {
            return RT_EOK;
        }
    } while (riscv_timer_rdtime() - start < I2C_TIMEOUT);
    return -RT_ETIMEOUT;
}

static rt_err_t i2c_message(rt_ubase_t base, struct rt_i2c_msg *msg,
                            rt_bool_t restart, rt_bool_t last)
{
    rt_uint32_t i;
    rt_err_t ret;

    for (i = 0; i < msg->len; i++)
    {
        rt_uint32_t cmd = (msg->flags & RT_I2C_RD) ? DATA_READ : msg->buf[i];

        if (i == 0 && restart)
        {
            cmd |= DATA_RESTART;
        }
        if (last && i + 1 == msg->len)
        {
            cmd |= DATA_STOP;
        }
        ret = i2c_wait(base, I2C_STATUS, STATUS_TX_SPACE);
        if (ret != RT_EOK)
        {
            return ret;
        }
        aic_write32(base + I2C_DATA, cmd);
        if (msg->flags & RT_I2C_RD)
        {
            /* Keep one read outstanding so the receive FIFO cannot overflow. */
            ret = i2c_wait(base, I2C_STATUS, STATUS_RX_DATA);
            if (ret != RT_EOK)
            {
                return ret;
            }
            msg->buf[i] = (rt_uint8_t)aic_read32(base + I2C_DATA);
        }
    }
    return RT_EOK;
}

/* The I2C core holds the bus mutex and updates max_hz between transfers.
 * Program timing only while disabled. Round up to respect the requested
 * ceiling, including the fast-mode minimum low time of 1.3 us. */
static rt_err_t i2c_set_timing(struct aic_i2c *dev)
{
    struct rt_i2c_configuration *cfg = &dev->bus.config;
    rt_ubase_t base = dev->base;
    rt_uint32_t hz = cfg->max_hz;
    rt_uint32_t cycles, low, high;
    rt_bool_t fast;

    if (hz < 200)
    {
        return -RT_EINVAL;
    }
    if (hz > 400000)
    {
        hz = 400000;
    }
    cycles = (24000000U + hz - 1) / hz;
    low = (cycles + 1) / 2;
    fast = hz > 100000;
    if (fast && low < 32)
    {
        low = 32;
    }
    high = cycles - low;
    /* APB1 at 24 MHz. HCNT + spike + 8 and LCNT + 1. */
    aic_write32(base + I2C_CTL, CTL_MASTER | CTL_SLAVE_OFF | CTL_RESTART | (fast ? CTL_FAST : CTL_STANDARD));
    aic_write32(base + (fast ? I2C_FS_HIGH : I2C_SS_HIGH), high - 11);
    aic_write32(base + (fast ? I2C_FS_LOW : I2C_SS_LOW), low - 1);
    cfg->usage_freq = 24000000U / cycles;
    return RT_EOK;
}

static rt_ssize_t i2c_xfer(struct rt_i2c_bus_device *bus, struct rt_i2c_msg msgs[],
                           rt_uint32_t num)
{
    struct aic_i2c *dev = rt_container_of(bus, struct aic_i2c, bus);
    rt_ubase_t base = dev->base;
    rt_uint32_t i;
    rt_err_t ret;
    rt_err_t disable_ret;

    if (!num || !msgs || msgs[0].addr > 0x7f || (msgs[num - 1].flags & RT_I2C_NO_STOP))
    {
        return -RT_EINVAL;
    }
    /* TAR is writable only while disabled. Validate the whole transaction first. */
    for (i = 0; i < num; i++)
    {
        if (!msgs[i].len || !msgs[i].buf || msgs[i].addr != msgs[0].addr ||
            (msgs[i].flags & ~(RT_I2C_RD | RT_I2C_NO_START | RT_I2C_NO_STOP)))
        {
            return -RT_EINVAL;
        }
        if ((msgs[i].flags & RT_I2C_NO_START) &&
            (i == 0 || ((msgs[i].flags ^ msgs[i - 1].flags) & RT_I2C_RD)))
        {
            return -RT_EINVAL;
        }
    }

    ret = i2c_enable(base, 0);
    if (ret != RT_EOK)
    {
        return ret;
    }
    aic_write32(base + I2C_IRQ_CLEAR, IRQ_ABORT | IRQ_STOP);
    ret = i2c_set_timing(dev);
    if (ret != RT_EOK)
    {
        return ret;
    }
    aic_write32(base + I2C_TARGET, msgs[0].addr);
    ret = i2c_enable(base, ENABLE_ON);
    for (i = 0; i < num && ret == RT_EOK; i++)
    {
        ret = i2c_message(base, &msgs[i], i && !(msgs[i].flags & RT_I2C_NO_START), i + 1 == num);
    }
    if (ret == RT_EOK)
    {
        ret = i2c_wait(base, I2C_IRQ_RAW, IRQ_STOP);
    }
    if (ret == -RT_ETIMEOUT && (aic_read32(base + I2C_ENABLED) & ENABLE_ON))
    {
        rt_uint64_t start = riscv_timer_rdtime();

        /* ABORT self-clears after STOP and TX FIFO flush. Keep the master
         * enabled until then, but bound recovery if SCL is held low. */
        aic_write32(base + I2C_ENABLE, ENABLE_ON | ENABLE_ABORT);
        while (aic_read32(base + I2C_ENABLE) & ENABLE_ABORT)
        {
            if (riscv_timer_rdtime() - start >= I2C_TIMEOUT)
            {
                break;
            }
        }
    }
    disable_ret = i2c_enable(base, 0);
    aic_write32(base + I2C_IRQ_CLEAR, IRQ_ABORT | IRQ_STOP);
    if (ret != RT_EOK)
    {
        return ret;
    }
    return disable_ret == RT_EOK ? (rt_ssize_t)num : disable_ret;
}

static const struct rt_i2c_bus_device_ops i2c_ops = {
    .master_xfer = i2c_xfer,
};

static rt_err_t i2c_register(struct aic_i2c *dev, rt_uint32_t max_hz)
{
    rt_ubase_t base = dev->base;
    rt_err_t ret = i2c_enable(base, 0);

    if (ret != RT_EOK)
    {
        return ret;
    }
    aic_write32(base + I2C_IRQ_MASK, 0);
    aic_write32(base + I2C_SPIKE_LEN, 3);
    aic_write32(base + I2C_SDA_HOLD, 8);
    dev->bus.ops = &i2c_ops;
    dev->bus.config.max_hz = max_hz;
    ret = i2c_set_timing(dev);
    if (ret != RT_EOK)
    {
        return ret;
    }
    return rt_i2c_bus_device_register(&dev->bus, dev->name);
}

#ifdef RT_USING_DM
static rt_err_t aic_i2c_probe(struct rt_platform_device *pdev)
{
    struct rt_ofw_node *np = pdev->parent.ofw_node;
    int index = rt_ofw_get_alias_id(np, "i2c");
    rt_uint64_t base, size;

    /* Clocks and pins are configured only for the board-selected ports. */
    if (index < 0 || index > 3 || rt_ofw_get_address(np, 0, &base, &size) ||
        base != AIC_I2C_BASE(index) || size < I2C_SPIKE_LEN + sizeof(rt_uint32_t))
    {
        return -RT_EINVAL;
    }
    for (rt_size_t i = 0; i < RT_ARRAY_SIZE(controllers); i++)
    {
        struct aic_i2c *dev = &controllers[i];
        struct i2c_timings timings;
        rt_err_t ret;

        if (dev->base != base)
        {
            continue;
        }
        ret = i2c_timings_ofw_parse(np, &timings, RT_TRUE);
        if (ret != RT_EOK)
        {
            return ret;
        }
        /* The I2C core scans child nodes during bus registration. */
        dev->bus.parent.ofw_node = np;
        ret = i2c_register(dev, timings.bus_freq_hz);
        if (ret != RT_EOK)
        {
            dev->bus.parent.ofw_node = RT_NULL;
            return ret;
        }
        pdev->parent.user_data = &dev->bus;
        rt_dm_dev_bind_fwdata(&pdev->parent, RT_NULL, &dev->bus);
        return RT_EOK;
    }
    return -RT_ENOSYS;
}

static const struct rt_ofw_node_id aic_i2c_ids[] = {
    { .compatible = "artinchip,d133-i2c" },
    { .compatible = "artinchip,d213-i2c" },
    { /* sentinel */ },
};

static struct rt_platform_driver aic_i2c_driver = {
    .name = "aic-i2c",
    .ids = aic_i2c_ids,
    .probe = aic_i2c_probe,
};
RT_PLATFORM_DRIVER_EXPORT(aic_i2c_driver);
#else
static int aic_i2c_init(void)
{
    rt_err_t result = RT_EOK;

    /* A stuck controller must not prevent registration of unrelated buses. */
    for (rt_size_t i = 0; i < RT_ARRAY_SIZE(controllers); i++)
    {
        rt_err_t ret = i2c_register(&controllers[i], 100000);
        if (ret != RT_EOK)
        {
            rt_kprintf("%s registration failed (%d)\n", controllers[i].name, ret);
            if (result == RT_EOK)
            {
                result = ret;
            }
        }
    }
    return result;
}
INIT_DEVICE_EXPORT(aic_i2c_init);
#endif
