/*
 * Copyright (c) 2026, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rthw.h>
#include <rtdevice.h>
#include <riscv_timer.h>
#include "board.h"
#include "aic_uart_reg.h"

#define UART_REG(offset) HWREG32(AIC_UART0_BASE + (offset))
#define UART_IER_RX      (1U << 0)
#define UART_TIMEOUT     (AIC_CLINT_FREQ / 10U)

static struct rt_serial_device uart0;

static rt_err_t uart_configure(struct rt_serial_device *serial, struct serial_configure *cfg)
{
    rt_uint64_t start;
    rt_uint32_t divisor;
    rt_base_t level;

    if (cfg->baud_rate != BAUD_RATE_115200 || cfg->data_bits != DATA_BITS_8 ||
        cfg->stop_bits != STOP_BITS_1 || cfg->parity != PARITY_NONE ||
        cfg->flowcontrol != RT_SERIAL_FLOWCONTROL_NONE ||
        cfg->bit_order != BIT_ORDER_LSB || cfg->invert != NRZ_NORMAL)
    {
        return -RT_EINVAL;
    }

    divisor = (AIC_UART_FREQ + cfg->baud_rate * 8U) / (cfg->baud_rate * 16U);
    start = riscv_timer_rdtime();
    while (UART_REG(UART_USR) & UART_USR_BUSY)
    {
        if (riscv_timer_rdtime() - start >= UART_TIMEOUT)
        {
            return -RT_ETIMEOUT;
        }
    }

    /* DLAB aliases the RX and interrupt enable registers. */
    level = rt_hw_interrupt_disable();
    UART_REG(UART_LCR) = UART_LCR_DLAB | UART_LCR_8N1;
    UART_REG(UART_DLL) = divisor & 0xff;
    UART_REG(UART_DLH) = divisor >> 8;
    UART_REG(UART_LCR) = UART_LCR_8N1;
    UART_REG(UART_FCR) = UART_FCR_ENABLE | UART_FCR_RX_RESET | UART_FCR_TX_RESET;
    rt_hw_interrupt_enable(level);
    return RT_EOK;
}

static rt_err_t uart_control(struct rt_serial_device *serial, int cmd, void *arg)
{
    switch (cmd)
    {
    case RT_DEVICE_CTRL_SET_INT:
        UART_REG(UART_IER) = UART_IER_RX;
        rt_hw_interrupt_umask(AIC_UART0_IRQ);
        break;
    case RT_DEVICE_CTRL_CLR_INT:
        rt_hw_interrupt_mask(AIC_UART0_IRQ);
        UART_REG(UART_IER) = 0;
        break;
    default:
        return -RT_ENOSYS;
    }
    return RT_EOK;
}

static int uart_putc(struct rt_serial_device *serial, char ch)
{
    rt_uint64_t start = riscv_timer_rdtime();

    while (!(UART_REG(UART_USR) & UART_USR_TFNF))
    {
        if (riscv_timer_rdtime() - start >= UART_TIMEOUT)
        {
            return -1;
        }
    }
    UART_REG(UART_THR) = ch;
    return 1;
}

static int uart_getc(struct rt_serial_device *serial)
{
    if (!(UART_REG(UART_LSR) & UART_LSR_DR))
    {
        return -1;
    }
    return UART_REG(UART_RBR) & 0xff;
}

static void uart_isr(int vector, void *param)
{
    rt_hw_serial_isr(param, RT_SERIAL_EVENT_RX_IND);
}

static const struct rt_uart_ops uart_ops =
{
    .configure = uart_configure,
    .control = uart_control,
    .putc = uart_putc,
    .getc = uart_getc,
};

void rt_hw_serial_init(void)
{
    struct serial_configure config = RT_SERIAL_CONFIG_DEFAULT;

    uart0.ops = &uart_ops;
    uart0.config = config;
    if (rt_hw_serial_register(&uart0, "uart0", RT_DEVICE_FLAG_RDWR | RT_DEVICE_FLAG_INT_RX,
                              RT_NULL) == RT_EOK)
    {
        rt_hw_interrupt_install(AIC_UART0_IRQ, uart_isr, &uart0, "uart0");
    }
}
