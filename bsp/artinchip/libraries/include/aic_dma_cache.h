/*
 * Copyright (c) 2026, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef AIC_DMA_CACHE_H
#define AIC_DMA_CACHE_H

#include <rtthread.h>
#include <rthw.h>
#include <cache.h>

/* The common RISC-V port uses a conservative 64-byte alignment. E907
 * maintenance instructions must still visit each physical 32-byte line. */
#ifdef AIC_SOC_D13X
#define AIC_CACHE_LINE 32U
#else
#define AIC_CACHE_LINE 64U
#endif

/* DMA buffers own every touched cache line, including any tail padding.
 * Keep these alignment checks at the DMA boundary. Other RT-Thread users
 * can pass unaligned ranges to the native cache hooks. */
rt_inline void aic_dma_clean(void *buffer, rt_size_t size)
{
    RT_ASSERT(!((rt_ubase_t)buffer & (AIC_CACHE_LINE - 1)));
    rt_hw_cpu_dcache_ops(RT_HW_CACHE_FLUSH, buffer, size);
}

rt_inline void aic_dma_prepare(void *buffer, rt_size_t size)
{
    RT_ASSERT(!((rt_ubase_t)buffer & (AIC_CACHE_LINE - 1)));
    rt_hw_cpu_dcache_clean_and_invalidate(buffer, size);
}

rt_inline void aic_dma_complete(void *buffer, rt_size_t size)
{
    RT_ASSERT(!((rt_ubase_t)buffer & (AIC_CACHE_LINE - 1)));
    rt_hw_cpu_dcache_ops(RT_HW_CACHE_INVALIDATE, buffer, size);
}

#endif
