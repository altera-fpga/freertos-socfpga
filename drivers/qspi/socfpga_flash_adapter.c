#ifdef AGILEX72
/*
 * SPDX-FileCopyrightText: Copyright (C) 2025 Altera Corporation
 *
 * SPDX-License-Identifier: MIT-0
 *
 * Adapter layer implementation for QSPI
 */

#include "socfpga_flash.h"
#include "socfpga_qspi.h"
#include "socfpga_flash_adapter.h"

int parse_m25_q_parameters(void *phandle, struct sfdp_object *sfdp)
{
        uint32_t density = 0U;
        uint32_t page_parameters = 0U;
        uint32_t table_index;
        uint64_t density_bits;
    qspi_descriptor_t *qspi_handle = (qspi_descriptor_t *)phandle;
        if ((qspi_handle == NULL) || (sfdp == NULL) ||
                        (sfdp->std_header.num_parameter_tables > MAX_PARAM_HEADERS))
    {
                return -EINVAL;
        }
        for (table_index = 0U; table_index < sfdp->std_header.num_parameter_tables;
                        table_index++)
        {
                if ((sfdp->param_header[table_index].param_id == 0U) &&
                                (sfdp->param_header[table_index].major_rev == 1U))
                {
                        break;
                }
        }
        if ((table_index == sfdp->std_header.num_parameter_tables) ||
                        (sfdp->param_header[table_index].parameter_length < 2U))
        {
                return -EIO;
        }
        uint32_t table_address = sfdp->param_header[table_index].parameter_table_offset;
        if (qspi_read_sfdp(table_address + 4U, sizeof(density), &density) != QSPI_OK)
        {
                return -EIO;
        }
        if ((density & (1U << 31U)) != 0U)
        {
                uint32_t exponent = density & 0x7FFFFFFFU;
                if ((exponent < 3U) || (exponent >= 64U))
                {
                        return -EIO;
                }
                density_bits = UINT64_C(1) << exponent;
        }
        else
        {
                density_bits = (uint64_t)density + 1U;
        }
        qspi_handle->flash_size = density_bits / 8U;
        sfdp->param_table[table_index].flash_size = qspi_handle->flash_size;
        qspi_handle->page_size = QSPI_PAGE_SIZE;
        if (sfdp->param_header[table_index].parameter_length >= 11U)
        {
                if (qspi_read_sfdp(table_address + 40U, sizeof(page_parameters),
                                &page_parameters) != QSPI_OK)
                {
                        return -EIO;
                }
                uint32_t page_exponent = (page_parameters >> 4U) & 0xFU;
                if (page_exponent != 0U)
                {
                        qspi_handle->page_size = 1U << page_exponent;
                }
        }
        if ((qspi_handle->flash_size == 0U) ||
                        (qspi_handle->page_size != QSPI_PAGE_SIZE))
        {
                return -EIO;
    }
    /*These parameters are to be used with the
     * Micron M25Q flash chip
     */
    qspi_handle->inst_width = M25Q_INST_WIDTH;
    qspi_handle->data_width = M25Q_DATA_WIDTH;
    qspi_handle->addr_width = M25Q_ADDR_WIDTH;
    qspi_handle->baud_div = M25Q_BAUDDIV;
    qspi_handle->sector_size = M25Q_SECTOR_SIZE;
    qspi_handle->clock_freq = M25Q_CLOCK_FREQ;
    qspi_handle->nss_delay = M25Q_NSS_DEALY;
    qspi_handle->init_delay = M25Q_INIT_DELAY;
    qspi_handle->btwn_delay = M25Q_BTWN_DELAY;
    qspi_handle->after_delay = M25Q_AFTER_DELAY;
    qspi_handle->num_addr_bytes = M25Q_NUM_ADDR_BYTES;
    qspi_handle->dummy_cycles = M25Q_DUMMY_CYCLES;
    qspi_handle->qspi_mode = M25Q_QSPI_MODE;

        return 0;
}

