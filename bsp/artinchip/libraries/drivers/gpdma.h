/*
 * Copyright (c) 2026, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef AIC_GPDMA_H
#define AIC_GPDMA_H

#include "aic_dma_cache.h"

/* Luban-Lite sys/d13x and sys/d21x aic_dma_id.h use different RAM ports. */
#ifdef AIC_SOC_D13X
#define DMA_RAM_PORT 0U
#else
#define DMA_RAM_PORT 1U
#endif
#define DMA_SRC_RAM       DMA_RAM_PORT
#define DMA_DST_RAM       (DMA_RAM_PORT << 16)
#define DMA_CHANNEL_COUNT 8U
#define DMA_SHARED_FIRST  3U
#define DMA_LENGTH_LIMIT  (1U << 25)
#define DMA_SRC_REQUEST   (1U << 2)
#define DMA_DST_REQUEST   (1U << 3)
#define DMA_END_OF_CHAIN  0xfffff800U

struct dma_task
{
    rt_uint32_t cfg;
    rt_uint32_t src;
    rt_uint32_t dst;
    rt_uint32_t len;
    rt_uint32_t delay;
    rt_uint32_t next;
    rt_uint8_t padding[AIC_CACHE_LINE - 24];
};

typedef void (*aic_dma_callback_t)(rt_uint32_t index, rt_err_t result);

/* Shared channels stay reserved from descriptor preparation until the
 * client has finished cache maintenance. Allocation never blocks. */
int aic_dma_acquire(void);
void aic_dma_release(rt_uint32_t index);
rt_bool_t aic_dma_active(rt_uint32_t index);
rt_uint32_t aic_dma_remaining(rt_uint32_t index);
rt_uint32_t aic_dma_completed(rt_uint32_t index);
void aic_dma_cancel(rt_uint32_t index);
/* Finite lists signal once at the end. Rings signal after each period. */
rt_err_t aic_dma_start(rt_uint32_t index, const struct dma_task *task, rt_uint32_t mode, aic_dma_callback_t callback);
rt_err_t aic_dma_start_cyclic(rt_uint32_t index, const struct dma_task *task, rt_uint32_t mode, aic_dma_callback_t callback);
rt_err_t aic_dma_stop(rt_uint32_t index);

#endif
