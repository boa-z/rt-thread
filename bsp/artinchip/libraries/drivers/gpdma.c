/*
 * Copyright (c) 2026, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <interrupt.h>
#include <riscv_timer.h>
#include "aic_soc.h"
#include "gpdma.h"

/* D21x User Manual 4.3. SPI0/1 and codec TX have dedicated channels
 * 0, 1 and 2. Each channel owns four bits in the shared IRQ registers. */
#define DMA_BASE      0x10000000UL
#define IRQ_ENABLE    (DMA_BASE + 0x00)
#define IRQ_STATUS    (DMA_BASE + 0x10)
#define ACTIVE        (DMA_BASE + 0x30)
#define CHANNEL(n)    (DMA_BASE + 0x100 + (n) * 0x40)
#define CH_ENABLE     0x00
#define CH_PAUSE      0x04
#define CH_TASK       0x08
#define CH_LEFT       0x18
#define CH_MODE       0x28
#define CH_PACKAGES   0x30
#define TASK_DONE     (1U << 1)
#define CHAIN_DONE    (1U << 2)
#define ADDRESS_ERROR (1U << 3)
#define IRQ_MASK(i)   (0xfU << (4 * (i)))

static rt_uint32_t owned;
static rt_uint32_t reserved;

int aic_dma_acquire(void)
{
    rt_base_t level = rt_hw_interrupt_disable();

    for (rt_uint32_t i = DMA_SHARED_FIRST; i < DMA_CHANNEL_COUNT; i++)
    {
        if ((owned & IRQ_MASK(i)) && !(reserved & (1U << i)) && !aic_dma_active(i))
        {
            reserved |= 1U << i;
            rt_hw_interrupt_enable(level);
            return i;
        }
    }
    rt_hw_interrupt_enable(level);
    return -RT_EBUSY;
}

void aic_dma_release(rt_uint32_t index)
{
    rt_base_t level;

    RT_ASSERT(index >= DMA_SHARED_FIRST && index < DMA_CHANNEL_COUNT);
    level = rt_hw_interrupt_disable();
    /* An aborted bus access may still be retiring. The allocator also
     * checks CH_ENABLE and ACTIVE before reusing the descriptor. */
    reserved &= ~(1U << index);
    rt_hw_interrupt_enable(level);
}

static aic_dma_callback_t callbacks[DMA_CHANNEL_COUNT];

static void dma_isr(int vector, void *param)
{
    for (rt_uint32_t i = 0; i < DMA_CHANNEL_COUNT; i++)
    {
        /* A preceding callback may stop or rearm another channel. */
        if (!(owned & IRQ_MASK(i)))
        {
            continue;
        }
        rt_uint32_t bits = aic_read32(IRQ_STATUS) & aic_read32(IRQ_ENABLE) & IRQ_MASK(i);
        if (bits)
        {
            aic_write32(IRQ_STATUS, bits);
            if (!callbacks[i])
            {
                continue;
            }
            callbacks[i](i, ((bits >> (4 * i)) & ADDRESS_ERROR) ? -RT_EIO : RT_EOK);
        }
    }
}

rt_bool_t aic_dma_active(rt_uint32_t index)
{
    RT_ASSERT(index < DMA_CHANNEL_COUNT);
    /* A channel waiting for a peripheral request can still own its task. */
    return (aic_read32(CHANNEL(index) + CH_ENABLE) & 1U) ||
           (aic_read32(ACTIVE) & (1U << index));
}

static rt_err_t dma_start(rt_uint32_t index, const struct dma_task *task, rt_uint32_t mode, aic_dma_callback_t callback, rt_uint32_t done)
{
    rt_ubase_t base = CHANNEL(index);
    rt_base_t level;

    if (index >= DMA_CHANNEL_COUNT || !(owned & IRQ_MASK(index)) || !task || !callback ||
        ((rt_ubase_t)task & (AIC_CACHE_LINE - 1)) || !task->len || task->len >= DMA_LENGTH_LIMIT ||
        (done == TASK_DONE && task->next == DMA_END_OF_CHAIN) ||
        (mode && mode != DMA_SRC_REQUEST && mode != DMA_DST_REQUEST))
    {
        return -RT_EINVAL;
    }
    level = rt_hw_interrupt_disable();
    if ((index >= DMA_SHARED_FIRST && !(reserved & (1U << index))) || callbacks[index] || aic_dma_active(index))
    {
        rt_hw_interrupt_enable(level);
        return -RT_EBUSY;
    }
    callbacks[index] = callback;
    aic_write32(base + CH_MODE, mode);
    aic_write32(base + CH_TASK, (rt_ubase_t)task);
    aic_write32(base + CH_PAUSE, 0);
    aic_write32(IRQ_STATUS, IRQ_MASK(index));
    aic_write32(IRQ_ENABLE, aic_read32(IRQ_ENABLE) | ((done | ADDRESS_ERROR) << (4 * index)));
    aic_write32(base + CH_ENABLE, 1);
    rt_hw_interrupt_enable(level);
    return RT_EOK;
}

