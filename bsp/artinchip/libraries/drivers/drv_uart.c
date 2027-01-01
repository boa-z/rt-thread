/*
 * Copyright (c) 2021-2026, ArtInChip Technology Co., Ltd
 * Copyright (c) 2026, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * ArtInChip serial adapter. Register sequence adapted from Luban-Lite
 * bsp/artinchip/hal/uart/aic_hal_uart.c. No vendor OSAL or DMA dependency.
 */

#include <rthw.h>
#include <rtdevice.h>
#include <interrupt.h>
#include <drivers/misc.h>
#include <riscv_timer.h>
#include "aic_soc.h"
#include "aic_uart_reg.h"
#ifdef BSP_UART_DMA
#include "gpdma.h"
#endif

struct aic_uart
{
    struct rt_serial_device serial;
    rt_ubase_t base;
    int irq;
    const char *name;
    rt_bool_t rx_enabled;
#ifdef RT_USING_SERIAL_V2
    rt_bool_t tx_enabled;
#endif
#ifdef BSP_UART_DMA
    rt_uint8_t tx_dma;
    rt_uint8_t rx_dma;
    rt_uint32_t dma_faults;
#endif
    rt_uint64_t tx_timeout_ticks;
};

#define AIC_UART_INSTANCE(index)                \
    {                                           \
        .base = AIC_UART_BASE(index),           \
        .irq = AIC_UART_IRQ(index),             \
        .name = "uart" #index,                  \
        .tx_timeout_ticks = AIC_CLINT_FREQ / 10 \
    }

static struct aic_uart uart_instances[] = {
#ifdef BSP_USING_UART0
    AIC_UART_INSTANCE(0),
#endif
#ifdef BSP_USING_UART1
    AIC_UART_INSTANCE(1),
#endif
#ifdef BSP_USING_UART2
    AIC_UART_INSTANCE(2),
#endif
#ifdef BSP_USING_UART3
    AIC_UART_INSTANCE(3),
#endif
#ifdef BSP_USING_UART4
    AIC_UART_INSTANCE(4),
#endif
#ifdef BSP_USING_UART5
    AIC_UART_INSTANCE(5),
#endif
#ifdef BSP_USING_UART6
    AIC_UART_INSTANCE(6),
#endif
#ifdef BSP_USING_UART7
    AIC_UART_INSTANCE(7),
#endif
};

/* DLL/DLH alias the data and interrupt registers. Only access them after
 * confirming DLAB, and check for writes rejected while the UART is busy. */
static rt_uint32_t uart_divisor(rt_ubase_t base)
{
    return (aic_read32(base + UART_DLL) & 0xff) | ((aic_read32(base + UART_DLH) & 0xff) << 8);
}

static void uart_set_divisor(rt_ubase_t base, rt_uint32_t divisor)
{
    aic_write32(base + UART_DLL, divisor & 0xff);
    aic_write32(base + UART_DLH, divisor >> 8);
}

/* Called with interrupts disabled. Keep the requested RX state across a
 * failed line change, but never write IER while it aliases DLH. */
static rt_err_t uart_sync_irq(struct aic_uart *uart)
{
    rt_uint32_t ier = uart->rx_enabled ? UART_IER_RDA : 0;
#ifdef RT_USING_SERIAL_V2
    if (uart->tx_enabled)
    {
        ier |= UART_IER_THRE;
    }
#endif
#ifdef BSP_UART_DMA
    if (uart->tx_dma)
    {
        ier &= ~UART_IER_THRE;
    }
    if (uart->rx_dma)
    {
        ier &= ~UART_IER_RDA;
    }
#endif
    if (aic_read32(uart->base + UART_LCR) & UART_LCR_DLAB)
    {
        rt_hw_interrupt_mask(AIC_IRQ_VECTOR(uart->irq));
        return -RT_EIO;
    }
    if (ier)
    {
        /* The FIFO may already satisfy the trigger. Route the interrupt
         * before raising its source, including after a DMA timeout. */
        rt_hw_interrupt_umask(AIC_IRQ_VECTOR(uart->irq));
        aic_write32(uart->base + UART_IER, ier);
    }
    else
    {
        /* The serial core frees its FIFOs after CLR_INT returns. */
        rt_hw_interrupt_mask(AIC_IRQ_VECTOR(uart->irq));
        aic_write32(uart->base + UART_IER, 0);
    }
    return RT_EOK;
}

