/*
 * SPDX-FileCopyrightText: Copyright (C) 2025 Altera Corporation
 *
 * SPDX-License-Identifier: MIT-0
 *
 * HAL driver implementation for Clock manager
 */

/*
    File: Clock Manager Driver Implementation

    HAL driver implementation for Clock manager.
*/

#include <errno.h>
#include "socfpga_clk_mngr_reg.h"
#include "socfpga_sys_mngr_reg.h"
#include "socfpga_clk_mngr.h"
#include "socfpga_defines.h"
#include "osal_log.h"

#define CLK_SUCCESS    0U
#define CLK_ERROR      1U
#ifdef AGILEX27
#ifndef AGILEX27_OSC1_RATE_HZ
#define AGILEX27_OSC1_RATE_HZ             100000000U
#endif
#ifndef AGILEX27_INTOSC_DIV2_RATE_HZ
#define AGILEX27_INTOSC_DIV2_RATE_HZ      500000000U
#endif
#ifndef AGILEX27_F2S_RATE_HZ
#define AGILEX27_F2S_RATE_HZ              100000000U
#endif
#endif
/**
 * @brief Read Source VCO clock for given block
 */
static uint32_t pclk_mngr_get_src_ref_clk(uint32_t pll_glob_reg_val)
{
    uint32_t src_clk_value = 0U, ref_clk_value = 0U, aref_clk_div;
    uint32_t src_pll_value;
    src_pll_value = (pll_glob_reg_val & CLK_MNGR_PLLGLOB_PSRC_MASK) >>
            CLK_MNGR_PLLGLOB_PSRC_POS;
    /*The clock reference values were updated in Boot scratch register by ATF.*/
    switch (src_pll_value)
    {
        case PSRC_EOSC1_CLK:
            src_clk_value = RD_REG32(
                    SYS_MNGR_BASE_ADDR + SYS_MNGR_BOOT_SCRATCH_COLD1);
            break;

        case PSRC_CBINTOSC_CLK:
            src_clk_value = CLKMGR_INTOSC_CLOCK_RATE_HZ;
            break;

        case PSRC_F2S_FREE_CLK:
            src_clk_value = RD_REG32(
                    SYS_MNGR_BASE_ADDR + SYS_MNGR_BOOT_SCRATCH_COLD2);
            break;

        default:
            ERROR("Not a valid block to get clock frequency");
            break;

    }
    if (src_clk_value != 0U)
    {
        aref_clk_div = (pll_glob_reg_val & CLK_MNGR_PLLGLOB_AREFCLKDIV_MASK) >>
                CLK_MNGR_PLLGLOB_AREFCLKDIV_POS;
        if (aref_clk_div == 0U)
        {
            ERROR("aref_clk_div is 0");
            return ref_clk_value;
        }
        ref_clk_value = src_clk_value / aref_clk_div;
    }
    return ref_clk_value;
}

/*
    Function: pclk_mngr_get_clk

    Read Reference clock value of given PLL source
*/

static uint32_t pclk_mngr_get_clk(uint32_t clk_src_reg, uint32_t
        pll_channel_config_reg_main, uint32_t
        pll_channel_config_reg_peri)
{
    uint32_t src_clk;
    uint32_t clk_src, clk_mdiv, ref_clk_val = 0U;
    uint32_t clk_div_ctrl_reg_val = 0U, pll_channel_config_reg_val = 0U,
            pll_glob_reg_val = 0U, pll_clk_slice_div;
    clk_src = RD_REG32(clk_src_reg);
    src_clk = (uint32_t)((clk_src & CLK_MNGR_NOCCLK_SRC_MASK) >>
            CLK_MNGR_NOCCLK_SRC_POS);
    switch (src_clk)
    {
        case MAIN_PLL_CLK_SRC:
            clk_div_ctrl_reg_val = RD_REG32(
                    CLK_MNGR_BASE_ADDR + MAINPLL_CLK_MNGR_PLLM);
            pll_channel_config_reg_val = RD_REG32(pll_channel_config_reg_main);
            pll_glob_reg_val = RD_REG32(
                    CLK_MNGR_BASE_ADDR + MAINPLL_CLK_MNGR_PLLGLOB);
            break;

        case PERI_PLL_CLK_SRC:
            clk_div_ctrl_reg_val = RD_REG32(
                    CLK_MNGR_BASE_ADDR + PERPLL_CLK_MNGR_PLLM);
            pll_channel_config_reg_val = RD_REG32(pll_channel_config_reg_peri);
            pll_glob_reg_val = RD_REG32(
                    CLK_MNGR_BASE_ADDR + PERPLL_CLK_MNGR_PLLGLOB);
            break;

        default:
            ERROR(" Not a valid block to get clock frequency");
            break;
    }
    ref_clk_val = pclk_mngr_get_src_ref_clk(pll_glob_reg_val);
    if (ref_clk_val != 0U)
    {

        clk_mdiv = (clk_div_ctrl_reg_val & CLK_MNGR_PLLM_MDIV_MASK);
        ref_clk_val = ref_clk_val * clk_mdiv;

        pll_clk_slice_div = (pll_channel_config_reg_val &
                CLK_MNGR_PLLC0_DIV_MASK);
        if (pll_clk_slice_div == 0U)
        {
            ERROR(" PLL Clock Slice Div is 0 ");
            return ref_clk_val;
        }
        ref_clk_val = ref_clk_val / pll_clk_slice_div;
    }
    return ref_clk_val;
}

/*
    Function: pclk_mngr_get_l3_main_free_clk

    Read L3 Main Free clock
*/

