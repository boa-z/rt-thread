/*
 * Copyright (c) 2026, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef AIC_DMA_COPY_H
#define AIC_DMA_COPY_H

#include <rtthread.h>

#define AIC_DMA_COPY_MAX_SEGMENTS 8U

struct aic_dma_copy_segment
{
    void *dst;
    const void *src;
    rt_size_t size;
};

/* Thread context only. Both regions must own complete, disjoint cache
 * lines in board RAM. Keep them exclusive until finish returns. Pass
 * zero ticks to cancel immediately. A timeout cancels the transfer.
 * -RT_EBUSY from finish means DMA has not stopped: retain both buffers
 * and retry finish with the same ticket. Other transfer errors leave
 * destination contents unspecified. */
rt_err_t aic_dma_copy_start(void *dst, const void *src, rt_size_t size, rt_uint32_t *ticket);

/* One finite chain uses one channel and one finish ticket. The segment
 * array is consumed during submission. Sources may be shared, but no
 * destination may intersect another destination or any source. The same
 * alignment, lifetime and cancellation rules apply to every segment. */
rt_err_t aic_dma_copyv_start(const struct aic_dma_copy_segment *segments, rt_size_t count, rt_uint32_t *ticket);
rt_err_t aic_dma_copy_finish(rt_uint32_t ticket, rt_int32_t timeout);

#endif