static int aic_uart_getc(struct rt_serial_device *serial)
{
    struct aic_uart *uart = serial->parent.user_data;

    if ((aic_read32(uart->base + UART_LSR) & UART_LSR_DR) &&
        !(aic_read32(uart->base + UART_LCR) & UART_LCR_DLAB))
    {
        return aic_read32(uart->base + UART_RBR) & 0xff;
    }
    return -1;
}

#ifdef RT_USING_SERIAL_V2
static rt_size_t uart_rx_drain(struct aic_uart *uart, rt_size_t limit)
{
    rt_size_t count = 0;

    while (count < limit)
    {
        int ch = aic_uart_getc(&uart->serial);
        if (ch < 0)
        {
            break;
        }
        rt_uint8_t byte = ch;
        rt_hw_serial_control_isr(&uart->serial, RT_HW_SERIAL_CTRL_PUTC, &byte);
        count++;
    }
    return count;
}
#endif

#ifdef BSP_UART_DMA
/* UART0..7 use request ports 16..23. Keep the DMA buffers independent
 * of the serial core's heap FIFOs, including when close cancels a job. */
#define UART_DMA_BATCH 64U
#define UART_DMA_MIN   8U

struct uart_batch
{
    rt_align(AIC_CACHE_LINE) struct dma_task task;
    rt_uint8_t data[UART_DMA_BATCH];
    struct aic_uart *uart;
    rt_bool_t tx;
    struct rt_timer timeout;
    rt_uint32_t completed;
};

static struct uart_batch batches[DMA_CHANNEL_COUNT - DMA_SHARED_FIRST];

static rt_bool_t dma_ready;

static void uart_dma_cancel(struct aic_uart *uart, rt_bool_t tx)
{
    rt_uint8_t *channel = tx ? &uart->tx_dma : &uart->rx_dma;
    rt_uint32_t request = tx ? UART_TX_DRQ : UART_RX_DRQ;

    if (*channel)
    {
        aic_write32(uart->base + UART_HALT, aic_read32(uart->base + UART_HALT) & ~request);
        rt_timer_stop(&batches[*channel - DMA_SHARED_FIRST].timeout);
        aic_dma_cancel(*channel);
        aic_dma_release(*channel);
        *channel = 0;
    }
}

static void uart_dma_done(rt_uint32_t channel, rt_err_t result)
{
    rt_base_t level = rt_hw_interrupt_disable();
    struct uart_batch *batch = &batches[channel - DMA_SHARED_FIRST];
    struct aic_uart *uart = batch->uart;
    rt_size_t count = batch->task.len;
    rt_bool_t tx = batch->tx;

    if (result != RT_EOK)
    {
        /* A missed interrupt can leave a fully completed descriptor.
         * Otherwise retire only the transferred prefix and fall back to
         * FIFO interrupts until this direction is opened again. */
        if (aic_dma_completed(channel) == batch->completed)
        {
            rt_uint32_t left = aic_dma_remaining(channel);
            count = left && left <= count ? count - left : 0;
            uart->dma_faults |= tx ? UART_TX_DRQ : UART_RX_DRQ;
        }
    }
    if (tx && count)
    {
        /* THRE handles the next batch and the final TX_DONE event. */
        struct rt_serial_tx_fifo *fifo = uart->serial.serial_tx;
        rt_ringbuffer_get(&fifo->rb, batch->data, count);
    }
    else if (!tx && count)
    {
        aic_dma_complete(batch->data, sizeof(batch->data));
        for (rt_size_t i = 0; i < count; i++)
        {
            rt_hw_serial_control_isr(&uart->serial, RT_HW_SERIAL_CTRL_PUTC, &batch->data[i]);
        }
    }
    uart_dma_cancel(uart, tx);
    if (!tx && result != RT_EOK)
    {
        /* The residual bytes can still be above the trigger level.
         * Deliver them after the DMA prefix without waiting for an edge. */
        count += uart_rx_drain(uart, UART_DMA_BATCH - count);
    }
    uart_sync_irq(uart);
    rt_hw_interrupt_enable(level);
    if (!tx && count)
    {
        rt_hw_serial_isr(&uart->serial, RT_SERIAL_EVENT_RX_IND);
    }
}

