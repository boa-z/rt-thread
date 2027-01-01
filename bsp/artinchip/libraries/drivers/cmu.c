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

static void cmu_release_reset(rt_ubase_t address)
{
    rt_base_t level;

    rt_hw_us_delay(AIC_CMU_DELAY_US);
    level = rt_hw_interrupt_disable();
    aic_write32(address, aic_read32(address) | AIC_CMU_RESET_N);
    rt_hw_interrupt_enable(level);
    rt_hw_us_delay(AIC_CMU_DELAY_US);
}

void aic_cmu_enable(rt_ubase_t address, rt_uint32_t gates)
{
    rt_base_t level = rt_hw_interrupt_disable();

    aic_write32(address, aic_read32(address) | gates);
    rt_hw_interrupt_enable(level);
    cmu_release_reset(address);
}

/* D13x 8.1 and D21x 7.1. Read the loader's PLL_INT1 and PLL_FRA0
 * without retuning shared clocks. Round fractional rates up so storage
 * dividers never exceed a device's frequency limit. */
static rt_uint64_t cmu_pll_rate(rt_uint32_t reg)
{
    const rt_uint32_t ready = AIC_CMU_PLL_ENABLE | AIC_CMU_PLL_SYS_OUT | AIC_CMU_PLL_LOCK;
    rt_uint32_t pll = aic_read32(AIC_CMU_BASE + reg);
    rt_uint32_t div = (pll & 1U) + 1;
    rt_uint64_t rate = 24000000ULL;

    if (!(pll & AIC_CMU_PLL_OUT))
    {
        return rate;
    }
    if ((pll & ready) != ready)
    {
        return 0;
    }
    if (reg == AIC_CMU_PLL_INT1_GEN || (pll & AIC_CMU_PLL_USE_M))
    {
        div *= ((pll >> 4) & 3U) + 1;
    }
    rate *= ((pll >> 8) & 0xffU) + 1;
    if (reg == AIC_CMU_PLL_FRA0_GEN)
    {
        rt_uint32_t frac = aic_read32(AIC_CMU_BASE + AIC_CMU_PLL_FRA0_CFG);

        if (frac & AIC_CMU_FRAC_EN)
        {
            rate += (24000000ULL * (frac & AIC_CMU_FRAC_MASK) + AIC_CMU_FRAC_MASK - 1) /
                    AIC_CMU_FRAC_MASK;
        }
    }
    return (rate + div - 1) / div;
}

/* Linear module dividers encode divisors 1..32. Zero means unavailable. */
static rt_uint32_t cmu_divisor(rt_uint64_t rate, rt_uint32_t max_hz)
{
    rt_uint64_t div;

    if (!max_hz)
    {
        return 0;
    }
    div = (rate + max_hz - 1) / max_hz;
    return div <= AIC_CMU_MODULE_DIV_MASK + 1 ? div : 0;
}

#define MODULE_GATES (AIC_CMU_BUS_GATE | AIC_CMU_MODULE_GATE)

static rt_err_t cmu_module_start(rt_uint32_t reg, rt_uint32_t div, rt_bool_t reset)
{
    rt_ubase_t addr = AIC_CMU_BASE + reg;
    rt_uint32_t mask = MODULE_GATES | AIC_CMU_RESET_N | AIC_CMU_MODULE_DIV_MASK;
    rt_uint32_t value;
    rt_base_t level;

    if (!div || div > AIC_CMU_MODULE_DIV_MASK + 1)
    {
        return -RT_EINVAL;
    }
    level = rt_hw_interrupt_disable();
    value = (aic_read32(addr) & ~AIC_CMU_MODULE_DIV_MASK) | (div - 1) | MODULE_GATES;
    if (reset)
    {
        value &= ~AIC_CMU_RESET_N;
    }
    aic_write32(addr, value);
    /* Do not release a reset consumer with a rejected divider. */
    if ((aic_read32(addr) & mask) != (value & mask))
    {
        rt_hw_interrupt_enable(level);
        return -RT_EIO;
    }
    rt_hw_interrupt_enable(level);
    cmu_release_reset(addr);
    if ((aic_read32(addr) & mask) != (MODULE_GATES | AIC_CMU_RESET_N | (div - 1)))
    {
        return -RT_EIO;
    }
    return RT_EOK;
}

