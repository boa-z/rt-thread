/*
 * Copyright (c) 2026, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Native RT-Thread pin driver for D13x and D21x GPIO controllers.
 */

#include <rtdevice.h>
#include <rthw.h>
#include <interrupt.h>
#include <drivers/misc.h>
#ifdef RT_USING_DM
#include <drivers/ofw_irq.h>
#include "dev_pin_dm.h"
#endif

#include "aic_gpio_reg.h"
#include "aic_soc.h"

#define AIC_GPIO_PIN_COUNT (AIC_GPIO_GROUP_COUNT * AIC_GPIO_PINS_PER_GROUP)

/* The pin controller has no open-drain control bit. Track open-drain
 * pins and emulate them by driving low or releasing the pin as an input. */
static rt_uint32_t aic_gpio_od[AIC_GPIO_GROUP_COUNT];

static rt_bool_t aic_gpio_valid_pin(rt_base_t pin)
{
    return pin >= 0 && pin < AIC_GPIO_PIN_COUNT;
}

static rt_ubase_t aic_gpio_pin_cfg(rt_base_t pin)
{
    rt_uint32_t group = (rt_uint32_t)pin / AIC_GPIO_PINS_PER_GROUP;
    rt_uint32_t number = (rt_uint32_t)pin % AIC_GPIO_PINS_PER_GROUP;

    return AIC_GPIO_BASE + group * AIC_GPIO_GROUP_STRIDE +
           AIC_GPIO_PIN_CFG_OFFSET + number * sizeof(rt_uint32_t);
}

static rt_ubase_t aic_gpio_group_reg(rt_base_t pin, rt_uint32_t offset)
{
    rt_uint32_t group = (rt_uint32_t)pin / AIC_GPIO_PINS_PER_GROUP;

    return AIC_GPIO_BASE + group * AIC_GPIO_GROUP_STRIDE + offset;
}

static void aic_gpio_set_direction(rt_base_t pin, rt_uint32_t direction)
{
    rt_uint32_t value;

    value = aic_read32(aic_gpio_pin_cfg(pin));
    value &= ~AIC_GPIO_PIN_DIR_MASK;
    value |= direction << AIC_GPIO_PIN_DIR_SHIFT;
    aic_write32(aic_gpio_pin_cfg(pin), value);
}

static void aic_gpio_mode(struct rt_device *device, rt_base_t pin,
                          rt_uint8_t mode)
{
    rt_uint32_t value;
    rt_uint32_t pull;
    rt_uint32_t direction;
    rt_uint32_t group;
    rt_uint32_t bit;
    rt_base_t level;

    (void)device;
    if (!aic_gpio_valid_pin(pin))
    {
        return;
    }

    switch (mode)
    {
    case PIN_MODE_INPUT:
        pull = AIC_GPIO_PIN_PULL_NONE;
        direction = AIC_GPIO_PIN_DIR_INPUT;
        break;
    case PIN_MODE_INPUT_PULLUP:
        pull = AIC_GPIO_PIN_PULL_UP;
        direction = AIC_GPIO_PIN_DIR_INPUT;
        break;
    case PIN_MODE_INPUT_PULLDOWN:
        pull = AIC_GPIO_PIN_PULL_DOWN;
        direction = AIC_GPIO_PIN_DIR_INPUT;
        break;
    case PIN_MODE_OUTPUT:
        pull = AIC_GPIO_PIN_PULL_NONE;
        direction = AIC_GPIO_PIN_DIR_OUTPUT;
        break;
    case PIN_MODE_OUTPUT_OD:
        pull = AIC_GPIO_PIN_PULL_NONE;
        direction = AIC_GPIO_PIN_DIR_INPUT;
        break;
    default:
        return;
    }

    group = (rt_uint32_t)pin / AIC_GPIO_PINS_PER_GROUP;
    bit = 1U << ((rt_uint32_t)pin % AIC_GPIO_PINS_PER_GROUP);

    level = rt_hw_interrupt_disable();
    value = aic_read32(aic_gpio_pin_cfg(pin));
    value &= ~(AIC_GPIO_PIN_FUNC_MASK | AIC_GPIO_PIN_DRIVE_MASK |
               AIC_GPIO_PIN_PULL_MASK |
               AIC_GPIO_PIN_DIR_MASK);
    value |= 1U | (3U << AIC_GPIO_PIN_DRIVE_SHIFT) |
             (pull << AIC_GPIO_PIN_PULL_SHIFT) |
             (direction << AIC_GPIO_PIN_DIR_SHIFT);
    aic_write32(aic_gpio_pin_cfg(pin), value);
    if (mode == PIN_MODE_OUTPUT_OD)
    {
        aic_gpio_od[group] |= bit;
    }
    else
    {
        aic_gpio_od[group] &= ~bit;
    }
    rt_hw_interrupt_enable(level);
}