static uint32_t pclk_mngr_get_l3_main_free_clk(void)
{
    uint32_t l3_main_free_clk = 0U;
    l3_main_free_clk = pclk_mngr_get_clk(
            CLK_MNGR_BASE_ADDR + MAINPLL_CLK_MNGR_NOCCLK, CLK_MNGR_BASE_ADDR +
            MAINPLL_CLK_MNGR_PLLC3, CLK_MNGR_BASE_ADDR + PERPLL_CLK_MNGR_PLLC1);
    return l3_main_free_clk;
}

#ifdef AGILEX27
/*
 * Agilex27 / KM parent reference rates (linux SoCDK DT defaults).
 * BOOT_SCRATCH_COLD1/2 override osc1 / f2s when ATF filled them.
 */
#define AGILEX27_OSC1_HZ               200000000U
#define AGILEX27_CB_INTOSC_DIV2_HZ     500000000U
#define AGILEX27_CB_INTOSC_DIV10_HZ    (AGILEX27_CB_INTOSC_DIV2_HZ / 5U)
#define AGILEX27_F2S_FREE_HZ           100000000U

/**
 * @brief GPPLL0 / free-clk / boot-clk parent rate (Hz)
 * @param src 0=osc1, 1=cb-intosc-div10 (PLL) or div2 (free/boot), 2=f2s
 * @param use_intosc_div10 true for GPPLL mux, false for free/boot mux
 *
 * Do not read BOOT_SCRATCH_COLD* here — that sysmgr window is unmapped on
 * Simics. Use ATF golden defaults instead.
 */
static uint32_t pclk_mngr_agilex27_parent_hz(uint32_t src, uint8_t use_intosc_div10)
{
    uint32_t hz = 0U;

    switch (src)
    {
        case 0U:
            hz = AGILEX27_OSC1_HZ;
            break;

        case 1U:
            hz = (use_intosc_div10 != 0U) ?
                    AGILEX27_CB_INTOSC_DIV10_HZ : AGILEX27_CB_INTOSC_DIV2_HZ;
            break;

        case 2U:
            hz = AGILEX27_F2S_FREE_HZ;
            break;

        default:
            break;
    }

    return hz;
}

/**
 * @brief GPPLL0 VCO rate
 */
static uint32_t pclk_mngr_agilex27_gppll0_vco(uint32_t parent_hz)
{
    uint32_t reg;
    uint32_t cr_n_hi;
    uint32_t cr_n_lo;
    uint32_t crhi_m;
    uint32_t n_div;
    uint32_t cr_fract;
    uint64_t vco_freq;
    uint8_t bypass;

    reg = RD_REG32(CLK_MNGR_GPPLL0_BASE_ADDR + AGILEX27_GPPLL_RATE_REG);
    bypass = ((reg & AGILEX27_GPPLL_BYPASS_DIV_MASK) != 0U) ? 1U : 0U;

    cr_n_hi = reg & AGILEX27_GPPLL_CR_N_HI_MASK;
    cr_n_lo = (reg & AGILEX27_GPPLL_CR_N_LO_MASK) >> AGILEX27_GPPLL_CR_N_LO_SHIFT;
    crhi_m = (reg & AGILEX27_GPPLL_CRHI_M_MASK) >> AGILEX27_GPPLL_CRHI_M_SHIFT;

    cr_fract = RD_REG32(CLK_MNGR_GPPLL0_BASE_ADDR + AGILEX27_GPPLL_FRACT_REG) &
            AGILEX27_GPPLL_FRACT_MASK;

    /* 0 represents 256 */
    if (cr_n_hi == 0U)
    {
        cr_n_hi = 256U;
    }
    if (cr_n_lo == 0U)
    {
        cr_n_lo = 256U;
    }

    n_div = (bypass != 0U) ? 1U : (cr_n_lo + cr_n_hi);

    /* vco = parent * (M + fract/2^24) / N */
    vco_freq = (uint64_t)parent_hz *
            (((uint64_t)crhi_m << 24) + (uint64_t)cr_fract);
    vco_freq /= ((uint64_t)n_div << 24);

    return (uint32_t)vco_freq;
}

/**
 * @brief GPPLL0 C1 output rate
 */
static uint32_t pclk_mngr_agilex27_gppll0_c1(uint32_t vco_hz)
{
    uint32_t reg;
    uint32_t crhi_c;
    uint32_t crlo_c;
    uint32_t c_div;
    uint8_t bypass;

    reg = RD_REG32(CLK_MNGR_GPPLL0_BASE_ADDR + AGILEX27_GPPLL_C1_REG);
    bypass = (((reg >> AGILEX27_GPPLL_C1_HI_SHIFT) &
            AGILEX27_GPPLL_BYPASS_DIV_MASK) != 0U) ? 1U : 0U;

    crlo_c = (reg >> AGILEX27_GPPLL_C1_LO_SHIFT) & AGILEX27_GPPLL_CR_C_MASK;
    crhi_c = (reg >> AGILEX27_GPPLL_C1_HI_SHIFT) & AGILEX27_GPPLL_CR_C_MASK;

    if (crhi_c == 0U)
    {
        crhi_c = 256U;
    }
    if (crlo_c == 0U)
    {
        crlo_c = 256U;
    }

    c_div = (bypass != 0U) ? 1U : (crhi_c + crlo_c);
    if (c_div == 0U)
    {
        return 0U;
    }

    return vco_hz / c_div;
}

/**
 * @brief boot_clk rate (STAT BOOTCLKSRC selects osc1 vs cb-intosc-div2)
 */
static uint32_t pclk_mngr_agilex27_boot_clk(void)
{
    uint32_t stat;
    uint32_t src;

    stat = RD_REG32(CLK_MNGR_BASE_ADDR + CLK_MNGR_STAT);
    src = (stat & CLK_MNGR_STAT_BOOTCLKSRC_MASK) >> CLK_MNGR_STAT_BOOTCLKSRC_POS;

    return pclk_mngr_agilex27_parent_hz(src, 0U);
}

