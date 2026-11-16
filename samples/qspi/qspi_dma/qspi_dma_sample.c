/*
 * SPDX-FileCopyrightText: Copyright (C) 2026 Altera Corporation
 *
 * SPDX-License-Identifier: MIT-0
 *
 * Sample application for xSPI Auto Command mode with DMA
 */

/**
 * @file qspi_dma_sample.c
 * @brief Sample Application for xSPI Auto Command (ACMD) mode with DMA master
 */

#include "FreeRTOS.h"
#include "FreeRTOSConfig.h"
#include "task.h"
#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include "socfpga_defines.h"
#include "socfpga_cache.h"
#include "socfpga_qspi_reg.h"
#include "osal_log.h"

/**
 * @defgroup qspi_dma_sample QSPI DMA (xSPI Auto Command)
 * @ingroup samples
 *
 * Sample Application for xSPI Auto Command mode with DMA
 *
 * @details
 * @section qspi_dma_desc Description
 * This sample switches the Cadence xSPI controller into Auto Command (ACMD)
 * work mode and erases, programs and reads back a flash region. Program and
 * read use the controller's DMA master: the controller itself moves data
 * between flash and system memory.
 *
 * The ACMD submode is selected at build time with XSPI_ACMD_CDMA:
 * - 0 (PIO, default): the CPU writes each command into the command
 *   registers and waits for it to complete.
 * - 1 (CDMA): the CPU builds a chain of command descriptors in memory
 *   (erase, program, read) and starts the whole chain with one command.
 *   The controller fetches and executes the descriptors on its own and
 *   writes each status back into its descriptor.
 *
 * The flash is driven as SPI NOR with 4-byte address opcodes. The number of
 * data lanes is selected at build time with XSPI_DATA_LANES:
 * - 1: 1S-1S-1S, read 0x13, program 0x12
 * - 2: 1S-1S-2S read 0x3C, 1S-1S-1S program 0x12
 * - 4: 1S-1S-4S, read 0x6C, program 0x34
 * - 8: 1S-1S-8S, read 0x7C, program 0x84
 * Sector erase (0x21), write enable (0x06) and busy polling via read status
 * (0x05, bit 0) always use one lane and are issued by the controller.
 *
 * @section qspi_dma_pre Prerequisites
 * - Agilex27 (KM) with the HPS xSPI controller and a SPI NOR flash.
 *
 * @section qspi_dma_how_to How to Run
 * 1. Build with: make qspi_dma_sample SOC=AGILEX27 [XSPI_ACMD=PIO|CDMA]
 *    [XSPI_LANES=1|2|4|8]
 * 2. Boot the generated image; the result is printed on the console.
 *
 * @section qspi_dma_res Expected Results
 * - Erase, DMA program and DMA read complete and the read data matches.
 * @{
 */
/** @} */

#ifndef AGILEX27
#error "qspi_dma_sample is only supported on AGILEX27"
#endif

#ifndef XSPI_ACMD_CDMA
#define XSPI_ACMD_CDMA            0
#endif
#if (XSPI_ACMD_CDMA != 0) && (XSPI_ACMD_CDMA != 1)
#error "XSPI_ACMD_CDMA must be 0 (PIO) or 1 (CDMA)"
#endif

#ifndef XSPI_DATA_LANES
#define XSPI_DATA_LANES           1
#endif

/*
 * Dummy field for the multi-lane read commands. The flash needs 8 dummy
 * cycles, but the Simics xSPI model counts this field in bytes, so 1 is
 * used here. Set it to 8 when running on hardware.
 */
#define XSPI_ACMD_DUMMY_CYCLES    1U