static void aic_gpio_write(struct rt_device *device, rt_base_t pin,
                           rt_uint8_t value)
{
    rt_uint32_t group;
    rt_uint32_t bit;
    rt_base_t level;

    (void)device;
    if (!aic_gpio_valid_pin(pin))
    {
        return;
    }

    group = (rt_uint32_t)pin / AIC_GPIO_PINS_PER_GROUP;
    bit = 1U << ((rt_uint32_t)pin % AIC_GPIO_PINS_PER_GROUP);

    level = rt_hw_interrupt_disable();
    if (aic_gpio_od[group] & bit)
    {
        if (value == PIN_LOW)
        {
            aic_write32(aic_gpio_group_reg(pin,
                                           AIC_GPIO_OUT_CLR_OFFSET),
                        bit);
            aic_gpio_set_direction(pin, AIC_GPIO_PIN_DIR_OUTPUT);
        }
        else
        {
            aic_gpio_set_direction(pin, AIC_GPIO_PIN_DIR_INPUT);
        }
    }
    else
    {
        aic_write32(aic_gpio_group_reg(pin,
                                       value == PIN_LOW ? AIC_GPIO_OUT_CLR_OFFSET : AIC_GPIO_OUT_SET_OFFSET),
                    bit);
    }
    rt_hw_interrupt_enable(level);
}

static rt_ssize_t aic_gpio_read(struct rt_device *device, rt_base_t pin)
{
    rt_uint32_t bit;

    (void)device;
    if (!aic_gpio_valid_pin(pin))
    {
        return -RT_EINVAL;
    }

    bit = 1U << ((rt_uint32_t)pin % AIC_GPIO_PINS_PER_GROUP);
    return (aic_read32(aic_gpio_group_reg(pin, AIC_GPIO_IN_STAT_OFFSET)) & bit) ? PIN_HIGH : PIN_LOW;
}

static rt_base_t aic_gpio_pin_get(const char *name)
{
    rt_base_t group;
    rt_base_t pin = 0;
    const char *cursor;

    if (name == RT_NULL || name[0] != 'P' || name[1] < 'A' ||
        name[1] >= 'A' + AIC_GPIO_GROUP_COUNT || name[2] != '.')
    {
        return -RT_EINVAL;
    }

    cursor = name + 3;
    if (*cursor < '0' || *cursor > '9')
    {
        return -RT_EINVAL;
    }
    while (*cursor >= '0' && *cursor <= '9')
    {
        pin = pin * 10 + (*cursor - '0');
        if (pin >= AIC_GPIO_PINS_PER_GROUP)
        {
            return -RT_EINVAL;
        }
        cursor++;
    }
    if (*cursor != '\0')
    {
        return -RT_EINVAL;
    }

    group = name[1] - 'A';
    return group * AIC_GPIO_PINS_PER_GROUP + pin;
}

/* IRQ mode is part of PIN_CFG, independent
 * of the group enable mask. Each group shares one level-sensitive IRQ. */
struct aic_gpio_irq
{
    void (*handler)(void *);
    void *args;
};

/* A callback may disable and reattach another pin from the same bank.
 * Cancel its captured event before the replacement handler can run. */
static rt_uint32_t dispatch_pending[AIC_GPIO_IRQ_GROUPS];
static struct aic_gpio_irq pin_irqs[AIC_GPIO_IRQ_GROUPS * AIC_GPIO_PINS_PER_GROUP];