/**
 * @brief lsp_noc_free_clk rate
 */
static uint32_t pclk_mngr_agilex27_lsp_noc_free(void)
{
    uint32_t ctr;
    uint32_t src;
    uint32_t cnt;
    uint32_t parent_hz = 0U;
    uint32_t pll_src;
    uint32_t vco;

    ctr = RD_REG32(CLK_MNGR_BASE_ADDR + AGILEX27_CLKMGR_LSPNOC_FREE_CTR);
    src = (ctr >> AGILEX27_CLKMGR_FREE_SRC_POS) & AGILEX27_CLKMGR_FREE_SRC_MASK;
    cnt = (ctr & AGILEX27_CLKMGR_FREE_CNT_MASK) + 1U;

    switch (src)
    {
        case 0U: /* gppll0-c1 */
            pll_src = RD_REG32(CLK_MNGR_BASE_ADDR + AGILEX27_CLKMGR_GPPLL0_SRC);
            pll_src = (pll_src >> AGILEX27_CLKMGR_PLL_SRC_POS) &
                    AGILEX27_CLKMGR_PLL_SRC_MASK;
            parent_hz = pclk_mngr_agilex27_parent_hz(pll_src, 1U);
            vco = pclk_mngr_agilex27_gppll0_vco(parent_hz);
            parent_hz = pclk_mngr_agilex27_gppll0_c1(vco);
            break;

        case 1U: /* osc1 */
            parent_hz = pclk_mngr_agilex27_parent_hz(0U, 0U);
            break;

        case 2U: /* cb-intosc-div2 */
            parent_hz = pclk_mngr_agilex27_parent_hz(1U, 0U);
            break;

        case 3U: /* f2s-free */
            parent_hz = pclk_mngr_agilex27_parent_hz(2U, 0U);
            break;

        default:
            break;
    }

    if ((parent_hz == 0U) || (cnt == 0U))
    {
        return 0U;
    }

    return parent_hz / cnt;
}
#endif

/**
 * @brief Read L4 SP clock (Agilex27 lsp_sp_clk)
 *
 * Chain: gppll0 → c1 → lsp_noc_free (+0x108) → lsp_sp NOCDIV (+0x10c[7:6]),
 * or boot_clk if BYPASS (+0xf0) bit 9 is set.
 */
static uint32_t pclk_mngr_get_l4_sp_clk(void)
{
    #ifdef AGILEX27
        uint32_t bypass;
        uint32_t nocdiv;
        uint32_t sp_div_exp;
        uint32_t parent_hz;
        uint32_t div;

        bypass = RD_REG32(CLK_MNGR_BASE_ADDR + AGILEX27_CLKMGR_BYPASS);
        if (((bypass >> AGILEX27_CLKMGR_LSP_SP_BYPASS_POS) & 1U) != 0U)
        {
            parent_hz = pclk_mngr_agilex27_boot_clk();
        }
        else
        {
            parent_hz = pclk_mngr_agilex27_lsp_noc_free();
        }

        if (parent_hz == 0U)
        {
            return 0U;
        }

        nocdiv = RD_REG32(CLK_MNGR_BASE_ADDR + AGILEX27_CLKMGR_NOCDIV);
        sp_div_exp = (nocdiv >> AGILEX27_CLKMGR_LSP_SP_DIV_POS) &
                ((1U << AGILEX27_CLKMGR_LSP_SP_DIV_WIDTH) - 1U);
        /*
         * The field encodes /1, /2, /4. Both 2 and 3 mean /4. On KM Simics
         * the field reads 3 and the boot clock is 500 MHz; 1<<3 would report
         * 62.5 MHz while the timer runs at 125 MHz.
         */
        if (sp_div_exp > 2U)
        {
            sp_div_exp = 2U;
        }
        div = 1U << sp_div_exp;

        return parent_hz / div;

    #else
        uint32_t l4_sp_clk, l4_sp_clk_div;
        l4_sp_clk = pclk_mngr_get_l3_main_free_clk();
        if (l4_sp_clk != 0U)
        {
            l4_sp_clk_div = RD_REG32(CLK_MNGR_BASE_ADDR + MAINPLL_CLK_MNGR_NOCDIV);
            l4_sp_clk_div = (l4_sp_clk_div & CLK_MNGR_NOCDIV_L4SPCLK_MASK) >>
                    CLK_MNGR_NOCDIV_L4SPCLK_POS;
            l4_sp_clk = l4_sp_clk >> l4_sp_clk_div;
        }
        return l4_sp_clk;
    #endif

}

/*
    Function: pclk_mngr_get_sp_timer_clk

    Read L4 Main clock
*/

static uint32_t pclk_mngr_get_sp_timer_clk(void)
{
    return pclk_mngr_get_l4_sp_clk();
}

/*
    Function: pclk_mngr_get_uart_clk

    Read L4 Sys Free clock
*/

static uint32_t pclk_mngr_get_uart_clk(void)
{
    return pclk_mngr_get_l4_sp_clk();
}

/*
    Function: pclk_mngr_get_i2c_clk

    Read L4 Sys Free clock
*/

static uint32_t pclk_mngr_get_i2c_clk(void)
{
    return pclk_mngr_get_l4_sp_clk();
}

/*
    Function: pclk_mngr_get_l4_sys_free_clk

    Read L4 Sys Free clock
*/