static void uart_dma_timeout(void *arg)
{
    struct uart_batch *batch = arg;
    rt_base_t level = rt_hw_interrupt_disable();
    rt_uint32_t channel = DMA_SHARED_FIRST + (batch - batches);

    if ((batch->tx ? batch->uart->tx_dma : batch->uart->rx_dma) == channel)
    {
        aic_dma_cancel(channel);
        uart_dma_done(channel, -RT_ETIMEOUT);
    }
    rt_hw_interrupt_enable(level);
}

static int uart_dma_init(void)
{
    for (rt_size_t i = 0; i < RT_ARRAY_SIZE(batches); i++)
    {
        rt_timer_init(&batches[i].timeout, "uartdma", uart_dma_timeout, &batches[i],
                      1, RT_TIMER_FLAG_ONE_SHOT | RT_TIMER_FLAG_HARD_TIMER);
    }
    dma_ready = RT_TRUE;
    return RT_EOK;
}
INIT_PREV_EXPORT(uart_dma_init);

/* Called with local interrupts masked. For RX only request bytes already
 * present, so a short frame never waits for a full descriptor. */
static rt_bool_t uart_dma_try(struct aic_uart *uart, rt_bool_t tx)
{
    rt_uint32_t port = 16U + (uart->base - AIC_UART_BASE(0)) / 0x1000U;
    rt_uint32_t request = tx ? UART_TX_DRQ : UART_RX_DRQ;
    rt_uint8_t *data = RT_NULL;
    struct uart_batch *batch;
    rt_size_t size;
    int channel;
    rt_tick_t ticks = RT_TICK_PER_SECOND / 10 + 1;

    if (!dma_ready || (uart->dma_faults & request))
    {
        return RT_FALSE;
    }
    if (tx)
    {
        struct rt_serial_tx_fifo *fifo = uart->serial.serial_tx;
        size = rt_ringbuffer_peek(&fifo->rb, &data);
    }
    else
    {
        size = aic_read32(uart->base + UART_RFL) & 0xffU;
    }
    if (size < UART_DMA_MIN)
    {
        return RT_FALSE;
    }
    if (size > UART_DMA_BATCH)
    {
        size = UART_DMA_BATCH;
    }
    channel = aic_dma_acquire();
    if (channel < 0)
    {
        return RT_FALSE;
    }
    batch = &batches[channel - DMA_SHARED_FIRST];
    batch->completed = aic_dma_completed(channel);
    batch->uart = uart;
    batch->tx = tx;
    batch->task.len = size;
    batch->task.next = DMA_END_OF_CHAIN;
    if (tx)
    {
        /* Budget twelve bits per frame even at low baud rates. */
        ticks += size * 12U * RT_TICK_PER_SECOND / uart->serial.config.baud_rate;
        rt_memcpy(batch->data, data, size);
        aic_dma_clean(batch->data, size);
        batch->task.cfg = DMA_SRC_RAM | (port << 16) | (1U << 24);
        batch->task.src = (rt_ubase_t)batch->data;
        batch->task.dst = uart->base;
        uart->tx_dma = channel;
    }
    else
    {
        aic_dma_prepare(batch->data, sizeof(batch->data));
        batch->task.cfg = DMA_DST_RAM | port | (1U << 8);
        batch->task.src = uart->base;
        batch->task.dst = (rt_ubase_t)batch->data;
        uart->rx_dma = channel;
    }
    aic_dma_clean(&batch->task, sizeof(batch->task));
    uart_sync_irq(uart);
    aic_write32(uart->base + UART_HSK, UART_HSK_REQUEST);
    aic_write32(uart->base + UART_HALT, aic_read32(uart->base + UART_HALT) | request);
    if (aic_dma_start(channel, &batch->task, tx ? DMA_DST_REQUEST : DMA_SRC_REQUEST, uart_dma_done) != RT_EOK)
    {
        uart_dma_cancel(uart, tx);
        uart_sync_irq(uart);
        return RT_FALSE;
    }
    rt_timer_control(&batch->timeout, RT_TIMER_CTRL_SET_TIME, &ticks);
    rt_timer_start(&batch->timeout);
    return RT_TRUE;
}
#endif

static rt_err_t aic_uart_configure(struct rt_serial_device *serial,
                                   struct serial_configure *cfg)
{
    struct aic_uart *uart = serial->parent.user_data;
    rt_uint32_t divisor, old_divisor, lcr, old_lcr, frame_bits;
    rt_uint64_t deadline, tx_timeout;
    rt_uint32_t fcr = UART_FCR_ENABLE | UART_FCR_RX_RESET | UART_FCR_TX_RESET |
                      UART_FCR_TX_TRIGGER | UART_FCR_RX_TRIGGER;
#ifdef BSP_UART_DMA
    fcr |= UART_FCR_DMA;
#endif
    rt_err_t ret = -RT_EIO;
    rt_base_t level;

