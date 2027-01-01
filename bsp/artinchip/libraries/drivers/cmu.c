/*
 * Copyright (c) 2022-2026, ArtInChip Technology Co., Ltd
 * Copyright (c) 2026, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * The CMU register layout and gate/reset sequence are adapted from the
 * ArtInChip Luban-Lite CMU HAL (Apache-2.0).
 */

#include <rtthread.h>
#include <rthw.h>
#include <riscv_timer.h>

#include "aic_soc.h"
#include "aic_cmu_reg.h"

#define AIC_CMU_DELAY_US 30

void aic_cmu_enable(rt_ubase_t address, rt_uint32_t gates)
{
    rt_uint32_t value;
    rt_base_t level;

    level = rt_hw_interrupt_disable();
    value = aic_read32(address) | gates;
    aic_write32(address, value);
    rt_hw_interrupt_enable(level);

    riscv_timer_us_delay(AIC_CMU_DELAY_US);

    level = rt_hw_interrupt_disable();
    value = aic_read32(address) | AIC_CMU_RESET_N;
    aic_write32(address, value);
    rt_hw_interrupt_enable(level);

    riscv_timer_us_delay(AIC_CMU_DELAY_US);
}

/* D21x User Manual 7.1.5.3. PLL_FRA0 also drives DDR. Read the loader's
 * factors without retuning the PLL, including the OSC24M bypass case. */
static rt_uint64_t aic_pll_fra0_rate(void)
{
    rt_uint32_t pll = aic_read32(AIC_CMU_BASE + AIC_CMU_PLL_FRA0_GEN);
    rt_uint32_t frac = aic_read32(AIC_CMU_BASE + AIC_CMU_PLL_FRA0_CFG);
    rt_uint32_t div = (pll & 1U) + 1;
    rt_uint64_t rate = 24000000ULL;

    if (!(pll & AIC_CMU_PLL_OUT))
    {
        return rate;
    }
    if (pll & AIC_CMU_PLL_USE_M)
    {
        div *= ((pll >> 4) & 3U) + 1;
    }
    rate *= ((pll >> 8) & 0xffU) + 1;
    if (frac & AIC_CMU_FRAC_EN)
    {
        rate += 24000000ULL * (frac & AIC_CMU_FRAC_MASK) / AIC_CMU_FRAC_MASK;
    }
    return (rate + div - 1) / div;
}

/* QSPI and SDMC have a five-bit linear divider. Round up so the device
 * clock never exceeds the requested limit. Return zero if unreachable. */
rt_uint32_t aic_storage_clock_enable(rt_uint32_t reg, rt_uint32_t max_hz)
{
    rt_ubase_t addr = AIC_CMU_BASE + reg;
    rt_uint64_t rate = aic_pll_fra0_rate();
    rt_uint64_t div;

    if (!max_hz)
    {
        return 0;
    }
    div = (rate + max_hz - 1) / max_hz;
    if (div > 32)
    {
        return 0;
    }
    aic_write32(addr, (aic_read32(addr) & ~0x1fU) | (div - 1));
    aic_cmu_enable(addr, AIC_CMU_BUS_GATE | AIC_CMU_MODULE_GATE);
    return (rate + div - 1) / div;
}

#ifdef BSP_USING_GE
void aic_ge_reset(void)
{
    rt_ubase_t reg = AIC_CMU_BASE + AIC_CMU_GE_REG;
    rt_uint32_t gates = AIC_CMU_BUS_GATE | AIC_CMU_MODULE_GATE;

    /* Assert reset before releasing GE at PLL_INT1 / 6 (200 MHz). */
    aic_write32(reg, gates | 5U);
    aic_cmu_enable(reg, gates);
}
#endif

#if defined(BSP_USING_PWM) || defined(BSP_USING_CLOCK_TIMER)
static rt_uint32_t pwm_hz;

rt_uint32_t aic_pwm_clock_rate(void)
{
    return pwm_hz;
}