#else
/*
 * SPDX-FileCopyrightText: Copyright (C) 2025 Altera Corporation
 *
 * SPDX-License-Identifier: MIT-0
 *
 * Adapter layer implementation for QSPI
 */

#include "socfpga_flash.h"
#include "socfpga_qspi.h"
#include "socfpga_flash_adapter.h"

int parse_m25_q_parameters(void *phandle, struct sfdp_object *sfdp)
{
    int ret = 0;
    uint32_t flash_size[2] =
    {
        0
    }, flash_page_size[2] =
    {
        0
    },
            flash_page_size_bytes;
    uint64_t flash_size_raw, flash_size_bits, flash_page_size_raw;
    uint8_t flash_page_size_bits;
    qspi_descriptor_t *qspi_handle = (qspi_descriptor_t *)phandle;
    for (uint8_t i = 0; i < sfdp->std_header.num_parameter_tables; i++)
    {
        if (i == 0U)
        {               /*Get the flash size*/
            ret = qspi_read_sfdp(SFDP_PARAM_FLASHSIZE_ADDR,
                    SFDP_PARAM_FLASHSIZE_SIZE, &flash_size[0]);
            if (ret != QSPI_OK)
            {
                return -EIO;
            }

            flash_size_raw =
                    (uint64_t)((((uint64_t)flash_size[1]) <<
                    SFDP_PARAM_FLASHSIZE_MSB_POS) | (uint64_t)flash_size[0]);
            flash_size_bits = ((flash_size_raw >> SFDP_PARAM_FLASHSIZE_POS) &
                    SFDP_PARAM_FLASHSIZE_MASK) + 1U;
            qspi_handle->flash_size = (flash_size_bits >> 30);
            sfdp->param_table[i].flash_size = (flash_size_bits >> 30);

            /*Get the page size*/
            ret = qspi_read_sfdp(SFDP_PARAM_PAGESIZE_ADDR,
                    SFDP_PARAM_PAGESIZE_SIZE, &flash_page_size[0]);
            if (ret != QSPI_OK)
            {
                return -EIO;
            }

            flash_page_size_raw =
                    (uint64_t)((((uint64_t)flash_page_size[1]) << 32) |
                    (uint64_t)flash_page_size[0]);
            flash_page_size_bits =
                    (uint8_t)((flash_page_size_raw >> SFDP_PARAM_PAGESIZE_POS) &
                    SFDP_PARAM_PAGESIZE_MASK);
            flash_page_size_bytes =
                    ((uint32_t)1U << (uint32_t)flash_page_size_bits);
            qspi_handle->page_size = flash_page_size_bytes;
            sfdp->param_table[i].page_size = (uint8_t)qspi_handle->page_size;
        }
    }
    /*These parameters are to be used with the
     * Micron M25Q flash chip
     */
    qspi_handle->inst_width = M25Q_INST_WIDTH;
    qspi_handle->data_width = M25Q_DATA_WIDTH;
    qspi_handle->addr_width = M25Q_ADDR_WIDTH;
    qspi_handle->baud_div = M25Q_BAUDDIV;
    qspi_handle->sector_size = M25Q_SECTOR_SIZE;
    qspi_handle->clock_freq = M25Q_CLOCK_FREQ;
    qspi_handle->nss_delay = M25Q_NSS_DEALY;
    qspi_handle->init_delay = M25Q_INIT_DELAY;
    qspi_handle->btwn_delay = M25Q_BTWN_DELAY;
    qspi_handle->after_delay = M25Q_AFTER_DELAY;
    qspi_handle->num_addr_bytes = M25Q_NUM_ADDR_BYTES;
    qspi_handle->dummy_cycles = M25Q_DUMMY_CYCLES;
    qspi_handle->qspi_mode = M25Q_QSPI_MODE;

    return ret;
}

#endif