static rt_err_t aic_gpio_attach(struct rt_device *device, rt_base_t pin, rt_uint8_t mode,
                                void (*handler)(void *), void *args)
{
    static const rt_uint8_t modes[] = {
        [PIN_IRQ_MODE_FALLING] = 0,
        [PIN_IRQ_MODE_RISING] = 1,
        [PIN_IRQ_MODE_LOW_LEVEL] = 2,
        [PIN_IRQ_MODE_HIGH_LEVEL] = 3,
        [PIN_IRQ_MODE_RISING_FALLING] = 4,
    };
    rt_base_t level;
    rt_uint32_t cfg;

    if ((rt_ubase_t)pin >= RT_ARRAY_SIZE(pin_irqs) || !handler || mode >= RT_ARRAY_SIZE(modes))
    {
        return -RT_EINVAL;
    }
    level = rt_hw_interrupt_disable();
    if (pin_irqs[pin].handler)
    {
        rt_hw_interrupt_enable(level);
        return -RT_EBUSY;
    }
    cfg = aic_read32(aic_gpio_pin_cfg(pin)) & ~AIC_GPIO_PIN_IRQ_MASK;
    aic_write32(aic_gpio_pin_cfg(pin), cfg | (modes[mode] << AIC_GPIO_PIN_IRQ_SHIFT));
    pin_irqs[pin].args = args;
    pin_irqs[pin].handler = handler;
    rt_hw_interrupt_enable(level);
    return RT_EOK;
}

static rt_err_t aic_gpio_irq_enable(struct rt_device *device, rt_base_t pin, rt_uint8_t enabled)
{
    rt_ubase_t reg;
    rt_uint32_t bit, mask;
    rt_base_t level;

    if ((rt_ubase_t)pin >= RT_ARRAY_SIZE(pin_irqs) || enabled > PIN_IRQ_ENABLE)
    {
        return -RT_EINVAL;
    }
    level = rt_hw_interrupt_disable();
    if (enabled && !pin_irqs[pin].handler)
    {
        rt_hw_interrupt_enable(level);
        return -RT_EINVAL;
    }
    reg = aic_gpio_group_reg(pin, AIC_GPIO_IRQ_EN_OFFSET);
    bit = 1U << (pin % AIC_GPIO_PINS_PER_GROUP);
    mask = aic_read32(reg);
    if (enabled && !(mask & bit))
    {
        aic_write32(aic_gpio_group_reg(pin, AIC_GPIO_IRQ_STA_OFFSET), bit);
        aic_write32(reg, mask | bit);
    }
    else if (!enabled)
    {
        aic_write32(reg, mask & ~bit);
        dispatch_pending[pin / AIC_GPIO_PINS_PER_GROUP] &= ~bit;
    }
    rt_hw_interrupt_enable(level);
    return RT_EOK;
}

static rt_err_t aic_gpio_detach(struct rt_device *device, rt_base_t pin)
{
    rt_base_t level;

    if ((rt_ubase_t)pin >= RT_ARRAY_SIZE(pin_irqs))
    {
        return -RT_EINVAL;
    }
    level = rt_hw_interrupt_disable();
    aic_gpio_irq_enable(device, pin, PIN_IRQ_DISABLE);
    pin_irqs[pin].handler = RT_NULL;
    pin_irqs[pin].args = RT_NULL;
    rt_hw_interrupt_enable(level);
    return RT_EOK;
}

static void aic_gpio_isr(int vector, void *param)
{
    rt_ubase_t group = (rt_ubase_t)param;
    rt_ubase_t base = AIC_GPIO_BASE + group * AIC_GPIO_GROUP_STRIDE;
    rt_uint32_t *pending = &dispatch_pending[group];

    /* Clear the captured edges before callbacks can generate new ones. */
    *pending = aic_read32(base + AIC_GPIO_IRQ_STA_OFFSET);
    aic_write32(base + AIC_GPIO_IRQ_STA_OFFSET, *pending);
    /* A callback may enable another pin whose old status was captured.
     * Only dispatch pins enabled at entry. Disable/detach cancels pending bits. */
    *pending &= aic_read32(base + AIC_GPIO_IRQ_EN_OFFSET);
    while (*pending)
    {
        unsigned int offset = __builtin_ctz(*pending);
        struct aic_gpio_irq *irq = &pin_irqs[group * AIC_GPIO_PINS_PER_GROUP + offset];

        *pending &= *pending - 1;
        if (irq->handler)
        {
            irq->handler(irq->args);
        }
    }
}

#ifdef RT_USING_DM
/* <bank offset flags>, with bank A numbered zero. */
static rt_ssize_t aic_gpio_parse(struct rt_device *device, struct rt_ofw_cell_args *args, rt_uint32_t *flags)
{
    if (args->args_count != 3 || args->args[0] >= AIC_GPIO_GROUP_COUNT ||
        args->args[1] >= AIC_GPIO_PINS_PER_GROUP)
    {
        return -RT_EINVAL;
    }
    if (flags)
    {
        *flags = args->args[2];
    }
    return args->args[0] * AIC_GPIO_PINS_PER_GROUP + args->args[1];
}
#endif

