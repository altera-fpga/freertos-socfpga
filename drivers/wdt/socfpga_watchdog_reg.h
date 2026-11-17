/*
 * SPDX-FileCopyrightText: Copyright (C) 2025 Altera Corporation
 *
 * SPDX-License-Identifier: MIT-0
 *
 * Register defintions for SoC FPGA Watchdog timer
 */

/*
    File: Watchdog Timer Registers

    Register defintions for SoC FPGA Watchdog timer.
*/

/*
    Constants: Watchdog Timer constants

    GET_WDT_BASE_ADDRESS                    - Get base address.
    MAX_WATCHDOG_INSTANCES                  - Maximum watchdog instances.
    SOCFPGA_RESET_MANAGER_BASE              - Value: 0x10D11000U.
    WDT_PER1MODRST_OFFSET                   - Value: 0x28U.
    WDT0_RESET_BIT                          - Value: 0U.
    WDT1_RESET_BIT                          - Value: 1U.
    WDT2_RESET_BIT                          - Value: 2U.
    WDT3_RESET_BIT                          - Value: 3U.
    WDT4_RESET_BIT                          - Value: 26U.
    WDT_CR                                  - Control Register.
    WDT_TORR                                - Timeout Range Register.
    WDT_CCVR                                - Current Counter Value Register.
    WDT_CRR                                 - Counter Restart Register.
    WDT_STAT                                - Interrupt Status Register.
    WDT_EOI                                 - Interrupt Clear Register.
    WDT_COMP_PARAM_1                        - Component Parameters Register 1.
    WDT_COMP_VERSION                        - Component Version Register.
    WDT_COMP_TYPE                           - Component Type Register.
    WDT_CR_RPL_MASK                         - Value: 0x0000001CU.
    WDT_CR_RPL_POS                          - Value: 2U.
    WDT_CR_RMOD_MASK                        - Value: 0x00000002U.
    WDT_CR_RMOD_POS                         - Value: 1U.
    WDT_CR_WDT_EN_MASK                      - Value: 0x00000001U.
    WDT_CR_WDT_EN_POS                       - Value: 0U.
    WDT_TORR_TOP_INIT_MASK                  - Value: 0x000000F0U.
    WDT_TORR_TOP_INIT_POS                   - Value: 4U.
    WDT_TORR_TOP_MASK                       - Value: 0x0000000FU.
    WDT_TORR_TOP_POS                        - Value: 0U.
    WDT_CCVR_WDT_CCVR_MASK                  - Value: 0xFFFFFFFFU.
    WDT_CCVR_WDT_CCVR_POS                   - Value: 0U.
    WDT_CRR_WDT_CRR_MASK                    - Value: 0x000000FFU.
    WDT_CRR_WDT_CRR_POS                     - Value: 0U.
    WDT_CRR_RESTART_VAL                     - WDT Restart command.
    WDT_STAT_WDT_STAT_MASK                  - Value: 0x00000001U.
    WDT_STAT_WDT_STAT_POS                   - Value: 0U.
    WDT_EOI_WDT_EOI_MASK                    - Value: 0x00000001U.
    WDT_EOI_WDT_EOI_POS                     - Value: 0U.
    WDT_COMP_PARAM_1_WDT_CNT_WIDTH_MASK     - Value: 0x1F000000U.
    WDT_COMP_PARAM_1_WDT_CNT_WIDTH_POS      - Value: 24U.
    WDT_COMP_PARAM_1_WDT_DFLT_TOP_INIT_MASK - Value: 0x00F00000U.
    WDT_COMP_PARAM_1_WDT_DFLT_TOP_INIT_POS  - Value: 20U.
    WDT_COMP_PARAM_1_WDT_DFLT_TOP_MASK      - Value: 0x000F0000U.
    WDT_COMP_PARAM_1_WDT_DFLT_TOP_POS       - Value: 16U.
    WDT_COMP_PARAM_1_WDT_DFLT_RPL_MASK      - Value: 0x00001C00U.
    WDT_COMP_PARAM_1_WDT_DFLT_RPL_POS       - Value: 10U.
    WDT_COMP_PARAM_1_APB_DATA_WIDTH_MASK    - Value: 0x00000300U.
    WDT_COMP_PARAM_1_APB_DATA_WIDTH_POS     - Value: 8U.
    WDT_COMP_PARAM_1_WDT_PAUSE_MASK         - Value: 0x00000080U.
    WDT_COMP_PARAM_1_WDT_PAUSE_POS          - Value: 7U.
    WDT_COMP_PARAM_1_WDT_USE_FIX_TOP_MASK   - Value: 0x00000040U.
    WDT_COMP_PARAM_1_WDT_USE_FIX_TOP_POS    - Value: 6U.
    WDT_COMP_PARAM_1_WDT_HC_TOP_MASK        - Value: 0x00000020U.
    WDT_COMP_PARAM_1_WDT_HC_TOP_POS         - Value: 5U.
    WDT_COMP_PARAM_1_WDT_HC_RPL_MASK        - Value: 0x00000010U.
    WDT_COMP_PARAM_1_WDT_HC_RPL_POS         - Value: 4U.
    WDT_COMP_PARAM_1_WDT_HC_RMOD_MASK       - Value: 0x00000008U.
    WDT_COMP_PARAM_1_WDT_HC_RMOD_POS        - Value: 3U.
    WDT_COMP_PARAM_1_WDT_DUAL_TOP_MASK      - Value: 0x00000004U.
    WDT_COMP_PARAM_1_WDT_DUAL_TOP_POS       - Value: 2U.
    WDT_COMP_PARAM_1_WDT_DFLT_RMOD_MASK     - Value: 0x00000002U.
    WDT_COMP_PARAM_1_WDT_DFLT_RMOD_POS      - Value: 1U.
    WDT_COMP_PARAM_1_WDT_ALWAYS_EN_MASK     - Value: 0x00000001U.
    WDT_COMP_PARAM_1_WDT_ALWAYS_EN_POS      - Value: 0U.
    WDT_COMP_VERSION_WDT_COMP_VERSION_MASK  - Value: 0xFFFFFFFFU.
    WDT_COMP_VERSION_WDT_COMP_VERSION_POS   - Value: 0U.
    WDT_COMP_TYPE_WDT_COMP_TYPE_MASK        - Value: 0xFFFFFFFFU.
    WDT_COMP_TYPE_WDT_COMP_TYPE_POS         - Value: 0U.
*/