static uint32_t pclk_mngr_get_l4_sys_free_clk(void)
{
#ifdef AGILEX27
    /*
     * Agilex27 lsp_sys_free is derived from the same lsp_noc tree as lsp_sp.
     * MAINPLL NOCDIV math is Agilex5-only. KM ATF/model rate matches L4_SP
     * (~125 MHz) for this consumer class.
     */
    return pclk_mngr_get_l4_sp_clk();
#else
    uint32_t l4_sys_free_clk, l4_sys_free_clk_div;

    l4_sys_free_clk = pclk_mngr_get_l3_main_free_clk();
    if (l4_sys_free_clk != 0U)
    {
        l4_sys_free_clk_div = RD_REG32(
                CLK_MNGR_BASE_ADDR + MAINPLL_CLK_MNGR_NOCDIV);
        l4_sys_free_clk_div = (l4_sys_free_clk_div &
                CLK_MNGR_NOCDIV_L4SYSFREECLK_MASK) >>
                CLK_MNGR_NOCDIV_L4SYSFREECLK_POS;
        l4_sys_free_clk = l4_sys_free_clk >> l4_sys_free_clk_div;
    }
    return l4_sys_free_clk;
#endif
}

/*
    Function: pclk_mngr_get_wdt_clk

    Read WDT clock
*/

static uint32_t pclk_mngr_get_wdt_clk(void)
{
    return pclk_mngr_get_l4_sys_free_clk();
}

/**
 * @brief Read Osc1 / L4SYSTIMER clock
 */
static uint32_t pclk_mngr_get_osc1_timer_clk(void)
{
#ifdef AGILEX27
    /* KM L4SYSTIMER / osc1timer use lsp_sp (same as SP timers / UART). */
    return pclk_mngr_get_l4_sp_clk();
#else
    return pclk_mngr_get_l4_sys_free_clk();
#endif
}

/*
    Function: pclk_mngr_get_qspi_clk

    Read QSPI clock
*/

static uint32_t pclk_mngr_get_qspi_clk(void)
{
    uint32_t qspi_clk;
    /*The clock reference values were updated in Boot scratch0 register by ATF.*/
    qspi_clk = RD_REG32(SYS_MNGR_BASE_ADDR + SYS_MNGR_BOOT_SCRATCH_COLD0);
    qspi_clk = qspi_clk * QSPI_CLOCK_MULTIPLIER;
    return qspi_clk;
}


#ifndef AGILEX27
/**
 * @brief Read L4 Main clock
 */
static uint32_t pclk_mngr_get_l4_main_clk(void)
{
    uint32_t l4_main_clk;
    l4_main_clk = pclk_mngr_get_l3_main_free_clk();
    return l4_main_clk;
}
#endif

/*
    Function: pclk_mngr_get_sspi_clk

    Read SSPI clock
*/

static uint32_t pclk_mngr_get_sspi_clk(void)
{
#ifdef AGILEX27
    uint32_t val;
    uint32_t source;
    uint32_t noc_div;
    uint32_t ref_rate;
    uint32_t n_high;
    uint32_t n_low;
    uint32_t n_div;
    uint32_t multiplier;
    uint32_t fraction;
    uint32_t c_high;
    uint32_t c_low;
    uint32_t c_div;
    uint64_t rate;

    val = RD_REG32(CLK_MNGR_BASE_ADDR + 0x00F0U);
    if ((val & (1U << 9U)) != 0U)
    {
        val = RD_REG32(CLK_MNGR_BASE_ADDR + 0x0004U);
        return ((val & (1U << 25U)) != 0U) ?
                AGILEX27_INTOSC_DIV2_RATE_HZ : AGILEX27_OSC1_RATE_HZ;
    }

    val = RD_REG32(CLK_MNGR_BASE_ADDR + 0x0108U);
    source = (val >> 16U) & 7U;
    noc_div = (val & 0x7FFU) + 1U;
    switch (source)
    {
        case 0U:
            break;
        case 1U:
            return AGILEX27_OSC1_RATE_HZ / noc_div;
        case 2U:
            return AGILEX27_INTOSC_DIV2_RATE_HZ / noc_div;
        case 3U:
            return AGILEX27_F2S_RATE_HZ / noc_div;
        default:
            return 0U;
    }

    val = RD_REG32(CLK_MNGR_GPPLL0_BASE_ADDR + 0x0160U);
    source = (val >> 27U) & 3U;
    switch (source)
    {
        case 0U:
            ref_rate = AGILEX27_OSC1_RATE_HZ;
            break;
        case 1U:
            ref_rate = AGILEX27_INTOSC_DIV2_RATE_HZ / 5U;
            break;
        case 2U:
            ref_rate = AGILEX27_F2S_RATE_HZ;
            break;
        default:
            return 0U;
    }

    val = RD_REG32(CLK_MNGR_GPPLL0_BASE_ADDR + 0x0004U);
    n_high = val & 0xFFU;
    n_low = (val >> 9U) & 0xFFU;
    n_high = (n_high == 0U) ? 256U : n_high;
    n_low = (n_low == 0U) ? 256U : n_low;
    n_div = ((val & 0x100U) != 0U) ? 1U : n_high + n_low;
    multiplier = (val >> 20U) & 0x1FFU;
    fraction = RD_REG32(CLK_MNGR_GPPLL0_BASE_ADDR + 0x005CU) & 0xFFFFFFU;
    rate = (uint64_t)ref_rate * (((uint64_t)multiplier << 24U) + fraction);
    rate /= (uint64_t)n_div << 24U;

    val = RD_REG32(CLK_MNGR_GPPLL0_BASE_ADDR + 0x0028U);
    c_high = (val >> 23U) & 0xFFU;
    c_low = (val >> 14U) & 0xFFU;
    c_high = (c_high == 0U) ? 256U : c_high;
    c_low = (c_low == 0U) ? 256U : c_low;
    c_div = (((val >> 23U) & 0x100U) != 0U) ? 1U : c_high + c_low;
    rate = rate / c_div / noc_div;
    return (rate <= UINT32_MAX) ? (uint32_t)rate : 0U;
#else
    uint32_t sspi_clk;
    sspi_clk = pclk_mngr_get_l4_main_clk();
    return sspi_clk;
#endif
}

