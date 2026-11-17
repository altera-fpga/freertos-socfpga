/*
 * SPDX-FileCopyrightText: Copyright (C) 2025 Altera Corporation
 *
 * SPDX-License-Identifier: MIT-0
 *
 * Sample application for SoC FPGA sdmmc
 */

/*
    File: SD/MMC Sample

/**
 * @defgroup sdmmc_rw_sample SD/eMMC
 * @ingroup samples
 *
 * Sample Application for SD/eMMC Block Read/Write Validation
 *
 * @details
 * @section sdmmc_des Description
 * This sample demonstrates the use of the SD/eMMC driver to perform block-level
 * read and write operations. On each controller it runs that check at default
 * speed (25 MHz) and high speed (50 MHz). The selected speed is printed before
 * each check. On KM it runs both speeds on mmc0 and mmc1.
 *
 * @section sdmmc_pre Prerequisites
 * - An SD card or eMMC device is present on each controller under test
 *
 * @section sdmmc_howto How to Run
 * - Follow the common README for build and flashing instructions.
 *
 * @section sdmmc_res Expected Results
 * - Data write to SD/eMMC is successful.
 * - Data read back matches the originally written pattern.
 *
 * @{
 */
/** @} */


#include <string.h>
#include <stdint.h>
#include <errno.h>
#include "FreeRTOSConfig.h"
#include "FreeRTOS.h"
#include "osal.h"
#include "osal_log.h"
#include "socfpga_sdmmc.h"
#include "socfpga_cache.h"

/* Block size of the card in bytes */
#define BLK_SIZE    512
/* The block used in the write-read operation */
#define BLK_NUM    8192
/* No of blocks for the transaction */
#define BLK_CNT    1
/* The value used to fill the write buffer */
#define SYMBOL    0x88
/* Select sync or async operation */
#define USE_SYNC    1

static int32_t xfer_resp;
static osal_semaphore_t xfer_lock;
static osal_semaphore_def_t osal_def_xfer;

static uint8_t write_buffer[BLK_SIZE * BLK_CNT];
static uint8_t read_buffer[BLK_SIZE * BLK_CNT];

#if !USE_SYNC
/*
    Function: sdmmc_cb

    Calls osal_semaphore_post.
*/
static void sdmmc_cb(int32_t state)
{
    xfer_resp = state;
    osal_semaphore_post(xfer_lock);
}

/*
    Function: wait_xfer_done

    Calls osal_semaphore_wait.
*/
static void wait_xfer_done()
{
    osal_semaphore_wait(xfer_lock, OSAL_TIMEOUT_WAIT_FOREVER);
}
#endif