rt_err_t aic_dma_start(rt_uint32_t index, const struct dma_task *task, rt_uint32_t mode, aic_dma_callback_t callback)
{
    return dma_start(index, task, mode, callback, CHAIN_DONE);
}

rt_err_t aic_dma_start_cyclic(rt_uint32_t index, const struct dma_task *task, rt_uint32_t mode, aic_dma_callback_t callback)
{
    return dma_start(index, task, mode, callback, TASK_DONE);
}

rt_uint32_t aic_dma_remaining(rt_uint32_t index)
{
    RT_ASSERT(index < DMA_CHANNEL_COUNT);
    return aic_read32(CHANNEL(index) + CH_LEFT);
}

/* DMA_PKG_NUM counts completed descriptors even when IRQs coalesce. */
rt_uint32_t aic_dma_completed(rt_uint32_t index)
{
    RT_ASSERT(index < DMA_CHANNEL_COUNT);
    return aic_read32(CHANNEL(index) + CH_PACKAGES);
}

/* Stop requests from interrupt context must not poll for the bus to idle.
 * The channel still owns its buffers until aic_dma_stop() succeeds. */
void aic_dma_cancel(rt_uint32_t index)
{
    rt_base_t level;

    RT_ASSERT(index < DMA_CHANNEL_COUNT);
    level = rt_hw_interrupt_disable();
    aic_write32(IRQ_ENABLE, aic_read32(IRQ_ENABLE) & ~IRQ_MASK(index));
    aic_write32(CHANNEL(index) + CH_ENABLE, 0);
    aic_write32(IRQ_STATUS, IRQ_MASK(index));
    callbacks[index] = RT_NULL;
    rt_hw_interrupt_enable(level);
}

rt_err_t aic_dma_stop(rt_uint32_t index)
{
    rt_uint64_t start;

    if (index >= DMA_CHANNEL_COUNT || !(owned & IRQ_MASK(index)))
    {
        return -RT_EINVAL;
    }
    aic_dma_cancel(index);
    start = riscv_timer_rdtime();
    while (aic_dma_active(index))
    {
        if (riscv_timer_rdtime() - start >= AIC_CLINT_FREQ / 1000)
        {
            return -RT_ETIMEOUT;
        }
    }
    return RT_EOK;
}

static int gpdma_init(void)
{
    rt_uint32_t mask = 0;
#if (defined(BSP_SPI_RX_DMA) || defined(BSP_SPI_TX_DMA)) && defined(BSP_USING_SPI0)
    mask |= IRQ_MASK(0);
#endif
#if (defined(BSP_SPI_RX_DMA) || defined(BSP_SPI_TX_DMA)) && defined(BSP_USING_SPI1)
    mask |= IRQ_MASK(1);
#endif
#ifdef BSP_USING_AUDIO
    mask |= IRQ_MASK(2);
#endif
#if defined(BSP_USING_DMA_MEMCPY) || defined(BSP_UART_DMA)
    for (rt_uint32_t i = DMA_SHARED_FIRST; i < DMA_CHANNEL_COUNT; i++)
    {
        mask |= IRQ_MASK(i);
    }
#endif
    owned = mask;
    /* The BSP owns the shared IRQ. Mask stale loader notifications before
     * unmasking the interrupt, and stop only channels reserved by this build.
     * Each start checks for idle before publishing its descriptor. */
    aic_write32(IRQ_ENABLE, 0);
    for (rt_uint32_t i = 0; i < DMA_CHANNEL_COUNT; i++)
    {
        if (mask & IRQ_MASK(i))
        {
            aic_write32(CHANNEL(i) + CH_ENABLE, 0);
        }
    }
    aic_write32(IRQ_STATUS, mask);
    rt_hw_interrupt_install(AIC_IRQ_VECTOR(32), dma_isr, RT_NULL, "gpdma");
    rt_hw_interrupt_umask(AIC_IRQ_VECTOR(32));
    return RT_EOK;
}
INIT_BOARD_EXPORT(gpdma_init);