/*
    Function: pclk_mngr_get_l4_mp_clk

    Read L4 MP clock
*/

static uint32_t pclk_mngr_get_l4_mp_clk(void)
{
    uint32_t l4_mp_clk, l4_mp_clk_div;
    l4_mp_clk = pclk_mngr_get_l3_main_free_clk();
    if (l4_mp_clk != 0U)
    {
        l4_mp_clk_div = RD_REG32(CLK_MNGR_BASE_ADDR + MAINPLL_CLK_MNGR_NOCDIV);
        l4_mp_clk_div = (l4_mp_clk_div & CLK_MNGR_NOCDIV_L4MPCLK_MASK) >>
                CLK_MNGR_EN_L4MPCLKEN_POS;
        l4_mp_clk = l4_mp_clk >> l4_mp_clk_div;
    }
    return l4_mp_clk;
}

/*
    Function: pclk_mngr_get_sdmmc_clk

    Get SDMMC clock
*/

static uint32_t pclk_mngr_get_sdmmc_clk(void)
{
    uint32_t sdmmc_clk;
    sdmmc_clk = pclk_mngr_get_l4_mp_clk();
    return sdmmc_clk;
}

/*
    Function: pclk_mngr_get_mpu_clk

    Get MPU clock
*/

static uint32_t pclk_mngr_get_mpu_clk(void)
{
    uint32_t mpu_clk = 0U;
    mpu_clk = pclk_mngr_get_clk(CLK_MNGR_BASE_ADDR + CLK_MNGR_DSUCTR,
            CLK_MNGR_BASE_ADDR + MAINPLL_CLK_MNGR_PLLC2, CLK_MNGR_BASE_ADDR +
            PERPLL_CLK_MNGR_PLLC0);
    return mpu_clk;
}

/*
    Function: pclk_mngr_set_l4_sys_free_clk_div

    Set L4 Sys Free clock divisor
*/

static uint32_t pclk_mngr_set_l4_sys_free_clk_div(uint8_t divisor)
{
    uint32_t reg_val = RD_REG32(CLK_MNGR_BASE_ADDR + MAINPLL_CLK_MNGR_NOCDIV);
    reg_val &= ~CLK_MNGR_NOCDIV_L4SYSFREECLK_MASK;
    if (divisor == 1U)
    {
        reg_val |= (0U << CLK_MNGR_NOCDIV_L4SYSFREECLK_POS);
    }
    else if (divisor == 2U)
    {
        reg_val |= 1U << CLK_MNGR_NOCDIV_L4SYSFREECLK_POS;
    }
    else if (divisor == 4U)
    {
        reg_val |= 2U << CLK_MNGR_NOCDIV_L4SYSFREECLK_POS;
    }
    else
    {
        ERROR("Not a valid divisor for the block");
        return -EINVAL;
    }
    WR_REG32(CLK_MNGR_BASE_ADDR + MAINPLL_CLK_MNGR_NOCDIV, reg_val);
    return 0;
}

/*
    Function: pclk_mngr_set_l4_mp_clk_div

    Set L4 MP clock divisor
*/

static uint32_t pclk_mngr_set_l4_mp_clk_div(uint8_t divisor)
{
    uint32_t reg_val = RD_REG32(CLK_MNGR_BASE_ADDR + MAINPLL_CLK_MNGR_NOCDIV);
    reg_val &= ~CLK_MNGR_NOCDIV_L4MPCLK_MASK;
    if (divisor == 1U)
    {
        reg_val |= (0U << CLK_MNGR_NOCDIV_L4MPCLK_POS);
    }
    else if (divisor == 2U)
    {
        reg_val |= 1U << CLK_MNGR_NOCDIV_L4MPCLK_POS;
    }
    else
    {
        ERROR("Not a valid divisor for the block");
        return -EINVAL;
    }
    WR_REG32(CLK_MNGR_BASE_ADDR + MAINPLL_CLK_MNGR_NOCDIV, reg_val);
    return 0;
}

/*
    Function: pclk_mngr_set_l4_sp_clk_div

    Set L4 SP clock divisor
*/

static uint32_t pclk_mngr_set_l4_sp_clk_div(uint8_t divisor)
{
    uint32_t reg_val = RD_REG32(CLK_MNGR_BASE_ADDR + MAINPLL_CLK_MNGR_NOCDIV);
    reg_val &= ~CLK_MNGR_NOCDIV_L4SPCLK_MASK;
    if (divisor == 1U)
    {
        reg_val |= (0U << CLK_MNGR_NOCDIV_L4SPCLK_POS);
    }
    else if (divisor == 2U)
    {
        reg_val |= 1U << CLK_MNGR_NOCDIV_L4SPCLK_POS;
    }
    else if (divisor == 4U)
    {
        reg_val |= 2U << CLK_MNGR_NOCDIV_L4SPCLK_POS;
    }
    else
    {
        ERROR("Not a valid divisor for the block");
        return -EINVAL;
    }
    WR_REG32(CLK_MNGR_BASE_ADDR + MAINPLL_CLK_MNGR_NOCDIV, reg_val);
    return 0;
}

/*
    Function: pclk_mngr_set_soft_phy_div

    Set Soft PHY clock divisor
*/

static uint32_t pclk_mngr_set_soft_phy_div(uint8_t divisor)
{
    uint32_t reg_val = RD_REG32(CLK_MNGR_BASE_ADDR + MAINPLL_CLK_MNGR_NOCDIV);
    reg_val &= ~CLK_MNGR_NOCDIV_SOFTPHYDIV_MASK;
    if (divisor == 1U)
    {
        reg_val |= ((uint32_t)0 << CLK_MNGR_NOCDIV_SOFTPHYDIV_POS);
    }
    else if (divisor == 2U)
    {
        reg_val |= (uint32_t)1 << CLK_MNGR_NOCDIV_SOFTPHYDIV_POS;
    }
    else if (divisor == 4U)
    {
        reg_val |= (uint32_t)2 << CLK_MNGR_NOCDIV_SOFTPHYDIV_POS;
    }
    else
    {
        ERROR("Not a valid divisor for the block");
        return -EINVAL;
    }
    WR_REG32(CLK_MNGR_BASE_ADDR + MAINPLL_CLK_MNGR_NOCDIV, reg_val);
    return 0;
}