rt_uint32_t aic_storage_clock_enable(rt_uint32_t reg, rt_uint32_t max_hz)
{
    rt_uint64_t rate;
    rt_uint32_t div;

    if (reg != AIC_CMU_QSPI_REG(0) && reg != AIC_CMU_QSPI_REG(1) && reg != AIC_CMU_SDMC1_REG)
    {
        return 0;
    }
    rate = cmu_pll_rate(AIC_CMU_PLL_FRA0_GEN);
    div = cmu_divisor(rate, max_hz);
    if (!div || cmu_module_start(reg, div, RT_FALSE) != RT_EOK)
    {
        return 0;
    }
    return (rate + div - 1) / div;
}

#ifdef BSP_USING_GE
rt_err_t aic_ge_reset(void)
{
    rt_uint32_t div = cmu_divisor(cmu_pll_rate(AIC_CMU_PLL_INT1_GEN), 200000000U);

    if (!div)
    {
        /* Even a failed recovery must stop outstanding GE writes. */
        aic_write32(AIC_CMU_BASE + AIC_CMU_GE_REG, MODULE_GATES);
        return -RT_EIO;
    }
    return cmu_module_start(AIC_CMU_GE_REG, div, RT_TRUE);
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
    rt_uint64_t rate = cmu_pll_rate(AIC_CMU_PLL_INT1_GEN);
    rt_uint32_t div = cmu_divisor(rate, 100000000U);

    pwm_hz = 0;
    if (div && cmu_module_start(AIC_CMU_PWM_REG, div, RT_FALSE) == RT_EOK)
    {
        pwm_hz = rate / div;
    }
}
#endif

#ifdef BSP_USING_GMAC0
rt_err_t aic_gmac_clock_enable(void)
{
    rt_uint64_t rate = cmu_pll_rate(AIC_CMU_PLL_INT1_GEN);
    rt_uint32_t div = cmu_divisor(rate, 50000000U);

    /* RMII and the RTL8201F reference require exact 50 and 25 MHz. */
    if (!div || rate != 50000000ULL * div)
    {
        return -RT_EINVAL;
    }
    aic_write32(AIC_CMU_BASE + AIC_CMU_CLK_OUT2, (1U << 16) | (2 * div - 1));
    aic_cmu_enable(AIC_CMU_BASE + AIC_CMU_SYSCFG_REG, AIC_CMU_BUS_GATE);
    return cmu_module_start(AIC_CMU_GMAC0_REG, div, RT_TRUE);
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

#ifdef AIC_USING_GPDMA
    aic_cmu_enable(AIC_CMU_BASE + AIC_CMU_DMA_REG, AIC_CMU_BUS_GATE);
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
    rt_hw_us_delay(200);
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
    rt_uint32_t value;
    rt_uint32_t div = cmu_divisor(cmu_pll_rate(AIC_CMU_PLL_INT1_GEN), 200000000U);

    if (!div)
    {
        return -RT_EIO;
    }
    /* Hold both consumers in reset while changing the display PLL. */
    aic_write32(AIC_CMU_BASE + AIC_CMU_LVDS_REG, MODULE_GATES);
    aic_write32(AIC_CMU_BASE + AIC_CMU_DE_REG, MODULE_GATES | (div - 1));
    /* D21x manual 7.1.5.5. Default ICP, P=1, N=90, M=2 give
     * 24 MHz / 2 * 91 = 1092 MHz VCO and 364 MHz LVDS serial clock. */
    value = AIC_CMU_PLL_REG_GATE | (8U << 24) | AIC_CMU_PLL_USE_M |
            (90U << 8) | (2U << 4) | 1U;
    rt_err_t ret = aic_pll_start(pll, value, 0, 0);
    if (ret != RT_EOK)
    {
        return ret;
    }
    /* SCLK / 7 = 52 MHz pixels. DE runs at up to 200 MHz. */
    aic_write32(AIC_CMU_BASE + AIC_CMU_DISP_REG, 6U << 4);
    ret = cmu_module_start(AIC_CMU_DE_REG, div, RT_FALSE);
    if (ret != RT_EOK)
    {
        return ret;
    }
    aic_cmu_enable(AIC_CMU_BASE + AIC_CMU_LVDS_REG, MODULE_GATES);
    return RT_EOK;
}
#endif