    if (!cfg->baud_rate || cfg->data_bits < DATA_BITS_5 ||
        cfg->data_bits > DATA_BITS_8 ||
        (cfg->stop_bits != STOP_BITS_1 && cfg->stop_bits != STOP_BITS_2) ||
        (cfg->data_bits == DATA_BITS_5 && cfg->stop_bits == STOP_BITS_2) ||
        (cfg->parity != PARITY_NONE && cfg->parity != PARITY_ODD &&
         cfg->parity != PARITY_EVEN) ||
        cfg->bit_order != BIT_ORDER_LSB || cfg->invert != NRZ_NORMAL ||
        cfg->flowcontrol != RT_SERIAL_FLOWCONTROL_NONE)
    {
        /* With five data bits the hardware STOP bit means 1.5 stop bits,
         * which this driver cannot represent. Reject a request for two. */
        return -RT_EINVAL;
    }
    lcr = cfg->data_bits - DATA_BITS_5;
    if (cfg->stop_bits == STOP_BITS_2)
    {
        lcr |= UART_LCR_STOP;
    }
    if (cfg->parity != PARITY_NONE)
    {
        lcr |= UART_LCR_PARITY;
        if (cfg->parity == PARITY_EVEN)
        {
            lcr |= UART_LCR_EVEN;
        }
    }
    divisor = ((rt_uint64_t)AIC_UART_FREQ + cfg->baud_rate * 8ULL) /
              (cfg->baud_rate * 16ULL);
    if (!divisor || divisor > 0xffff)
    {
        return -RT_EINVAL;
    }

    /* TFNF needs one FIFO slot, not an empty FIFO. Allow two actual frame
     * times, rounded up, with the existing 100 ms minimum for fast rates. */
    frame_bits = 1 + cfg->data_bits + (cfg->parity != PARITY_NONE) +
                 (cfg->stop_bits == STOP_BITS_2 ? 2 : 1);
    tx_timeout = (16ULL * divisor * frame_bits * AIC_CLINT_FREQ + AIC_UART_FREQ - 1) /
                 AIC_UART_FREQ;
    tx_timeout *= 2;
    if (tx_timeout < AIC_CLINT_FREQ / 10)
    {
        tx_timeout = AIC_CLINT_FREQ / 10;
    }

    deadline = riscv_timer_rdtime() + AIC_CLINT_FREQ / 10;
    for (;;)
    {
        level = rt_hw_interrupt_disable();
#ifdef RT_USING_SERIAL_V2
#ifdef BSP_UART_DMA
        if (uart->rx_dma)
        {
            rt_hw_interrupt_enable(level);
            return -RT_EBUSY;
        }
#endif
        if (uart->tx_enabled)
        {
            rt_hw_interrupt_enable(level);
            return -RT_EBUSY;
        }
#endif
        /* Like the vendor HAL, reset FIFOs before waiting for idle.
         * A busy controller can ignore LCR writes; DLL then aliases THR. */
        aic_write32(uart->base + UART_FCR, fcr);
        if (!(aic_read32(uart->base + UART_USR) & UART_USR_BUSY))
        {
            break;
        }
        rt_hw_interrupt_enable(level);
        if (riscv_timer_rdtime() >= deadline)
        {
            return -RT_ETIMEOUT;
        }
    }
    /* IER aliases DLH while DLAB is set, including on loader handoff. */
    old_lcr = aic_read32(uart->base + UART_LCR) & ~UART_LCR_DLAB;
    aic_write32(uart->base + UART_LCR, old_lcr);
    if (aic_read32(uart->base + UART_LCR) & UART_LCR_DLAB)
    {
        goto restore_lcr;
    }
    aic_write32(uart->base + UART_IER, 0);
    aic_write32(uart->base + UART_LCR, lcr | UART_LCR_DLAB);
    if ((aic_read32(uart->base + UART_LCR) & 0xff) != (lcr | UART_LCR_DLAB))
    {
        goto restore_lcr;
    }
    old_divisor = uart_divisor(uart->base);
    uart_set_divisor(uart->base, divisor);
    if (uart_divisor(uart->base) == divisor)
    {
        aic_write32(uart->base + UART_LCR, lcr);
    }
    if ((aic_read32(uart->base + UART_LCR) & 0xff) != lcr)
    {
        /* The serial core keeps the previous configuration on error. */
        if (aic_read32(uart->base + UART_LCR) & UART_LCR_DLAB)
        {
            uart_set_divisor(uart->base, old_divisor);
        }
        goto restore_lcr;
    }
    aic_write32(uart->base + UART_MCR, 0);
    uart->tx_timeout_ticks = tx_timeout;
    ret = RT_EOK;
    goto out;

restore_lcr:
    aic_write32(uart->base + UART_LCR, old_lcr);
out:
    uart_sync_irq(uart);
    rt_hw_interrupt_enable(level);
    return ret;
}

