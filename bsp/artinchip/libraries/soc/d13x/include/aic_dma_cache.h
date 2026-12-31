/*
 * Copyright (c) 2026, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef AIC_DMA_CACHE_H
#define AIC_DMA_CACHE_H

#include <rtthread.h>
#include <rthw.h>

/* E907 uses physical cache-line operations. DMA buffers must own every
 * line they touch. sync.s completes cache maintenance before handoff. */
#define AIC_CACHE_LINE 32U

/* Write back CPU-produced data without invalidating it. */
rt_inline void aic_dma_clean(void *buffer, rt_size_t size)
{
    rt_uint64_t addr = (rt_ubase_t)buffer;
    rt_uint64_t end = (rt_uint64_t)addr + size;

    RT_ASSERT(!(addr & (AIC_CACHE_LINE - 1)));
    for (; addr < end; addr += AIC_CACHE_LINE)
    {
        __asm__ volatile(".insn r 0x0b, 0, 1, x0, %0, x9" :: "r"((rt_ubase_t)addr) : "memory");
    }
    __asm__ volatile(".word 0x0190000b" ::: "memory");
}

rt_inline void aic_dma_prepare(void *buffer, rt_size_t size)
{
    rt_uint64_t addr = (rt_ubase_t)buffer;
    rt_uint64_t end = (rt_uint64_t)addr + size;

    RT_ASSERT(!(addr & (AIC_CACHE_LINE - 1)));
    for (; addr < end; addr += AIC_CACHE_LINE)
    {
        __asm__ volatile(".insn r 0x0b, 0, 1, x0, %0, x11" :: "r"((rt_ubase_t)addr) : "memory");
    }
    __asm__ volatile(".word 0x0190000b" ::: "memory");
}

rt_inline void aic_dma_complete(void *buffer, rt_size_t size)
{
    rt_uint64_t addr = (rt_ubase_t)buffer;
    rt_uint64_t end = (rt_uint64_t)addr + size;

    RT_ASSERT(!(addr & (AIC_CACHE_LINE - 1)));
    for (; addr < end; addr += AIC_CACHE_LINE)
    {
        __asm__ volatile(".insn r 0x0b, 0, 1, x0, %0, x10" :: "r"((rt_ubase_t)addr) : "memory");
    }
    __asm__ volatile(".word 0x0190000b" ::: "memory");
}

#endif
