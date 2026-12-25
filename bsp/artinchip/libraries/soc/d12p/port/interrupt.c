/*
 * Copyright (c) 2026, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rthw.h>
#include <csr.h>
#include <drivers/misc.h>
#include <board.h>

#define CSR_MEXSTATUS       0x7e1
#define MEXSTATUS_SPUSHEN   (1U << 16)
#define MEXSTATUS_SPSWAPEN  (1U << 17)

rt_ubase_t platform_get_clint_base(void)
{
    return AIC_CLINT_BASE;
}

rt_size_t platform_get_clint_size(void)
{
    return 0x10000;
}

rt_ubase_t platform_get_clic_base(void)
{
    return AIC_CLIC_BASE;
}

rt_size_t platform_get_clic_size(void)
{
    return 0x10000;
}

rt_ubase_t platform_get_clic_quirks(void)
{
    return RISCV_CLIC_QUIRK_MINTTHRESH;
}

void aic_interrupt_init(void)
{
    int irq;

    /* tinySPL enables hardware stacking and SP swap. New Common performs
     * both operations in software using mscratch. */
    csr_clear(CSR_MEXSTATUS, MEXSTATUS_SPUSHEN | MEXSTATUS_SPSWAPEN);

    /* E907 CLIC mode uses the aligned New Common trap entry for all IRQs.
     * Clear individual enables inherited from tinySPL before enabling MIE. */
    csr_set(CSR_TVEC, 3);
    rt_hw_interrupt_init();
    for (irq = 0; irq < MAX_HANDLERS; irq++)
    {
        rt_hw_interrupt_mask(irq);
    }
}
