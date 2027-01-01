/*
 * Copyright (c) 2026, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <ipc/completion.h>
#include "gpdma.h"
#include "aic_dma_copy.h"

#define COPY_CONFIG (DMA_SRC_RAM | DMA_DST_RAM | (3U << 6) | (3U << 22) | (2U << 9) | (2U << 25))

struct copy_job
{
    rt_align(AIC_CACHE_LINE) struct dma_task tasks[AIC_DMA_COPY_MAX_SEGMENTS];
    rt_size_t count;
    struct rt_completion done;
    rt_uint32_t ticket;
    volatile rt_err_t result;
    rt_bool_t finishing;
    rt_bool_t stopping;
};

static struct copy_job jobs[DMA_CHANNEL_COUNT - DMA_SHARED_FIRST];
static rt_uint32_t generation;
extern char __heap_end[];

static void copy_done(rt_uint32_t index, rt_err_t result)
{
    struct copy_job *job = &jobs[index - DMA_SHARED_FIRST];

    job->result = result;
    rt_completion_done(&job->done);
}

static rt_bool_t overlaps(const void *a, rt_size_t len_a, const void *b, rt_size_t len_b)
{
    rt_ubase_t x = (rt_ubase_t)a;
    rt_ubase_t y = (rt_ubase_t)b;

    return x < y ? y - x < len_a : x - y < len_b;
}

static rt_bool_t valid_segments(const struct aic_dma_copy_segment *segments, rt_size_t count,
                                const rt_uint32_t *ticket)
{
    rt_ubase_t end = (rt_ubase_t)__heap_end;

    if (!segments || !count || count > AIC_DMA_COPY_MAX_SEGMENTS || !ticket ||
        ((rt_ubase_t)ticket & (sizeof(*ticket) - 1)))
    {
        return RT_FALSE;
    }
    for (rt_size_t i = 0; i < count; i++)
    {
        const struct aic_dma_copy_segment *seg = &segments[i];
        rt_ubase_t from = (rt_ubase_t)seg->src;
        rt_ubase_t to = (rt_ubase_t)seg->dst;
        rt_size_t size = seg->size;

        if (!size || size >= DMA_LENGTH_LIMIT || ((from | to | size) & (AIC_CACHE_LINE - 1)) ||
            from < 0x40000000UL || to < 0x40000000UL || from > end - size || to > end - size ||
            overlaps(seg->src, size, ticket, sizeof(*ticket)) ||
            overlaps(seg->dst, size, ticket, sizeof(*ticket)))
        {
            return RT_FALSE;
        }
        for (rt_size_t j = 0; j < count; j++)
        {
            if (overlaps(seg->dst, size, segments[j].src, segments[j].size) ||
                (i != j && overlaps(seg->dst, size, segments[j].dst, segments[j].size)))
            {
                return RT_FALSE;
            }
        }
    }
    return RT_TRUE;
}

rt_err_t aic_dma_copy_start(void *dst, const void *src, rt_size_t size, rt_uint32_t *ticket)
{
    const struct aic_dma_copy_segment segment = { dst, src, size };

    return aic_dma_copyv_start(&segment, 1, ticket);
}

rt_err_t aic_dma_copyv_start(const struct aic_dma_copy_segment *segments, rt_size_t count, rt_uint32_t *ticket)
{
    struct copy_job *job;
    int index;
    rt_base_t level;
    rt_err_t ret;

    if (!rt_scheduler_is_available() || !valid_segments(segments, count, ticket))
    {
        return -RT_EINVAL;
    }

    index = aic_dma_acquire();
    if (index < 0)
    {
        return index;
    }
    job = &jobs[index - DMA_SHARED_FIRST];
    level = rt_hw_interrupt_disable();
    job->ticket = (++generation << 3) | index;
    job->finishing = RT_TRUE;
    job->stopping = RT_FALSE;
    rt_hw_interrupt_enable(level);

    rt_completion_init(&job->done);
    job->result = -RT_ETIMEOUT;
    job->count = count;
    /* Snapshot the whole list before preparing any destination. */
    for (rt_size_t i = 0; i < count; i++)
    {
        struct dma_task *task = &job->tasks[i];

        task->cfg = COPY_CONFIG;
        task->src = (rt_ubase_t)segments[i].src;
        task->dst = (rt_ubase_t)segments[i].dst;
        task->len = segments[i].size;
        task->delay = 0x40;
        task->next = i + 1 == count ? DMA_END_OF_CHAIN : (rt_ubase_t)&job->tasks[i + 1];
    }
    aic_dma_clean(job->tasks, count * sizeof(job->tasks[0]));
    for (rt_size_t i = 0; i < count; i++)
    {
        const struct dma_task *task = &job->tasks[i];
        aic_dma_clean((void *)(rt_ubase_t)task->src, task->len);
        aic_dma_prepare((void *)(rt_ubase_t)task->dst, task->len);
    }
    ret = aic_dma_start(index, job->tasks, 0, copy_done);
    if (ret != RT_EOK)
    {
        level = rt_hw_interrupt_disable();
        job->ticket = 0;
        aic_dma_release(index);
        rt_hw_interrupt_enable(level);
        return ret;
    }
    level = rt_hw_interrupt_disable();
    *ticket = job->ticket;
    job->finishing = RT_FALSE;
    rt_hw_interrupt_enable(level);
    return RT_EOK;
}

rt_err_t aic_dma_copy_finish(rt_uint32_t ticket, rt_int32_t timeout)
{
    rt_uint32_t index = ticket & 7U;
    struct copy_job *job;
    rt_base_t level;
    rt_err_t ret;

    if (index < DMA_SHARED_FIRST || timeout < RT_WAITING_FOREVER || !rt_scheduler_is_available())
    {
        return -RT_EINVAL;
    }
    job = &jobs[index - DMA_SHARED_FIRST];
    level = rt_hw_interrupt_disable();
    if (job->ticket != ticket || job->finishing)
    {
        rt_hw_interrupt_enable(level);
        return -RT_EINVAL;
    }
    job->finishing = RT_TRUE;
    rt_hw_interrupt_enable(level);

    if (!job->stopping)
    {
        ret = rt_completion_wait(&job->done, timeout);
        /* A late IRQ must not replace the waiter's timeout result. */
        level = rt_hw_interrupt_disable();
        aic_dma_cancel(index);
        job->stopping = RT_TRUE;
        if (ret != RT_EOK)
        {
            job->result = ret;
        }
        rt_hw_interrupt_enable(level);
    }
    if (aic_dma_stop(index) != RT_EOK)
    {
        level = rt_hw_interrupt_disable();
        job->finishing = RT_FALSE;
        rt_hw_interrupt_enable(level);
        return -RT_EBUSY;
    }
    for (rt_size_t i = 0; i < job->count; i++)
    {
        const struct dma_task *task = &job->tasks[i];
        aic_dma_complete((void *)(rt_ubase_t)task->dst, task->len);
    }
    ret = job->result;
    level = rt_hw_interrupt_disable();
    job->ticket = 0;
    aic_dma_release(index);
    rt_hw_interrupt_enable(level);
    return ret;
}