static void pwm_clock_init(void)
{
    rt_uint32_t pll = aic_read32(AIC_CMU_BASE + AIC_CMU_PLL_INT1_GEN);
    rt_ubase_t reg = AIC_CMU_BASE + AIC_CMU_PWM_REG;
    rt_uint64_t rate = 24000000ULL;
    rt_uint32_t div;

    /* Preserve the loader's PLL. Direct ELF boots may use OSC24M bypass. */
    if (pll & AIC_CMU_PLL_OUT)
    {
        if (!(pll & AIC_CMU_PLL_ENABLE) || !(pll & AIC_CMU_PLL_SYS_OUT))
        {
            return;
        }
        rate *= ((pll >> 8) & 0xffU) + 1;
        rate /= ((pll & 1U) + 1) * (((pll >> 4) & 3U) + 1);
    }
    div = (rate + 99999999U) / 100000000U;
    if (!div || div > AIC_CMU_PWM_DIV_MASK + 1)
    {
        return;
    }
    aic_write32(reg, (aic_read32(reg) & ~AIC_CMU_PWM_DIV_MASK) | (div - 1));
    aic_cmu_enable(reg, AIC_CMU_BUS_GATE | AIC_CMU_MODULE_GATE);
    pwm_hz = rate / div;
}
#endif

void aic_peripheral_clock_init(void)
{
#ifdef BSP_USING_I2C0
    aic_cmu_enable(AIC_CMU_BASE + AIC_CMU_I2C_REG(0), AIC_CMU_BUS_GATE);
#endif
#ifdef BSP_USING_I2C1
    aic_cmu_enable(AIC_CMU_BASE + AIC_CMU_I2C_REG(1), AIC_CMU_BUS_GATE);
#endif
#ifdef BSP_USING_I2C2
    aic_cmu_enable(AIC_CMU_BASE + AIC_CMU_I2C_REG(2), AIC_CMU_BUS_GATE);
#endif
#ifdef BSP_USING_I2C3
    aic_cmu_enable(AIC_CMU_BASE + AIC_CMU_I2C_REG(3), AIC_CMU_BUS_GATE);
#endif

#if defined(BSP_USING_GPAI) || defined(BSP_USING_TSEN)
    aic_cmu_enable(AIC_CMU_BASE + AIC_CMU_ADCIM_REG, AIC_CMU_BUS_GATE | AIC_CMU_MODULE_GATE);
#ifdef BSP_USING_GPAI
    aic_cmu_enable(AIC_CMU_BASE + AIC_CMU_GPAI_REG, AIC_CMU_BUS_GATE);
#endif
#ifdef BSP_USING_TSEN
    aic_cmu_enable(AIC_CMU_BASE + AIC_CMU_TSEN_REG, AIC_CMU_BUS_GATE);
#endif
#endif

#if defined(BSP_USING_PWM) || defined(BSP_USING_CLOCK_TIMER)
    pwm_clock_init();
#endif

#ifdef BSP_USING_CAN0
    aic_cmu_enable(AIC_CMU_BASE + AIC_CMU_CAN_REG(0), AIC_CMU_BUS_GATE);
#endif
#ifdef BSP_USING_CAN1
    aic_cmu_enable(AIC_CMU_BASE + AIC_CMU_CAN_REG(1), AIC_CMU_BUS_GATE);
#endif

#if defined(BSP_SPI_RX_DMA) || defined(BSP_SPI_TX_DMA) || defined(BSP_USING_AUDIO)
    aic_cmu_enable(AIC_CMU_BASE + AIC_CMU_DMA_REG, AIC_CMU_BUS_GATE);
#endif

#ifdef BSP_USING_GMAC0
    /* PLL_INT1 at 1.2 GHz: 25 MHz PHY crystal input and 50 MHz RMII. */
    aic_write32(AIC_CMU_BASE + AIC_CMU_CLK_OUT2, (1U << 16) | 47U);
    aic_cmu_enable(AIC_CMU_BASE + AIC_CMU_SYSCFG_REG, AIC_CMU_BUS_GATE);
    aic_write32(AIC_CMU_BASE + AIC_CMU_GMAC0_REG, 23U);
    aic_cmu_enable(AIC_CMU_BASE + AIC_CMU_GMAC0_REG, AIC_CMU_MODULE_GATE | AIC_CMU_BUS_GATE);
#endif
}