/* Lane encoding used by the sequence registers: 0=x1, 1=x2, 2=x4, 3=x8. */
#if XSPI_DATA_LANES == 1
#define XSPI_PROTOCOL_NAME        "1S-1S-1S"
#define FLASH_CMD_READ            0x13U
#define FLASH_READ_DATA_IOS       0U
#define FLASH_READ_DUMMY          0U
#define FLASH_CMD_PROGRAM         0x12U
#define FLASH_PROG_DATA_IOS       0U
#elif XSPI_DATA_LANES == 2
#define XSPI_PROTOCOL_NAME        "1S-1S-2S read, 1S-1S-1S program"
#define FLASH_CMD_READ            0x3CU
#define FLASH_READ_DATA_IOS       1U
#define FLASH_READ_DUMMY          XSPI_ACMD_DUMMY_CYCLES
#define FLASH_CMD_PROGRAM         0x12U
#define FLASH_PROG_DATA_IOS       0U
#elif XSPI_DATA_LANES == 4
#define XSPI_PROTOCOL_NAME        "1S-1S-4S"
#define FLASH_CMD_READ            0x6CU
#define FLASH_READ_DATA_IOS       2U
#define FLASH_READ_DUMMY          XSPI_ACMD_DUMMY_CYCLES
#define FLASH_CMD_PROGRAM         0x34U
#define FLASH_PROG_DATA_IOS       2U
#elif XSPI_DATA_LANES == 8
#define XSPI_PROTOCOL_NAME        "1S-1S-8S"
#define FLASH_CMD_READ            0x7CU
#define FLASH_READ_DATA_IOS       3U
#define FLASH_READ_DUMMY          XSPI_ACMD_DUMMY_CYCLES
#define FLASH_CMD_PROGRAM         0x84U
#define FLASH_PROG_DATA_IOS       3U
#else
#error "XSPI_DATA_LANES must be 1, 2, 4 or 8"
#endif

/* Flash test region; must be 4 KiB aligned and inside the flash. */
#define TEST_FLASH_ADDRESS        0x03C00000U
#define TEST_DATA_SIZE            (256U * 1024U)
#define FLASH_SECTOR_SIZE         4096U

/* xSPI register offsets (Cadence IP6522). */
#define XSPI_REG(off)             (QSPI_CSR_BASE_ADDRESS + (off))
#define XSPI_CMD_REG0             XSPI_REG(0x0000U)
#define XSPI_CMD_REG1             XSPI_REG(0x0004U)
#define XSPI_CMD_REG2             XSPI_REG(0x0008U)
#define XSPI_CMD_REG3             XSPI_REG(0x000CU)
#define XSPI_CMD_REG4             XSPI_REG(0x0010U)
#define XSPI_CMD_REG5             XSPI_REG(0x0014U)
#define XSPI_CMD_STATUS_PTR       XSPI_REG(0x0040U)
#define XSPI_CMD_STATUS           XSPI_REG(0x0044U)
#define XSPI_CTRL_STATUS_REG      XSPI_REG(0x0100U)
#define XSPI_TRD_STATUS           XSPI_REG(0x0104U)
#define XSPI_TRD_ERROR_INTR_STAT  XSPI_REG(0x0130U)
#define XSPI_CTRL_CONFIG          XSPI_REG(0x0230U)
#define XSPI_GLOBAL_SEQ_CFG       XSPI_REG(0x0390U)
#define XSPI_ERS_SEQ_CFG_0        XSPI_REG(0x0410U)
#define XSPI_ERS_SEQ_CFG_1        XSPI_REG(0x0414U)
#define XSPI_PROG_SEQ_CFG_0       XSPI_REG(0x0420U)
#define XSPI_READ_SEQ_CFG_0       XSPI_REG(0x0430U)
#define XSPI_WE_SEQ_CFG_0         XSPI_REG(0x0440U)
#define XSPI_STAT_SEQ_CFG_2       XSPI_REG(0x0458U)
#define XSPI_STAT_SEQ_CFG_5       XSPI_REG(0x0464U)
#define XSPI_CTRL_VERSION         XSPI_REG(0x0F00U)

#define XSPI_MAGIC_NUMBER         0x6522U

/* ctrl_status */
#define XSPI_CTRL_BUSY            (1U << 7)

/* ctrl_config work_mode [6:5] */
#define XSPI_WORK_MODE_MASK       (3U << 5)
#define XSPI_WORK_MODE_ACMD       (3U << 5)

/* Command types, shared by PIO commands and CDMA descriptors */
#define XSPI_CMD_TYPE_ERASE       0x1000U
#define XSPI_CMD_TYPE_PROGRAM     0x2100U
#define XSPI_CMD_TYPE_READ        0x2200U