/*
    Function: pclk_mngr_set_ccu_div

    Set CCU clock divisor
*/

static uint32_t pclk_mngr_set_ccu_div(uint8_t divisor)
{
    uint32_t reg_val = RD_REG32(CLK_MNGR_BASE_ADDR + MAINPLL_CLK_MNGR_NOCDIV);
    reg_val &= ~CLK_MNGR_NOCDIV_CCUDIV_MASK;
    if (divisor == 1U)
    {
        reg_val |= ((uint32_t)0 << CLK_MNGR_NOCDIV_CCUDIV_POS);
    }
    else if (divisor == 2U)
    {
        reg_val |= (uint32_t)1 << CLK_MNGR_NOCDIV_CCUDIV_POS;
    }
    else
    {
        ERROR("Not a valid divisor for the block");
        return -EINVAL;
    }
    WR_REG32(CLK_MNGR_BASE_ADDR + MAINPLL_CLK_MNGR_NOCDIV, reg_val);
    return 0;
}

/*
    Function: pclk_mngr_set_mpu_periph_div

    Set MPU Peripheral clock divisor
*/

static uint32_t pclk_mngr_set_mpu_periph_div(uint8_t divisor)
{
    uint32_t reg_val = RD_REG32(CLK_MNGR_BASE_ADDR + MAINPLL_CLK_MNGR_NOCDIV);
    reg_val &= ~CLK_MNGR_NOCDIV_MPUPERIPHDIV_MASK;
    if (divisor == 1U)
    {
        reg_val |= ((uint32_t)0 << CLK_MNGR_NOCDIV_MPUPERIPHDIV_POS);
    }
    else if (divisor == 2U)
    {
        reg_val |= (uint32_t)1 << CLK_MNGR_NOCDIV_MPUPERIPHDIV_POS;
    }
    else if (divisor == 4U)
    {
        reg_val |= (uint32_t)2 << CLK_MNGR_NOCDIV_MPUPERIPHDIV_POS;
    }
    else
    {
        ERROR("Not a valid divisor for the block");
        return -EINVAL;
    }
    WR_REG32(CLK_MNGR_BASE_ADDR + MAINPLL_CLK_MNGR_NOCDIV, reg_val);
    return 0;
}

/*
    Function: pclk_mngr_set_cs_clk_div

    Set CS clock divisor
*/

static uint32_t pclk_mngr_set_cs_clk_div(uint8_t divisor)
{
    uint32_t reg_val = RD_REG32(CLK_MNGR_BASE_ADDR + MAINPLL_CLK_MNGR_NOCDIV);
    reg_val &= ~CLK_MNGR_NOCDIV_CSCLK_MASK;
    if (divisor == 1U)
    {
        reg_val |= ((uint32_t)0 << CLK_MNGR_NOCDIV_CSCLK_POS);
    }
    else if (divisor == 2U)
    {
        reg_val |= (uint32_t)1 << CLK_MNGR_NOCDIV_CSCLK_POS;
    }
    else if (divisor == 4U)
    {
        reg_val |= (uint32_t)2 << CLK_MNGR_NOCDIV_CSCLK_POS;
    }
    else if (divisor == 8U)
    {
        reg_val |= (uint32_t)3 << CLK_MNGR_NOCDIV_CSCLK_POS;
    }
    else
    {
        ERROR("Not a valid divisor for the block");
        return -EINVAL;
    }
    WR_REG32(CLK_MNGR_BASE_ADDR + MAINPLL_CLK_MNGR_NOCDIV, reg_val);
    return 0;
}

/*
    Function: pclk_mngr_set_cs_trace_clk_div

    Set CS Trace clock divisor
*/

static uint32_t pclk_mngr_set_cs_trace_clk_div(uint8_t divisor)
{
    uint32_t reg_val = RD_REG32(CLK_MNGR_BASE_ADDR + MAINPLL_CLK_MNGR_NOCDIV);
    reg_val &= ~CLK_MNGR_NOCDIV_CSTRACECLK_MASK;
    if (divisor == 1U)
    {
        reg_val |= ((uint32_t)0 << CLK_MNGR_NOCDIV_CSTRACECLK_POS);
    }
    else if (divisor == 2U)
    {
        reg_val |= (uint32_t)1 << CLK_MNGR_NOCDIV_CSTRACECLK_POS;
    }
    else if (divisor == 4U)
    {
        reg_val |= (uint32_t)2 << CLK_MNGR_NOCDIV_CSTRACECLK_POS;
    }
    else if (divisor == 8U)
    {
        reg_val |= (uint32_t)3 << CLK_MNGR_NOCDIV_CSTRACECLK_POS;
    }
    else
    {
        ERROR("Not a valid divisor for the block");
        return -EINVAL;
    }
    WR_REG32(CLK_MNGR_BASE_ADDR + MAINPLL_CLK_MNGR_NOCDIV, reg_val);
    return 0;
}

/*
    Function: pclk_mngr_set_cs_pdbg_clk_div

    Set CS PDBG clock divisor
*/