#if defined(BSP_USING_LVDS0) || defined(BSP_USING_LVDS1) || (defined(AIC_SOC_D21X) && defined(BSP_USING_AUDIO))
/* D21x User Manual 7.1, PLL configuration sequence. Keep the output
 * on OSC24M until the analog circuit has had 200 us to settle. D21x
 * Luban-Lite and Linux both use this delay for the v1.0 CMU. */
rt_err_t aic_pll_start(rt_ubase_t pll, rt_uint32_t factors, rt_uint32_t frac, rt_uint32_t sdm)
{
    rt_uint32_t value = aic_read32(pll) & ~AIC_CMU_PLL_OUT;
    rt_uint32_t actual;

    aic_write32(pll, value);
    aic_write32(pll, value & ~(AIC_CMU_PLL_ENABLE | AIC_CMU_PLL_SYS_OUT));
    aic_write32(pll, factors);
    aic_write32(pll + AIC_CMU_PLL_CFG_OFFSET, frac);
    aic_write32(pll + AIC_CMU_PLL_SDM_OFFSET, sdm);
    value = factors | AIC_CMU_PLL_ENABLE;
    aic_write32(pll, value);
    riscv_timer_us_delay(200);
    /* D13x 8.1.5.4. Keep consumers on the oscillator if lock fails. */
    rt_uint64_t start = riscv_timer_rdtime();
    while (!(aic_read32(pll) & AIC_CMU_PLL_LOCK))
    {
        if (riscv_timer_rdtime() - start >= AIC_CLINT_FREQ / 100U)
        {
            aic_write32(pll, factors);
            return -RT_ETIMEOUT;
        }
    }
    value |= AIC_CMU_PLL_SYS_OUT;
    aic_write32(pll, value);
    value |= AIC_CMU_PLL_OUT;
    aic_write32(pll, value);
    actual = aic_read32(pll);
    if ((actual & ~AIC_CMU_PLL_LOCK) != value)
    {
        rt_kprintf("CMU PLL 0x%x: wrote %08x, read %08x\n",
                   (unsigned int)(pll - AIC_CMU_BASE), value, actual);
        aic_write32(pll, factors);
        return -RT_EIO;
    }
    return RT_EOK;
}
#endif

#if defined(BSP_USING_LVDS0) || defined(BSP_USING_LVDS1)
rt_err_t aic_lvds_clock_enable(void)
{
    rt_ubase_t pll = AIC_CMU_BASE + AIC_CMU_PLL_FRA2_GEN;
    rt_uint32_t gates = AIC_CMU_BUS_GATE | AIC_CMU_MODULE_GATE;
    rt_uint32_t value;

    /* Hold both consumers in reset while changing the display PLL. */
    aic_write32(AIC_CMU_BASE + AIC_CMU_LVDS_REG, gates);
    aic_write32(AIC_CMU_BASE + AIC_CMU_DE_REG, gates | 5U);
    /* D21x manual 7.1.5.5. Default ICP, P=1, N=90, M=2 give
     * 24 MHz / 2 * 91 = 1092 MHz VCO and 364 MHz LVDS serial clock. */
    value = AIC_CMU_PLL_REG_GATE | (8U << 24) | AIC_CMU_PLL_USE_M |
            (90U << 8) | (2U << 4) | 1U;
    rt_err_t ret = aic_pll_start(pll, value, 0, 0);
    if (ret != RT_EOK)
    {
        return ret;
    }
    /* SCLK / 7 = 52 MHz pixels, PLL_INT1 / 6 = 200 MHz DE. */
    aic_write32(AIC_CMU_BASE + AIC_CMU_DISP_REG, 6U << 4);
    aic_cmu_enable(AIC_CMU_BASE + AIC_CMU_DE_REG, gates);
    aic_cmu_enable(AIC_CMU_BASE + AIC_CMU_LVDS_REG, gates);
    return RT_EOK;
}
#endif