/* cmd_reg0: bits [31:30] select CDMA (0) or PIO (1) */
#define XSPI_CMD0_CMD_PIO         (1U << 30)
#define XSPI_CMD0_TRD_POS         24U
#define XSPI_CMD0_DMA_MASTER      (1U << 19)

/* CDMA descriptor command flags */
#define XSPI_DESC_FLAG_DMA_MASTER (1U << 10)
#define XSPI_DESC_FLAG_CONT       (1U << 9)

/* cmd_status and CDMA descriptor status */
#define XSPI_STATUS_COMPLETE      (1U << 15)
#define XSPI_STATUS_FAIL          (1U << 14)
#define XSPI_STATUS_ERR_MASK      0x1FU

/* Sequence configuration: SPI NOR with 4-byte address opcodes. */
#define XSPI_SEQ_DUMMY_CNT_POS    24U
#define XSPI_SEQ_DATA_IOS_POS     20U
#define XSPI_SEQ_ADDR_CNT_POS     12U
#define FLASH_ADDR_BYTES          4U
#define FLASH_CMD_ERASE_4K_4B     0x21U
#define FLASH_CMD_WRITE_ENABLE    0x06U
#define FLASH_CMD_READ_STATUS     0x05U
#define XSPI_WE_SEQ_EN            (1U << 24)
#define XSPI_STAT_DEV_RDY_EN      (1U << 6)
#define XSPI_ERS_SIZE_4K          12U
#define XSPI_PAGE_SIZE_PGM_256    8U
#define XSPI_PAGE_SIZE_RD_MAX     0xFU

#define XSPI_THREAD               0U
#define XSPI_IDLE_TIMEOUT_MS      100U
#define XSPI_ERASE_TIMEOUT_MS     20000U
#define XSPI_XFER_TIMEOUT_MS      10000U

static uint8_t w_buf[TEST_DATA_SIZE] __attribute__((aligned(64)));
static uint8_t r_buf[TEST_DATA_SIZE] __attribute__((aligned(64)));

#if XSPI_ACMD_CDMA
/* CDMA command descriptor, fetched by the controller in one burst. */
typedef struct
{
    uint64_t next;
    uint64_t sys_addr;
    uint64_t xspi_addr;
    uint64_t reserved;
    uint16_t cmd_type;
    uint16_t cmd_flags;
    uint32_t cmd_count;
    uint32_t status;
    uint32_t reserved2;
} xspi_cdma_desc_t;

_Static_assert(sizeof(xspi_cdma_desc_t) == 48U,
        "CDMA descriptor must be six 64-bit words");

#define XSPI_CDMA_DESC_COUNT      3U

static xspi_cdma_desc_t cdma_desc[XSPI_CDMA_DESC_COUNT]
        __attribute__((aligned(64)));
#endif

static int32_t xspi_wait_idle(void)
{
    TickType_t start = xTaskGetTickCount();

    while ((RD_REG32(XSPI_CTRL_STATUS_REG) & XSPI_CTRL_BUSY) != 0U)
    {
        if ((xTaskGetTickCount() - start) >
                pdMS_TO_TICKS(XSPI_IDLE_TIMEOUT_MS))
        {
            return -1;
        }
    }
    return 0;
}

