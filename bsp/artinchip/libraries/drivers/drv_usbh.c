/*
 * Copyright (c) 2026, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * PHY and FIFO setup adapted from CherryUSB port/ehci/usb_glue_aic.c
 * (Copyright (c) 2022, Artinchip Technology Co., Ltd, Apache-2.0).
 */

#include <interrupt.h>
#include <usbh_core.h>
#include "aic_soc.h"
#include "aic_cmu_reg.h"
#include "aic_dma_cache.h"

#ifdef BSP_USING_USBH0
#define USB_PORT      0U
#define SYSCFG_USB0   0x1800040cUL
#define USB_DRD_MODE  (1U << 0)
#else
#define USB_PORT      1U
#endif
#define USBH_BASE     (0x10210000UL + USB_PORT * 0x10000UL)
#define USBH_IRQ      AIC_IRQ_VECTOR(35 + 2 * USB_PORT)
#define USB_PHY_MODE  0x800U
#define USB_PHY_UTMI  (1U << 0)
#define USB_THRESHOLD 0x094U

static void ehci_isr(int vector, void *param)
{
    USBH_IRQHandler(0);
}

void usb_hc_low_level_init(struct usbh_bus *bus)
{
    rt_ubase_t phy = AIC_CMU_BASE + AIC_CMU_USBPHY_REG(USB_PORT);
    rt_ubase_t host = AIC_CMU_BASE + AIC_CMU_USBH_REG(USB_PORT);
    rt_ubase_t base = bus->hcd.reg_base;

#ifdef BSP_USING_USBH0
    /* D13x User Manual 8.2.5.15. Select host before releasing PHY reset. */
    aic_cmu_enable(AIC_CMU_BASE + AIC_CMU_SYSCFG_REG, AIC_CMU_BUS_GATE);
    aic_write32(SYSCFG_USB0, aic_read32(SYSCFG_USB0) & ~USB_DRD_MODE);
#endif
    /* Reset both blocks even when tinySPL has already used the port. */
    aic_write32(phy, AIC_CMU_MODULE_GATE);
    aic_write32(host, AIC_CMU_BUS_GATE);
    rt_hw_us_delay(300);
    aic_write32(phy, AIC_CMU_MODULE_GATE | AIC_CMU_RESET_N);
    aic_write32(host, AIC_CMU_BUS_GATE | AIC_CMU_RESET_N);
    rt_hw_us_delay(300);
    aic_write32(base + USB_PHY_MODE, aic_read32(base + USB_PHY_MODE) | USB_PHY_UTMI);
    /* D21x AHB2STBUS_INSREG01 thresholds in words. The high OUT
     * threshold prevents underruns, as in CherryUSB usb_glue_aic.c. */
    aic_write32(base + USB_THRESHOLD, (127U << 16) | 32U);
    rt_hw_interrupt_install(USBH_IRQ, ehci_isr, RT_NULL, "ehci");
    rt_hw_interrupt_umask(USBH_IRQ);
}

void usb_hc_low_level_deinit(struct usbh_bus *bus)
{
    rt_hw_interrupt_mask(USBH_IRQ);
    aic_write32(AIC_CMU_BASE + AIC_CMU_USBH_REG(USB_PORT), 0);
    aic_write32(AIC_CMU_BASE + AIC_CMU_USBPHY_REG(USB_PORT), 0);
#ifdef BSP_USING_USBH0
    aic_write32(SYSCFG_USB0, aic_read32(SYSCFG_USB0) | USB_DRD_MODE);
#endif
}

/* Only the high-speed controller owns ports enabled by EHCI. */
uint8_t usbh_get_port_speed(struct usbh_bus *bus, const uint8_t port)
{
    return USB_SPEED_HIGH;
}

void usb_dcache_clean(uintptr_t addr, size_t size)
{
    aic_dma_clean((void *)addr, size);
}

void usb_dcache_flush(uintptr_t addr, size_t size)
{
    aic_dma_prepare((void *)addr, size);
}

void usb_dcache_invalidate(uintptr_t addr, size_t size)
{
    aic_dma_complete((void *)addr, size);
}

static int aic_usbh_init(void)
{
    return usbh_initialize(0, USBH_BASE, RT_NULL);
}
INIT_COMPONENT_EXPORT(aic_usbh_init);