static uint32_t pclk_mngr_set_cs_pdbg_clk_div(uint8_t divisor)
{
    uint32_t reg_val = RD_REG32(CLK_MNGR_BASE_ADDR + MAINPLL_CLK_MNGR_NOCDIV);
    reg_val &= ~CLK_MNGR_NOCDIV_CSPDBGCLK_MASK;
    if (divisor == 1U)
    {
        reg_val |= ((uint32_t)0 << CLK_MNGR_NOCDIV_CSPDBGCLK_POS);
    }
    else if (divisor == 2U)
    {
        reg_val |= (uint32_t)1 << CLK_MNGR_NOCDIV_CSPDBGCLK_POS;
    }
    else if (divisor == 4U)
    {
        reg_val |= (uint32_t)2 << CLK_MNGR_NOCDIV_CSPDBGCLK_POS;
    }
    else if (divisor == 8U)
    {
        reg_val |= (uint32_t)3 << CLK_MNGR_NOCDIV_CSPDBGCLK_POS;
    }
    else
    {
        ERROR("Not a valid divisor for the block");
        return -EINVAL;
    }
    WR_REG32(CLK_MNGR_BASE_ADDR + MAINPLL_CLK_MNGR_NOCDIV, reg_val);
    return 0;
}

/*
    Function: pclk_mngr_get_l4_sys_free_clk_div

    Get L4 Sys Free clock divisor
*/

static uint8_t pclk_mngr_get_l4_sys_free_clk_div(void)
{
    uint32_t reg_val = RD_REG32(CLK_MNGR_BASE_ADDR + MAINPLL_CLK_MNGR_NOCDIV);
    uint32_t div = (reg_val >> CLK_MNGR_NOCDIV_L4SYSFREECLK_POS) & 3U;

    if (div == 2U)
    {
        return 4U;
    }
    if (div == 1U)
    {
        return 2U;
    }
    if (div == 0U)
    {
        return 0U;
    }
    return -EINVAL;
}

/*
    Function: pclk_mngr_get_l4_mp_clk_div

    Get L4 MP clock divisor
*/

static uint8_t pclk_mngr_get_l4_mp_clk_div(void)
{
    uint32_t reg_val = RD_REG32(CLK_MNGR_BASE_ADDR + MAINPLL_CLK_MNGR_NOCDIV);
    uint32_t div = (reg_val >> CLK_MNGR_NOCDIV_L4MPCLK_POS) & 3U;

    if (div == 1U)
    {
        return 2U;
    }
    if (div == 0U)
    {
        return 0U;
    }
    return -EINVAL;
}

/*
    Function: pclk_mngr_get_l4_sp_clk_div

    Get L4 SP clock divisor
*/

static uint8_t pclk_mngr_get_l4_sp_clk_div(void)
{
    uint32_t reg_val = RD_REG32(CLK_MNGR_BASE_ADDR + MAINPLL_CLK_MNGR_NOCDIV);
    uint32_t div = (reg_val >> CLK_MNGR_NOCDIV_L4SPCLK_POS) & 3U;

    if (div == 2U)
    {
        return 4U;
    }
    if (div == 1U)
    {
        return 2U;
    }
    if (div == 0U)
    {
        return 0U;
    }
    return -EINVAL;
}

/*
    Function: pclk_mngr_get_soft_phy_div

    Get Soft PHY clock divisor
*/

static uint8_t pclk_mngr_get_soft_phy_div(void)
{
    uint32_t reg_val = RD_REG32(CLK_MNGR_BASE_ADDR + MAINPLL_CLK_MNGR_NOCDIV);
    uint32_t div = (reg_val >> CLK_MNGR_NOCDIV_SOFTPHYDIV_POS) & 3U;

    if (div == 2U)
    {
        return 4U;
    }
    if (div == 1U)
    {
        return 2U;
    }
    if (div == 0U)
    {
        return 0U;
    }
    return -EINVAL;
}

/*
    Function: pclk_mngr_get_ccu_div

    Get CCU clock divisor
*/

static uint8_t pclk_mngr_get_ccu_div(void)
{
    uint32_t reg_val = RD_REG32(CLK_MNGR_BASE_ADDR + MAINPLL_CLK_MNGR_NOCDIV);
    uint32_t div = (reg_val >> CLK_MNGR_NOCDIV_CCUDIV_POS) & 3U;

    if (div == 1U)
    {
        return 2U;
    }
    if (div == 0U)
    {
        return 0U;
    }
    return -EINVAL;
}

/*
    Function: pclk_mngr_get_mpu_periph_div

    Get MPU Peripheral clock divisor
*/

static uint8_t pclk_mngr_get_mpu_periph_div(void)
{
    uint32_t reg_val = RD_REG32(CLK_MNGR_BASE_ADDR + MAINPLL_CLK_MNGR_NOCDIV);
    uint32_t div = (reg_val >> CLK_MNGR_NOCDIV_MPUPERIPHDIV_POS) & 3U;

    if (div == 2U)
    {
        return 4U;
    }
    if (div == 1U)
    {
        return 2U;
    }
    if (div == 0U)
    {
        return 0U;
    }
    return -EINVAL;
}

/*
    Function: pclk_mngr_get_cs_clk_div

    Get CS clock divisor
*/

static uint8_t pclk_mngr_get_cs_clk_div(void)
{
    uint32_t reg_val = RD_REG32(CLK_MNGR_BASE_ADDR + MAINPLL_CLK_MNGR_NOCDIV);
    uint32_t div = (reg_val >> CLK_MNGR_NOCDIV_CSCLK_POS) & 3U;

    if (div == 3U)
    {
        return 8U;
    }
    if (div == 2U)
    {
        return 4U;
    }
    if (div == 1U)
    {
        return 2U;
    }
    if (div == 0U)
    {
        return 0U;
    }
    return -EINVAL;
}

/*
    Function: pclk_mngr_get_cs_trace_clk_div

    Get CS Trace clock divisor
*/

