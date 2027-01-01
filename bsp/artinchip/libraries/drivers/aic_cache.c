/*
 * Copyright (c) 2026, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "aic_dma_cache.h"
#include <opcode.h>

/* Both boards run in M-mode without Zicbom. Override the common RISC-V
 * weak range hooks with E907 physical or C906 virtual line operations. */
#ifdef AIC_SOC_D13X
#define CACHE_CLEAN      ".insn r 0x0b, 0, 1, x0, %0, x9"
#define CACHE_INVALIDATE ".insn r 0x0b, 0, 1, x0, %0, x10"
#define CACHE_FLUSH      ".insn r 0x0b, 0, 1, x0, %0, x11"
#define CACHE_SYNC       ".word 0x0190000b"
#else
/* clang-format off */
#define CACHE_CLEAN OPC_DCACHE_CVA(%0)
#define CACHE_INVALIDATE OPC_DCACHE_IVA(%0)
#define CACHE_FLUSH OPC_DCACHE_CIVA(%0)
#define CACHE_SYNC OPC_SYNC_S
/* clang-format on */
#endif

static void dcache_range(int ops, void *addr, rt_size_t size)
{
    rt_ubase_t first = (rt_ubase_t)addr;
    rt_ubase_t mask = AIC_CACHE_LINE - 1;
    rt_ubase_t last;

    if (!size || size - 1 > ~(rt_ubase_t)0 - first)
    {
        return;
    }
    /* Inclusive line addresses also handle a range ending at UINTPTR_MAX. */
    last = (first + size - 1) & ~mask;
    for (rt_ubase_t line = first & ~mask;; line += AIC_CACHE_LINE)
    {
        switch (ops)
        {
        case RT_HW_CACHE_FLUSH:
            __asm__ volatile(CACHE_CLEAN : : "r"(line) : "memory");
            break;
        case RT_HW_CACHE_INVALIDATE:
            __asm__ volatile(CACHE_INVALIDATE : : "r"(line) : "memory");
            break;
        case RT_HW_CACHE_FLUSH | RT_HW_CACHE_INVALIDATE:
            __asm__ volatile(CACHE_FLUSH : : "r"(line) : "memory");
            break;
        default:
            return;
        }
        if (line == last)
        {
            break;
        }
    }
    __asm__ volatile(CACHE_SYNC ::: "memory");
}

void rt_hw_cpu_dcache_ops(int ops, void *addr, int size)
{
    if (size > 0)
    {
        dcache_range(ops, addr, size);
    }
}

void rt_hw_cpu_dcache_clean_and_invalidate(void *addr, rt_size_t size)
{
    dcache_range(RT_HW_CACHE_FLUSH | RT_HW_CACHE_INVALIDATE, addr, size);
}