#ifndef __SOCFPGA_WATCHDOG_REG_H__
#define __SOCFPGA_WATCHDOG_REG_H__


/*Get base address*/
#ifdef AGILEX27
#define GET_WDT_BASE_ADDRESS(instance)    ((uint32_t)(((instance) == 4U) ? \
    0x0908D000U : (0x09078000U + ((instance) * 0x1000U))))
#else
#define GET_WDT_BASE_ADDRESS(instance)    ((uint32_t)(0x10D00200U + \
    ((instance) * 0x100U)))
#endif

/*Maximum watchdog instances*/
#define MAX_WATCHDOG_INSTANCES                     5U

#ifdef AGILEX27
/* AGILEX27 lsp_sys_free_clk; assumed from the DTS dw-apb-timer clock-frequency */
#define WDT_CLOCK_HZ                               125000000U
#endif

/*Reset Manager*/
#ifdef AGILEX27
#define SOCFPGA_RESET_MANAGER_BASE                 0x09161000U
#else
#define SOCFPGA_RESET_MANAGER_BASE                 0x10D11000U
#endif
#define WDT_PER1MODRST_OFFSET                      0x28U
#define WDT0_RESET_BIT                             0U
#define WDT1_RESET_BIT                             1U
#define WDT2_RESET_BIT                             2U
#define WDT3_RESET_BIT                             3U
#define WDT4_RESET_BIT                             26U

/* Control Register */
#define WDT_CR                                     0x0000U
/* Timeout Range Register */
#define WDT_TORR                                   0x0004U
/* Current Counter Value Register */
#define WDT_CCVR                                   0x0008U
/* Counter Restart Register */
#define WDT_CRR                                    0x000CU
/* Interrupt Status Register */
#define WDT_STAT                                   0x0010U
/* Interrupt Clear Register */
#define WDT_EOI                                    0x0014U
/* Component Parameters Register 1 */
#define WDT_COMP_PARAM_1                           0x00F4U
/* Component Version Register */
#define WDT_COMP_VERSION                           0x00F8U
/* Component Type Register */
#define WDT_COMP_TYPE                              0x00FCU

/* Bit fields of WDT_CR register */
#define WDT_CR_RPL_MASK                            0x0000001CU
#define WDT_CR_RPL_POS                             2U
#define WDT_CR_RMOD_MASK                           0x00000002U
#define WDT_CR_RMOD_POS                            1U
#define WDT_CR_WDT_EN_MASK                         0x00000001U
#define WDT_CR_WDT_EN_POS                          0U

