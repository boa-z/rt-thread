/*
 * Copyright (c) 2021-2026, ArtInChip Technology Co., Ltd
 * Copyright (c) 2026, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * ArtInChip UART register layout.
 *
 * Register offsets and fields used by D13x and D21x UART controllers.
 *
 * Derived from the ArtInChip Luban-Lite HAL
 * (bsp/artinchip/hal/uart/aic_hal_uart.c, Apache-2.0).
 */

#ifndef __AIC_UART_REG_H__
#define __AIC_UART_REG_H__

/* Register offsets */
#define UART_RBR         0x00
#define UART_THR         0x00
#define UART_DLL         0x00
#define UART_DLH         0x04
#define UART_IER         0x04
#define UART_IIR         0x08
#define UART_FCR         0x08
#define UART_LCR         0x0C
#define UART_MCR         0x10
#define UART_LSR         0x14
#define UART_USR         0x7C
#define UART_RFL         0x84
#define UART_HSK         0x88
#define UART_HALT        0xa4
#define UART_HSK_REQUEST 0xe5U
#define UART_TX_DRQ      (1U << 6)
#define UART_RX_DRQ      (1U << 7)
#define UART_FCR_DMA     (1U << 3)

/* Interrupt enable register */
#define UART_IER_RDA  0x01
#define UART_IER_THRE 0x02

/* Interrupt identity register */
#define UART_IIR_ID_MASK 0x0f
#define UART_IIR_THRE    0x02
#define UART_IIR_BUSY    0x07

/* Line status register */
#define UART_LSR_DR   0x01
#define UART_LSR_THRE 0x20

/* UART status register */
#define UART_USR_BUSY 0x01
#define UART_USR_TFNF 0x02

/* Line control register */
#define UART_LCR_DLAB   0x80
#define UART_LCR_8N1    0x03
#define UART_LCR_STOP   0x04
#define UART_LCR_PARITY 0x08
#define UART_LCR_EVEN   0x10

/* FIFO control register */
#define UART_FCR_ENABLE   0x01
#define UART_FCR_RX_RESET 0x02
#define UART_FCR_TX_RESET 0x04

/* RX trigger level 0 signals the first byte. */
#define UART_FCR_TX_TRIGGER (3U << 4)
#define UART_FCR_RX_TRIGGER (0U << 6)

#endif /* __AIC_UART_REG_H__ */