static rt_err_t aic_uart_control(struct rt_serial_device *serial, int cmd, void *arg)
{
    struct aic_uart *uart = serial->parent.user_data;
    rt_base_t level;
    rt_err_t ret;

#ifdef RT_USING_SERIAL_V2
    rt_ubase_t mode = (rt_ubase_t)arg;

    if (cmd == RT_DEVICE_CHECK_OPTMODE)
    {
        return RT_SERIAL_TX_BLOCKING_BUFFER;
    }
    level = rt_hw_interrupt_disable();
    if (cmd == RT_DEVICE_CTRL_CLOSE)
    {
#ifdef BSP_UART_DMA
        uart_dma_cancel(uart, RT_TRUE);
        uart_dma_cancel(uart, RT_FALSE);
#endif
        uart->rx_enabled = RT_FALSE;
        uart->tx_enabled = RT_FALSE;
    }
    else if (cmd == RT_DEVICE_CTRL_CONFIG || cmd == RT_DEVICE_CTRL_CLR_INT)
    {
        if (mode == RT_SERIAL_RX_BLOCKING || mode == RT_SERIAL_RX_NON_BLOCKING)
        {
#ifdef BSP_UART_DMA
            uart_dma_cancel(uart, RT_FALSE);
            uart->dma_faults &= ~UART_RX_DRQ;
#endif
            uart->rx_enabled = cmd == RT_DEVICE_CTRL_CONFIG;
        }
        else if (mode == RT_SERIAL_TX_BLOCKING || mode == RT_SERIAL_TX_NON_BLOCKING)
        {
#ifdef BSP_UART_DMA
            uart_dma_cancel(uart, RT_TRUE);
            uart->dma_faults &= ~UART_TX_DRQ;
#endif
            /* Only transmit() may arm THRE after the FIFO has data. */
            uart->tx_enabled = RT_FALSE;
        }
        else
        {
            rt_hw_interrupt_enable(level);
            return -RT_EINVAL;
        }
    }
    else
    {
        rt_hw_interrupt_enable(level);
        return -RT_ENOSYS;
    }
#else
    if (cmd != RT_DEVICE_CTRL_SET_INT && cmd != RT_DEVICE_CTRL_CLR_INT)
    {
        return -RT_ENOSYS;
    }

    level = rt_hw_interrupt_disable();
    uart->rx_enabled = (cmd == RT_DEVICE_CTRL_SET_INT);
#endif
    ret = uart_sync_irq(uart);
    rt_hw_interrupt_enable(level);
    return ret;
}

static int aic_uart_putc(struct rt_serial_device *serial, char c)
{
    struct aic_uart *uart = serial->parent.user_data;

    /* Bound a stalled transmitter without depending on scheduler state. */
    rt_uint64_t start = riscv_timer_rdtime();

    /* Like the vendor hal_usart_putchar, wait for room in the TX FIFO.
     * LSR.THRE reports the TX threshold, not whether a byte can be queued. */
    while (!(aic_read32(uart->base + UART_USR) & UART_USR_TFNF))
    {
        if (riscv_timer_rdtime() - start >= uart->tx_timeout_ticks)
        {
            return -1;
        }
    }
    if (aic_read32(uart->base + UART_LCR) & UART_LCR_DLAB)
    {
        return -1;
    }
    aic_write32(uart->base + UART_THR, (rt_uint8_t)c);
    return 1;
}