static int32_t test_r_w_ops(uint32_t ctrl, uint32_t speed, uint64_t block,
        uint8_t symbol)
{
    int32_t status;
    uint64_t address = BLK_SIZE * block;
    uint32_t block_size = BLK_SIZE;
    uint32_t number_of_blocks = BLK_CNT;
    const char *name;
    unsigned mhz;

    if (speed == DEF_SPEED_EN)
    {
        name = "default speed";
        mhz = DEF_SPEED_MHZ;
    }
    else
    {
        name = "high speed";
        mhz = HIGH_SPEED_MHZ;
    }

    PRINT(" ");
    PRINT("==== controller %u, %s ====", (unsigned)ctrl, name);
    status = sdmmc_set_host_speed(ctrl, speed);
    if (status != 0)
    {
        ERROR("  [FAIL] controller %u could not set %s", (unsigned)ctrl, name);
        return status;
    }
    PRINT("SDMMC speed set: %s, %u MHz host clock", name, mhz);

    memset(write_buffer, symbol, block_size * number_of_blocks);
    memset(read_buffer, 0, block_size * number_of_blocks);

    /* Do cache write back to reflect the buffer content in physical memory */
    cache_force_write_back((uint64_t *)write_buffer, block_size *
            number_of_blocks);

    PRINT("Writing data to the card");
#if USE_SYNC
    xfer_resp = sdmmc_write_block_sync(ctrl, (uint64_t *)write_buffer,
            address, block_size, number_of_blocks);
#else
    status = sdmmc_write_block_async(ctrl, (uint64_t *)write_buffer,
            address, block_size, number_of_blocks, sdmmc_cb);
    if (status != 0)
    {
        ERROR("Card write failed with status: %d", status);
        return status;
    }
    wait_xfer_done();
#endif

    if (xfer_resp != 0)
    {
        ERROR("Card write failed with status: %d", xfer_resp);
        return xfer_resp;
    }

    PRINT("Data written to the card successfully");

    cache_force_write_back((uint64_t *)read_buffer, block_size *
            number_of_blocks);
    cache_force_invalidate((uint64_t *)read_buffer, block_size *
            number_of_blocks);

    PRINT("Reading data from the card");
#if USE_SYNC
    xfer_resp = sdmmc_read_block_sync(ctrl, (uint64_t *)read_buffer,
            address, block_size, number_of_blocks);
#else
    status = sdmmc_read_block_async(ctrl, (uint64_t *)read_buffer, address,
            block_size, number_of_blocks, sdmmc_cb);

    if (status != 0)
    {
        ERROR("Card read failed with status: %d", status);
        return status;
    }
    wait_xfer_done();
#endif

    if (xfer_resp != 0)
    {
        ERROR("Card read failed with status: %d", xfer_resp);
        return xfer_resp;
    }
    PRINT("Data read from the card successfully");

    /* Do cache invalidation to fetch the latest values from physical memory */
    cache_force_invalidate((uint64_t *)read_buffer, block_size *
            number_of_blocks);

    PRINT("Validating data");
    if (memcmp(write_buffer, read_buffer, block_size * number_of_blocks) == 0)
    {
        PRINT("  [PASS] controller %u %s read matches write", (unsigned)ctrl,
                name);
        return 0;
    }

    {
        size_t total_bytes = block_size * number_of_blocks;
        for (size_t i = 0; i < total_bytes; i++)
        {
            if (write_buffer[i] != read_buffer[i])
            {
                ERROR("Data mismatch at byte %zu: written = 0x%02X, read = 0x%02X\n", i,
                        write_buffer[i], read_buffer[i]);
                break;
            }
        }
    }
    return -EIO;
}

static int32_t test_controller(uint32_t ctrl, uint8_t symbol)
{
    int32_t status;
    uint64_t sector_count = 0UL;

    PRINT("SDMMC controller %u", (unsigned)ctrl);
    PRINT("Initializing the card");
    status = sdmmc_init_card(ctrl, &sector_count);
    if (status != 0)
    {
        PRINT("Card initialization failed with status: %d", status);
        return status;
    }
    PRINT("Card initialized successfully");
    PRINT("Sector Count -> %lu", sector_count);

    {
        uint32_t card_type = 0U;

        status = sdmmc_get_card_type(ctrl, &card_type);
        if (status == 0)
        {
            if (card_type == SDMMC_CARD_SDHC)
            {
                PRINT("  [PASS] controller %u card type SDHC", (unsigned)ctrl);
            }
            else
            {
                ERROR("  [FAIL] controller %u card type is SDSC",
                        (unsigned)ctrl);
                return -EIO;
            }
        }
    }

    status = test_r_w_ops(ctrl, DEF_SPEED_EN, BLK_NUM, symbol);
    if (status != 0)
    {
        return status;
    }
    return test_r_w_ops(ctrl, DEF_SPEED_DI, BLK_NUM + 1U,
            (uint8_t)(symbol ^ 0xFFU));
}

void sdmmc_task(void)
{
    int32_t ctrl0_status;

    xfer_lock = osal_semaphore_create(&osal_def_xfer);

    /* Test SDMMC controller 0 for Agilex5 and Agilex27 both */
    ctrl0_status = test_controller(SDMMC_CTRL0, SYMBOL);

    PRINT("SDMMC controller 0 %s",
            (ctrl0_status == 0) ? "passed" : "failed");

    /* Test SDMMC controller 1 for Agilex27 */
    PRINT("=====================================");
#ifdef AGILEX27
    {
        int32_t ctrl1_status = test_controller(SDMMC_CTRL1, 0x77);
        PRINT("SDMMC controller 1 %s",
                (ctrl1_status == 0) ? "passed" : "failed");
    }
#endif
    PRINT("SD/eMMC driver write - read example completed");
}