static void xspi_acmd_configure(void)
{
    uint32_t val;

    val = RD_REG32(XSPI_CTRL_CONFIG);
    val = (val & ~XSPI_WORK_MODE_MASK) | XSPI_WORK_MODE_ACMD;
    WR_REG32(XSPI_CTRL_CONFIG, val);

    /* Profile 1 (SPI NOR), 256 byte program pages, no read page limit. */
    val = RD_REG32(XSPI_GLOBAL_SEQ_CFG);
    val &= ~0xFFU;
    val |= (XSPI_PAGE_SIZE_RD_MAX << 4) | XSPI_PAGE_SIZE_PGM_256;
    WR_REG32(XSPI_GLOBAL_SEQ_CFG, val);

    WR_REG32(XSPI_ERS_SEQ_CFG_0,
            (FLASH_ADDR_BYTES << XSPI_SEQ_ADDR_CNT_POS) |
            FLASH_CMD_ERASE_4K_4B);
    WR_REG32(XSPI_ERS_SEQ_CFG_1, XSPI_ERS_SIZE_4K);
    WR_REG32(XSPI_PROG_SEQ_CFG_0,
            (FLASH_PROG_DATA_IOS << XSPI_SEQ_DATA_IOS_POS) |
            (FLASH_ADDR_BYTES << XSPI_SEQ_ADDR_CNT_POS) |
            FLASH_CMD_PROGRAM);
    WR_REG32(XSPI_READ_SEQ_CFG_0,
            ((uint32_t)FLASH_READ_DUMMY << XSPI_SEQ_DUMMY_CNT_POS) |
            (FLASH_READ_DATA_IOS << XSPI_SEQ_DATA_IOS_POS) |
            (FLASH_ADDR_BYTES << XSPI_SEQ_ADDR_CNT_POS) |
            FLASH_CMD_READ);
    WR_REG32(XSPI_WE_SEQ_CFG_0, XSPI_WE_SEQ_EN | FLASH_CMD_WRITE_ENABLE);

    /* Busy while status bit 0 (WIP) is 1. */
    WR_REG32(XSPI_STAT_SEQ_CFG_2, FLASH_CMD_READ_STATUS);
    WR_REG32(XSPI_STAT_SEQ_CFG_5, XSPI_STAT_DEV_RDY_EN);
}

#if !XSPI_ACMD_CDMA
static int32_t xspi_acmd_pio(uint32_t cmd_type, uint32_t flash_addr,
        void *buffer, uint32_t count, uint32_t timeout_ms)
{
    uint64_t sys_addr = (uint64_t)(uintptr_t)buffer;
    uint32_t cmd0;
    uint32_t status;
    TickType_t start;

    if ((RD_REG32(XSPI_TRD_STATUS) & (1U << XSPI_THREAD)) != 0U)
    {
        ERROR("xSPI thread %d busy", XSPI_THREAD);
        return -1;
    }

    cmd0 = XSPI_CMD0_CMD_PIO | (XSPI_THREAD << XSPI_CMD0_TRD_POS) | cmd_type;
    if (cmd_type != XSPI_CMD_TYPE_ERASE)
    {
        cmd0 |= XSPI_CMD0_DMA_MASTER;
    }

    /* cmd_reg0 must be written last; it triggers the command. */
    WR_REG32(XSPI_CMD_REG5, 0U);
    WR_REG32(XSPI_CMD_REG4, count - 1U);
    WR_REG32(XSPI_CMD_REG3, (uint32_t)(sys_addr >> 32));
    WR_REG32(XSPI_CMD_REG2, (uint32_t)sys_addr);
    WR_REG32(XSPI_CMD_REG1, flash_addr);
    WR_REG32(XSPI_CMD_REG0, cmd0);

    WR_REG32(XSPI_CMD_STATUS_PTR, XSPI_THREAD);
    start = xTaskGetTickCount();
    do
    {
        status = RD_REG32(XSPI_CMD_STATUS);
        if ((status & XSPI_STATUS_COMPLETE) != 0U)
        {
            break;
        }
        if ((xTaskGetTickCount() - start) > pdMS_TO_TICKS(timeout_ms))
        {
            ERROR("xSPI command 0x%x timed out", cmd_type);
            return -1;
        }
        vTaskDelay(1);
    } while (true);

    if ((status & (XSPI_STATUS_FAIL | XSPI_STATUS_ERR_MASK)) != 0U)
    {
        ERROR("xSPI command 0x%x failed, status 0x%x", cmd_type, status);
        return -1;
    }
    return 0;
}