#ifdef RT_USING_SERIAL_V2
static rt_ssize_t aic_uart_transmit(struct rt_serial_device *serial, rt_uint8_t *buf,
                                    rt_size_t size, rt_uint32_t tx_flag)
{
    struct aic_uart *uart = serial->parent.user_data;
    rt_base_t level = rt_hw_interrupt_disable();
    rt_err_t ret;

    uart->tx_enabled = RT_TRUE;
    ret = uart_sync_irq(uart);
    if (ret != RT_EOK)
    {
        uart->tx_enabled = RT_FALSE;
    }
    rt_hw_interrupt_enable(level);
    return ret == RT_EOK ? (rt_ssize_t)size : ret;
}

/* Limit work per interrupt even when the peer continuously drains TX. */
static void uart_tx_irq(struct aic_uart *uart)
{
#ifdef BSP_UART_DMA
    if (uart->tx_dma || uart_dma_try(uart, RT_TRUE))
    {
        return;
    }
#endif
    for (int i = 0; i < 16; i++)
    {
        rt_uint8_t byte;

        if (!(aic_read32(uart->base + UART_USR) & UART_USR_TFNF))
        {
            break;
        }
        if (rt_hw_serial_control_isr(&uart->serial, RT_HW_SERIAL_CTRL_GETC, &byte) != RT_EOK)
        {
            /* Defer completion until the final FIFO batch has drained. */
            if (i == 0)
            {
                uart->tx_enabled = RT_FALSE;
                uart_sync_irq(uart);
                rt_hw_serial_isr(&uart->serial, RT_SERIAL_EVENT_TX_DONE);
            }
            break;
        }
        aic_write32(uart->base + UART_THR, byte);
    }
}
#endif

static const struct rt_uart_ops aic_uart_ops = {
#ifdef RT_USING_SERIAL_V2
    .transmit = aic_uart_transmit,
#endif
    .configure = aic_uart_configure,
    .control = aic_uart_control,
    .putc = aic_uart_putc,
    .getc = aic_uart_getc,
};

static void aic_uart_isr(int vector, void *param)
{
    struct aic_uart *uart = param;

    rt_uint32_t cause = aic_read32(uart->base + UART_IIR) & UART_IIR_ID_MASK;

    /* A rejected LCR write can raise busy detect independently of IER.
     * Reading USR acknowledges it (D21x 11.4.6.6, D13x 12.4.6.6). */
    if (cause == UART_IIR_BUSY)
    {
        (void)aic_read32(uart->base + UART_USR);
    }
#ifdef RT_USING_SERIAL_V2
    if (cause == UART_IIR_THRE && uart->tx_enabled)
    {
        uart_tx_irq(uart);
    }
    if (uart->rx_enabled)
    {
#ifdef BSP_UART_DMA
        if (uart->rx_dma || uart_dma_try(uart, RT_FALSE))
        {
            return;
        }
#endif

        if (uart_rx_drain(uart, 64))
        {
            rt_hw_serial_isr(&uart->serial, RT_SERIAL_EVENT_RX_IND);
        }
    }
#else
    /* A pending interrupt can outlive a FIFO reset. */
    if (uart->rx_enabled && (aic_read32(uart->base + UART_LSR) & UART_LSR_DR))
    {
        rt_hw_serial_isr(&uart->serial, RT_SERIAL_EVENT_RX_IND);
    }
#endif
}

void rt_hw_serial_init(void)
{
    struct serial_configure config = RT_SERIAL_CONFIG_DEFAULT;

    for (rt_size_t index = 0; index < RT_ARRAY_SIZE(uart_instances); index++)
    {
        struct aic_uart *uart = &uart_instances[index];
        rt_err_t ret;
        rt_uint16_t flags = RT_DEVICE_FLAG_RDWR;

        uart->serial.ops = &aic_uart_ops;
        uart->serial.config = config;
#ifdef RT_USING_SERIAL_V2
        uart->serial.config.rx_bufsz = 512;
#ifdef RT_USING_CONSOLE
        /* Startup and panic output must work with interrupts disabled. */
        if (!rt_strcmp(uart->name, RT_CONSOLE_DEVICE_NAME))
        {
            uart->serial.config.tx_bufsz = 0;
        }
#endif
#else
        flags |= RT_DEVICE_FLAG_INT_RX;
#endif
        rt_hw_interrupt_mask(AIC_IRQ_VECTOR(uart->irq));
        ret = rt_hw_serial_register(&uart->serial, uart->name, flags, uart);
        RT_ASSERT(ret == RT_EOK);
        if (ret == RT_EOK)
        {
            rt_hw_interrupt_install(AIC_IRQ_VECTOR(uart->irq), aic_uart_isr, uart, uart->name);
        }
    }
}
