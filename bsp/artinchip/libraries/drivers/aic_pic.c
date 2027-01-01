/*
 * Copyright (c) 2026, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtthread.h>
#include <rtdevice.h>
#include <drivers/ofw_fdt.h>
#include <drivers/pic.h>
#include <drivers/core/power.h>
#include "aic_soc.h"

extern const rt_uint8_t rt_hw_builtin_fdt[];

#ifdef AIC_SOC_D13X
#define IRQ_CONTROLLER "thead,e907-clic"
#define FIRST_IRQ      0
#else
#define IRQ_CONTROLLER "sifive,plic-1.0.0"
#define FIRST_IRQ      1
#endif

static struct rt_pic *controller;

int aic_irq_vector(int hwirq)
{
    if (!controller || hwirq < FIRST_IRQ || (rt_size_t)(hwirq - FIRST_IRQ) >= controller->irq_nr)
    {
        return -RT_EINVAL;
    }
    return rt_pic_find_irq(controller, hwirq - FIRST_IRQ)->irq;
}

void aic_pic_init(void)
{
    struct rt_ofw_node *np;

    if (rt_fdt_prefetch((void *)rt_hw_builtin_fdt) || rt_fdt_unflatten() || rt_pic_init())
    {
        goto fail;
    }
    np = rt_ofw_find_node_by_compatible(RT_NULL, IRQ_CONTROLLER);
    if (!np)
    {
        goto fail;
    }
    controller = rt_pic_dynamic_cast(rt_ofw_data(np));
    rt_ofw_node_put(np);
    /* The clock timer uses hardware IRQ 90 on both SoCs. */
    if (!controller || !controller->pirqs || !controller->ops->irq_map ||
        controller->irq_nr <= 90 - FIRST_IRQ || rt_pic_irq_init())
    {
        goto fail;
    }
    /* Resolve the linear domain before early UART and timer users run. */
    for (rt_size_t i = 0; i < controller->irq_nr; i++)
    {
        if (controller->ops->irq_map(controller, i + FIRST_IRQ, RT_IRQ_MODE_LEVEL_HIGH) < 0)
        {
            goto fail;
        }
    }
#if defined(AIC_SOC_D13X) || defined(BSP_USING_WDT)
    rt_dm_machine_reset = aic_machine_reset;
#endif
    return;

fail:
    RT_ASSERT(0);
    rt_hw_cpu_shutdown();
}
