/*
 * SPDX-FileCopyrightText: Copyright (C) 2025-2026 Altera Corporation
 *
 * SPDX-License-Identifier: MIT-0
 */

#include <stdint.h>

#include "socfpga_defines.h"
#include "socfpga_sys_mngr_reg.h"
#include "socfpga_platform.h"


/*
 * Agilex5 A0 workaround detection mask.
 */
#define ALT_SYSMGR_SCRATCH_REG_POR_1_REVA_WORKAROUND_MASK 0x2U

socfpga_variant_t socfpga_platform_get_variant(void)
{
#ifdef AGILEX3
    return PLAT_AGILEX3;
#elif defined(AGILEX27)
    return PLAT_AGILEX27;
#else
    /* Simics/KM: no BOOT_SCRATCH_POR1 in model */
    return PLAT_AGILEX5_REVB;
#endif
}