static int32_t xspi_run_pio(void)
{
    PRINT("Erasing %d sectors ...", TEST_DATA_SIZE / FLASH_SECTOR_SIZE);
    if (xspi_acmd_pio(XSPI_CMD_TYPE_ERASE, TEST_FLASH_ADDRESS, NULL,
            TEST_DATA_SIZE / FLASH_SECTOR_SIZE, XSPI_ERASE_TIMEOUT_MS) != 0)
    {
        return -1;
    }
    PRINT("Erase done");

    PRINT("DMA program ...");
    if (xspi_acmd_pio(XSPI_CMD_TYPE_PROGRAM, TEST_FLASH_ADDRESS, w_buf,
            TEST_DATA_SIZE, XSPI_XFER_TIMEOUT_MS) != 0)
    {
        return -1;
    }
    PRINT("DMA program done");

    PRINT("DMA read ...");
    if (xspi_acmd_pio(XSPI_CMD_TYPE_READ, TEST_FLASH_ADDRESS, r_buf,
            TEST_DATA_SIZE, XSPI_XFER_TIMEOUT_MS) != 0)
    {
        return -1;
    }
    PRINT("DMA read done");
    return 0;
}

#else

static void xspi_cdma_fill(xspi_cdma_desc_t *desc, xspi_cdma_desc_t *next,
        uint16_t cmd_type, void *buffer, uint32_t count)
{
    (void)memset(desc, 0, sizeof(*desc));
    desc->next = (uint64_t)(uintptr_t)next;
    desc->sys_addr = (uint64_t)(uintptr_t)buffer;
    desc->xspi_addr = TEST_FLASH_ADDRESS;
    desc->cmd_type = cmd_type;
    desc->cmd_count = count - 1U;
    if (cmd_type != XSPI_CMD_TYPE_ERASE)
    {
        desc->cmd_flags |= XSPI_DESC_FLAG_DMA_MASTER;
    }
    if (next != NULL)
    {
        desc->cmd_flags |= XSPI_DESC_FLAG_CONT;
    }
}

static int32_t xspi_run_cdma(void)
{
    static const char *const names[XSPI_CDMA_DESC_COUNT] =
    {
        "Erase", "DMA program", "DMA read"
    };
    uint64_t head = (uint64_t)(uintptr_t)&cdma_desc[0];
    uint32_t i;
    uint32_t status;
    uint32_t trd_err;
    TickType_t start;
    int32_t ret = 0;

    if ((RD_REG32(XSPI_TRD_STATUS) & (1U << XSPI_THREAD)) != 0U)
    {
        ERROR("xSPI thread %d busy", XSPI_THREAD);
        return -1;
    }

    xspi_cdma_fill(&cdma_desc[0], &cdma_desc[1], XSPI_CMD_TYPE_ERASE, NULL,
            TEST_DATA_SIZE / FLASH_SECTOR_SIZE);
    xspi_cdma_fill(&cdma_desc[1], &cdma_desc[2], XSPI_CMD_TYPE_PROGRAM, w_buf,
            TEST_DATA_SIZE);
    xspi_cdma_fill(&cdma_desc[2], NULL, XSPI_CMD_TYPE_READ, r_buf,
            TEST_DATA_SIZE);
    cache_force_write_back(cdma_desc, sizeof(cdma_desc));

    WR_REG32(XSPI_TRD_ERROR_INTR_STAT, 1U << XSPI_THREAD);

    PRINT("Starting CDMA chain: erase %d sectors, DMA program, DMA read ...",
            TEST_DATA_SIZE / FLASH_SECTOR_SIZE);

    /* cmd_reg0 must be written last; it starts the chain. */
    WR_REG32(XSPI_CMD_REG3, (uint32_t)(head >> 32));
    WR_REG32(XSPI_CMD_REG2, (uint32_t)head);
    WR_REG32(XSPI_CMD_REG0, XSPI_THREAD << XSPI_CMD0_TRD_POS);

    /* An error drops the rest of the chain, so the last status never completes. */
    start = xTaskGetTickCount();
    while (true)
    {
        cache_force_invalidate(&cdma_desc[XSPI_CDMA_DESC_COUNT - 1U],
                sizeof(xspi_cdma_desc_t));
        if ((cdma_desc[XSPI_CDMA_DESC_COUNT - 1U].status &
                XSPI_STATUS_COMPLETE) != 0U)
        {
            break;
        }
        if (((RD_REG32(XSPI_TRD_ERROR_INTR_STAT) & (1U << XSPI_THREAD)) != 0U) &&
                ((RD_REG32(XSPI_TRD_STATUS) & (1U << XSPI_THREAD)) == 0U))
        {
            break;
        }
        if ((xTaskGetTickCount() - start) >
                pdMS_TO_TICKS(XSPI_ERASE_TIMEOUT_MS + 2U * XSPI_XFER_TIMEOUT_MS))
        {
            ERROR("xSPI CDMA chain timed out");
            return -1;
        }
        vTaskDelay(1);
    }

    (void)xspi_wait_idle();
    cache_force_invalidate(cdma_desc, sizeof(cdma_desc));
    for (i = 0U; i < XSPI_CDMA_DESC_COUNT; i++)
    {
        status = cdma_desc[i].status;
        if ((status & XSPI_STATUS_COMPLETE) == 0U)
        {
            ERROR("%s descriptor not executed", names[i]);
            ret = -1;
        }
        else if ((status & (XSPI_STATUS_FAIL | XSPI_STATUS_ERR_MASK)) != 0U)
        {
            ERROR("%s descriptor failed, status 0x%x", names[i], status);
            ret = -1;
        }
        else
        {
            PRINT("%s done", names[i]);
        }
    }

    trd_err = RD_REG32(XSPI_TRD_ERROR_INTR_STAT);
    if ((trd_err & (1U << XSPI_THREAD)) != 0U)
    {
        ERROR("xSPI thread %d reported an error", XSPI_THREAD);
        WR_REG32(XSPI_TRD_ERROR_INTR_STAT, 1U << XSPI_THREAD);
        ret = -1;
    }
    return ret;
}
#endif

