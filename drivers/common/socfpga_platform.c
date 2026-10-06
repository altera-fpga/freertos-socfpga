/*
 * SPDX-FileCopyrightText: Copyright (C) 2025-2026 Altera Corporation
 *
 * SPDX-License-Identifier: MIT-0
 */

#include "socfpga_platform.h"

socfpga_variant_t socfpga_platform_get_variant(void)
{
#ifdef AGILEX3
    return PLAT_AGILEX3;
#else
    return PLAT_AGILEX5_REVB;
#endif
}
