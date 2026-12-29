/*
 * Copyright (c) 2026, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef __RISCV_THEAD_E907_H__
#define __RISCV_THEAD_E907_H__

#include <rthw.h>
#include <csr.h>

#define THEAD_E907_MEXSTATUS     0x7e1
#define THEAD_E907_SPUSHEN       (1UL << 16)
#define THEAD_E907_SPSWAPEN      (1UL << 17)

/* Call in M-mode with MIE clear and exclusive ownership of the local CLIC.
 * The software trap entry owns mscratch and requires an unswapped SP. */
rt_inline void thead_e907_prepare_clic(rt_ubase_t base)
{
    rt_uint32_t count = HWREG32(base + 0x04) & 0x1fff;

    csr_clear(THEAD_E907_MEXSTATUS, THEAD_E907_SPUSHEN | THEAD_E907_SPSWAPEN);

    /* Silence inherited enables before changing any trigger mode. The
     * interrupt adapter cannot mask individual sources until after init. */
    for (rt_uint32_t irq = 0; irq < count; ++irq)
    {
        HWREG8(base + 0x1001 + 4 * irq) = 0;
    }
}

#endif /* __RISCV_THEAD_E907_H__ */