int qspi_dma_task(void)
{
    uint32_t ctrl_config;
    uint32_t i;
    int32_t ret = -1;

    PRINT("Sample application for xSPI Auto Command mode with DMA started");

    if ((RD_REG32(XSPI_CTRL_VERSION) >> 16) != XSPI_MAGIC_NUMBER)
    {
        ERROR("xSPI controller not found");
        return -1;
    }
    if (xspi_wait_idle() != 0)
    {
        ERROR("xSPI controller busy");
        return -1;
    }

    ctrl_config = RD_REG32(XSPI_CTRL_CONFIG);
    xspi_acmd_configure();
    PRINT("xSPI work mode: Auto Command (%s, DMA master)",
            XSPI_ACMD_CDMA ? "CDMA" : "PIO");
    PRINT("xSPI data lanes: %d (%s), read 0x%x, program 0x%x, read dummy %d",
            XSPI_DATA_LANES, XSPI_PROTOCOL_NAME, FLASH_CMD_READ,
            FLASH_CMD_PROGRAM, FLASH_READ_DUMMY);
    PRINT("Flash address 0x%x, size %d bytes", TEST_FLASH_ADDRESS,
            TEST_DATA_SIZE);

    for (i = 0U; i < TEST_DATA_SIZE; i++)
    {
        w_buf[i] = (uint8_t)(i ^ (i >> 8));
    }
    (void)memset(r_buf, 0, sizeof(r_buf));

    /* Make the source visible to the DMA and drop stale destination lines. */
    cache_force_write_back(w_buf, sizeof(w_buf));
    cache_force_write_back(r_buf, sizeof(r_buf));
    cache_force_invalidate(r_buf, sizeof(r_buf));

#if XSPI_ACMD_CDMA
    if (xspi_run_cdma() != 0)
#else
    if (xspi_run_pio() != 0)
#endif
    {
        goto out;
    }
    cache_force_invalidate(r_buf, sizeof(r_buf));

    for (i = 0U; i < TEST_DATA_SIZE; i++)
    {
        if (w_buf[i] != r_buf[i])
        {
            ERROR("Mismatch at offset 0x%x: wrote 0x%x read 0x%x", i,
                    w_buf[i], r_buf[i]);
            goto out;
        }
    }
    PRINT("Data verified successfully");
    ret = 0;

out:
    (void)xspi_wait_idle();
    WR_REG32(XSPI_CTRL_CONFIG, ctrl_config);

    if (ret == 0)
    {
        PRINT("xSPI DMA sample completed successfully");
    }
    else
    {
        ERROR("xSPI DMA sample failed");
    }
    return ret;
}