static const struct rt_pin_ops aic_gpio_ops = {
#ifdef RT_USING_DM
    .pin_parse = aic_gpio_parse,
#endif
    .pin_attach_irq = aic_gpio_attach,
    .pin_detach_irq = aic_gpio_detach,
    .pin_irq_enable = aic_gpio_irq_enable,
    .pin_mode = aic_gpio_mode,
    .pin_write = aic_gpio_write,
    .pin_read = aic_gpio_read,
    .pin_get = aic_gpio_pin_get,
};

static void aic_gpio_irq_init(void)
{
    for (rt_ubase_t group = 0; group < AIC_GPIO_IRQ_GROUPS; group++)
    {
        rt_ubase_t base = AIC_GPIO_BASE + group * AIC_GPIO_GROUP_STRIDE;
        int irq = AIC_IRQ_VECTOR(AIC_GPIO_IRQ(group));

        aic_write32(base + AIC_GPIO_IRQ_EN_OFFSET, 0);
        aic_write32(base + AIC_GPIO_IRQ_STA_OFFSET, RT_UINT32_MAX);
        rt_hw_interrupt_install(irq, aic_gpio_isr, (void *)group, "gpio");
        /* Callbacks can disable their own pin. Keep the parent unmasked
         * through interrupt completion and gate individual pins in IRQ_EN. */
        rt_hw_interrupt_umask(irq);
    }
}

#ifdef RT_USING_DM
static rt_err_t aic_gpio_probe(struct rt_platform_device *pdev)
{
    static struct rt_device_pin gpio;
    struct rt_ofw_node *np = pdev->parent.ofw_node;
    rt_uint64_t base, size;
    rt_uint32_t cells;
    rt_err_t err;

    if (gpio.parent.ofw_node)
    {
        return -RT_EBUSY;
    }
    if (rt_ofw_get_address(np, 0, &base, &size) || base != AIC_GPIO_BASE ||
        size < AIC_GPIO_GROUP_COUNT * AIC_GPIO_GROUP_STRIDE ||
        !rt_ofw_prop_read_bool(np, "gpio-controller") ||
        rt_ofw_prop_read_u32(np, "#gpio-cells", &cells) || cells != 3)
    {
        return -RT_EINVAL;
    }

    /* Check all bank routes before publishing the pin range or enabling IRQs. */
    for (rt_size_t group = 0; group < AIC_GPIO_IRQ_GROUPS; group++)
    {
        struct rt_ofw_cell_args args;
        int irq;

        if (rt_ofw_parse_irq_cells(np, group, &args))
        {
            return -RT_EINVAL;
        }
        if (!args.args_count || args.args[0] != AIC_GPIO_IRQ(group) ||
            !rt_ofw_prop_read_bool(args.data, "interrupt-controller"))
        {
            rt_ofw_node_put(args.data);
            return -RT_EINVAL;
        }
        irq = rt_ofw_map_irq(&args);
        if (irq < 0 || irq != AIC_IRQ_VECTOR(AIC_GPIO_IRQ(group)))
        {
            return -RT_EINVAL;
        }
    }

    gpio.ops = &aic_gpio_ops;
    err = pin_api_init(&gpio, AIC_GPIO_PIN_COUNT);
    if (err != RT_EOK)
    {
        return err;
    }
    aic_gpio_irq_init();
    gpio.parent.ofw_node = np;
    pdev->parent.user_data = &gpio;
    rt_dm_dev_bind_fwdata(&pdev->parent, RT_NULL, &gpio);
    return RT_EOK;
}

static const struct rt_ofw_node_id aic_gpio_ids[] = {
#ifdef AIC_SOC_D13X
    { .compatible = "artinchip,d133-gpio" },
#else
    { .compatible = "artinchip,d213-gpio" },
#endif
    { /* sentinel */ },
};

static struct rt_platform_driver aic_gpio_driver = {
    .name = "aic-gpio",
    .ids = aic_gpio_ids,
    .probe = aic_gpio_probe,
};
#endif

static int aic_gpio_init(void)
{
#ifdef RT_USING_DM
    return rt_platform_driver_register(&aic_gpio_driver);
#else
    rt_err_t err = rt_device_pin_register("gpio", &aic_gpio_ops, RT_NULL);

    if (err != RT_EOK)
    {
        return err;
    }
    aic_gpio_irq_init();
    return RT_EOK;
#endif
}
/* Make pin lookups available to device-level consumers such as the LCD. */
INIT_PREV_EXPORT(aic_gpio_init);