/* Bit fields of WDT_TORR register */
#define WDT_TORR_TOP_INIT_MASK                     0x000000F0U
#define WDT_TORR_TOP_INIT_POS                      4U
#define WDT_TORR_TOP_MASK                          0x0000000FU
#define WDT_TORR_TOP_POS                           0U

/* Bit fields of WDT_CCVR register */
#define WDT_CCVR_WDT_CCVR_MASK                     0xFFFFFFFFU
#define WDT_CCVR_WDT_CCVR_POS                      0U

/* Bit fields of WDT_CRR register */
#define WDT_CRR_WDT_CRR_MASK                       0x000000FFU
#define WDT_CRR_WDT_CRR_POS                        0U

/*WDT Restart command*/
#define WDT_CRR_RESTART_VAL                        0x76U

/* Bit fields of WDT_STAT register */
#define WDT_STAT_WDT_STAT_MASK                     0x00000001U
#define WDT_STAT_WDT_STAT_POS                      0U

/* Bit fields of WDT_EOI register */
#define WDT_EOI_WDT_EOI_MASK                       0x00000001U
#define WDT_EOI_WDT_EOI_POS                        0U

/* Bit fields of WDT_COMP_PARAM_1 register */
#define WDT_COMP_PARAM_1_WDT_CNT_WIDTH_MASK        0x1F000000U
#define WDT_COMP_PARAM_1_WDT_CNT_WIDTH_POS         24U
#define WDT_COMP_PARAM_1_WDT_DFLT_TOP_INIT_MASK    0x00F00000U
#define WDT_COMP_PARAM_1_WDT_DFLT_TOP_INIT_POS     20U
#define WDT_COMP_PARAM_1_WDT_DFLT_TOP_MASK         0x000F0000U
#define WDT_COMP_PARAM_1_WDT_DFLT_TOP_POS          16U
#define WDT_COMP_PARAM_1_WDT_DFLT_RPL_MASK         0x00001C00U
#define WDT_COMP_PARAM_1_WDT_DFLT_RPL_POS          10U
#define WDT_COMP_PARAM_1_APB_DATA_WIDTH_MASK       0x00000300U
#define WDT_COMP_PARAM_1_APB_DATA_WIDTH_POS        8U
#define WDT_COMP_PARAM_1_WDT_PAUSE_MASK            0x00000080U
#define WDT_COMP_PARAM_1_WDT_PAUSE_POS             7U
#define WDT_COMP_PARAM_1_WDT_USE_FIX_TOP_MASK      0x00000040U
#define WDT_COMP_PARAM_1_WDT_USE_FIX_TOP_POS       6U
#define WDT_COMP_PARAM_1_WDT_HC_TOP_MASK           0x00000020U
#define WDT_COMP_PARAM_1_WDT_HC_TOP_POS            5U
#define WDT_COMP_PARAM_1_WDT_HC_RPL_MASK           0x00000010U
#define WDT_COMP_PARAM_1_WDT_HC_RPL_POS            4U
#define WDT_COMP_PARAM_1_WDT_HC_RMOD_MASK          0x00000008U
#define WDT_COMP_PARAM_1_WDT_HC_RMOD_POS           3U
#define WDT_COMP_PARAM_1_WDT_DUAL_TOP_MASK         0x00000004U
#define WDT_COMP_PARAM_1_WDT_DUAL_TOP_POS          2U
#define WDT_COMP_PARAM_1_WDT_DFLT_RMOD_MASK        0x00000002U
#define WDT_COMP_PARAM_1_WDT_DFLT_RMOD_POS         1U
#define WDT_COMP_PARAM_1_WDT_ALWAYS_EN_MASK        0x00000001U
#define WDT_COMP_PARAM_1_WDT_ALWAYS_EN_POS         0U

/* Bit fields of WDT_COMP_VERSION register */
#define WDT_COMP_VERSION_WDT_COMP_VERSION_MASK     0xFFFFFFFFU
#define WDT_COMP_VERSION_WDT_COMP_VERSION_POS      0U

/* Bit fields of WDT_COMP_TYPE register */
#define WDT_COMP_TYPE_WDT_COMP_TYPE_MASK           0xFFFFFFFFU
#define WDT_COMP_TYPE_WDT_COMP_TYPE_POS            0U

#endif