static uint8_t pclk_mngr_get_cs_trace_clk_div(void)
{
    uint32_t reg_val = RD_REG32(CLK_MNGR_BASE_ADDR + MAINPLL_CLK_MNGR_NOCDIV);
    uint32_t div = (reg_val >> CLK_MNGR_NOCDIV_CSTRACECLK_POS) & 3U;

    if (div == 3U)
    {
        return 8U;
    }
    if (div == 2U)
    {
        return 4U;
    }
    if (div == 1U)
    {
        return 2U;
    }
    if (div == 0U)
    {
        return 0U;
    }
    return -EINVAL;
}

/*
    Function: pclk_mngr_get_cs_pdbg_clk_div

    Get CS PDBG clock divisor
*/

static uint8_t pclk_mngr_get_cs_pdbg_clk_div(void)
{
    uint32_t reg_val = RD_REG32(CLK_MNGR_BASE_ADDR + MAINPLL_CLK_MNGR_NOCDIV);
    uint32_t div = (reg_val >> CLK_MNGR_NOCDIV_CSPDBGCLK_POS) & 3U;

    if (div == 3U)
    {
        return 8U;
    }
    if (div == 2U)
    {
        return 4U;
    }
    if (div == 1U)
    {
        return 2U;
    }
    if (div == 0U)
    {
        return 0U;
    }
    return -EINVAL;
}

int32_t clk_mngr_get_clk(clock_block_t clock_block_name, uint32_t *pclock_rate)
{
    int32_t l_ret = 0;
    switch (clock_block_name)
    {
        case CLOCK_MPU:
            *pclock_rate = pclk_mngr_get_mpu_clk();
            break;

        case CLOCK_SDMMC:
            *pclock_rate = pclk_mngr_get_sdmmc_clk();
            break;

        case CLOCK_QSPI:
            *pclock_rate = pclk_mngr_get_qspi_clk();
            break;

        case CLOCK_SP_TIMER:
            *pclock_rate = pclk_mngr_get_sp_timer_clk();
            break;
        case CLOCK_OSC1TIMER:
            *pclock_rate = pclk_mngr_get_osc1_timer_clk();
            break;
        case CLOCK_SSPI:
            *pclock_rate = pclk_mngr_get_sspi_clk();
            break;

        case CLOCK_UART:
            *pclock_rate = pclk_mngr_get_uart_clk();
            break;

        case CLOCK_WDT:
            *pclock_rate = pclk_mngr_get_wdt_clk();
            break;

        case CLOCK_I2C:
            *pclock_rate = pclk_mngr_get_i2c_clk();
            break;

        default:
            ERROR(" Not a valid block to get clock frequency");
            *pclock_rate = 0U;
            break;
    }

    if (*pclock_rate == 0U)
    {
        l_ret = -EINVAL;
    }
    return l_ret;
}

int32_t clk_mngr_set_divisor(uint32_t clock_type, uint8_t divisor)
{
    int32_t ret = 1;
    switch (clock_type)
    {
        case L4_SYS_FREE_CLK:
            if (pclk_mngr_set_l4_sys_free_clk_div(divisor) != 0U)
            {
                ret = -1;
            }
            break;

        case L4_MP_CLK:
            if (pclk_mngr_set_l4_mp_clk_div(divisor) != 0U)
            {
                ret = -1;
            }
            break;

        case L4_SP_CLK:
            if (pclk_mngr_set_l4_sp_clk_div(divisor) != 0U)
            {
                ret = -1;
            }
            break;

        case SOFT_PHY_DIV:
            if (pclk_mngr_set_soft_phy_div(divisor) != 0U)
            {
                ret = -1;
            }
            break;

        case CCU_DIV:
            if (pclk_mngr_set_ccu_div(divisor) != 0U)
            {
                ret = -1;
            }
            break;

        case MPU_PERIPH_DIV:
            if (pclk_mngr_set_mpu_periph_div(divisor) != 0U)
            {
                ret = -1;
            }
            break;

        case CS_CLK:
            if (pclk_mngr_set_cs_clk_div(divisor) != 0U)
            {
                ret = -1;
            }
            break;

        case CS_TRACE_CLK:
            if (pclk_mngr_set_cs_trace_clk_div(divisor) != 0U)
            {
                ret = -1;
            }
            break;

        case CS_PDBG_CLK:
            if (pclk_mngr_set_cs_pdbg_clk_div(divisor) != 0U)
            {
                ret = -1;
            }
            break;

        default:
            ERROR("Not a valid clock type");
            ret = -1;
            break;
    }

    if (ret == -1)
    {
        return -EINVAL;
    }

    return 0;
}

int32_t clk_mngr_get_divisor(uint32_t clock_type, uint8_t *divisor)
{
    switch (clock_type)
    {
        case L4_SYS_FREE_CLK:
            *divisor = pclk_mngr_get_l4_sys_free_clk_div();
            break;

        case L4_MP_CLK:
            *divisor = pclk_mngr_get_l4_mp_clk_div();
            break;

        case L4_SP_CLK:
            *divisor = pclk_mngr_get_l4_sp_clk_div();
            break;

        case SOFT_PHY_DIV:
            *divisor = pclk_mngr_get_soft_phy_div();
            break;

        case CCU_DIV:
            *divisor = pclk_mngr_get_ccu_div();
            break;

        case MPU_PERIPH_DIV:
            *divisor = pclk_mngr_get_mpu_periph_div();
            break;

        case CS_CLK:
            *divisor = pclk_mngr_get_cs_clk_div();
            break;

        case CS_TRACE_CLK:
            *divisor = pclk_mngr_get_cs_trace_clk_div();
            break;

        case CS_PDBG_CLK:
            *divisor = pclk_mngr_get_cs_pdbg_clk_div();
            break;

        default:
            ERROR("Not a valid clock type");
            *divisor = 0U;
            break;
    }

    if (*divisor == 0U)
    {
        return -EINVAL;
    }
    return 0;
}
