/*
 * SPDX-FileCopyrightText: Copyright (C) 2025-2026 Altera Corporation
 *
 * SPDX-License-Identifier: MIT-0
 *
 * Sample application for SoC FPGA DMA
 */


#include <stdlib.h>
#include <string.h>
#include "osal.h"
#include "osal_log.h"
#include <task.h>
#include "socfpga_dma.h"
#include "socfpga_cache.h"

/**
 * @defgroup dma_sample DMA
 * @ingroup samples
 *
 * Sample Application for DMA
 *
 * @details
 * @section dma_desc Description
 * This sample application demonstrates the use of the DMA driver to perform
 * memory-to-memory transfers on both DMA controllers. Each controller has
 * four channels. The sample runs the same transfer on every channel, one
 * channel at a time, and checks that the destination matches the source.
 *
 * @section dma_param Configurable Parameters
 * - Transfer size can be configured by changing the value of @c TRANSFER_SIZE macro.
 * - Number of blocks can be configured by changing the value of @c NUM_BLK macro.
 *
 * @section dma_how_to How to Run
 * 1. Follow the common README instructions to build and flash the application.
 * 2. Run the application on the board.
 * 3. Output can be observed in the UART terminal.
 *
 * @section dma_result Expected Results
 * - Each of the four channels on DMA0 and DMA1 completes a memory-to-memory transfer.
 * - Each destination buffer matches its source buffer.
 * - The terminal prints PASSED or FAILED for every channel, then a final count.
 */

/* Test configurations */

#define TRANSFER_SIZE    1024U
#define NUM_BLK          2U
#define DMA_WAIT_MS      1000U

static uint16_t tx_buf[2][NUM_BLK][TRANSFER_SIZE];
static uint16_t rx_buf[2][NUM_BLK][TRANSFER_SIZE];

osal_semaphore_def_t done_sem_mem;
osal_semaphore_t done_sem;

/*
    Function: dma_done_callback

    DMA done callback function
*/

void dma_done_callback(void *data)
{
    (void)data;
    osal_semaphore_post(done_sem);
}

/*
 * Run one memory-to-memory transfer on a single channel.
 * Returns 1 when the destination matches the source, 0 otherwise.
 */
static int run_channel(uint32_t instance, uint32_t channel)
{
    dma_config_t cfg;
    dma_xfer_cfg_t blk_xfer_list[NUM_BLK];
    dma_handle_t dma_handle;
    int32_t ret_val;
    BaseType_t wait_ret;
    uint32_t blk;
    uint32_t i;
    uint32_t channel_num = channel + 1U;

    PRINT("DMA%u channel %u: preparing buffers", instance, channel_num);
    for (blk = 0U; blk < NUM_BLK; blk++)
    {
        for (i = 0U; i < TRANSFER_SIZE; i++)
        {
            tx_buf[instance][blk][i] =
                    (uint16_t)((instance << 14) | (channel << 12) | i);
            rx_buf[instance][blk][i] = 0U;
        }
    }
    cache_force_write_back((void *)tx_buf[instance], sizeof(tx_buf[instance]));
    cache_force_write_back((void *)rx_buf[instance], sizeof(rx_buf[instance]));

    (void)memset(blk_xfer_list, 0, sizeof(blk_xfer_list));
    for (blk = 0U; blk < NUM_BLK; blk++)
    {
        blk_xfer_list[blk].src = (uint64_t)tx_buf[instance][blk];
        blk_xfer_list[blk].dst = (uint64_t)rx_buf[instance][blk];
        blk_xfer_list[blk].blk_size = TRANSFER_SIZE * sizeof(uint16_t);
        if (blk < (NUM_BLK - 1U))
        {
            blk_xfer_list[blk].next_xfer_cfg = &blk_xfer_list[blk + 1U];
        }
    }

    dma_handle = dma_open(instance, channel);
    if (dma_handle == NULL)
    {
        ERROR("DMA%u channel %u: open failed", instance, channel_num);
        return 0;
    }

    (void)memset(&cfg, 0, sizeof(cfg));
    cfg.ch_dir = DMA_MEM_TO_MEM_DMAC;
    cfg.ch_prio = 0;
    cfg.callback = dma_done_callback;

    ret_val = dma_config(dma_handle, &cfg);
    if (ret_val != 0)
    {
        ERROR("DMA%u channel %u: config failed", instance, channel_num);
        (void)dma_close(dma_handle);
        return 0;
    }

    /* Source and destination width is DMA_XFER_WIDTH8 (8 bytes). */
    ret_val = dma_setup_transfer(dma_handle, &blk_xfer_list[0], NUM_BLK,
            DMA_XFER_WIDTH8, DMA_XFER_WIDTH8);
    if (ret_val != 0)
    {
        ERROR("DMA%u channel %u: setup failed", instance, channel_num);
        (void)dma_close(dma_handle);
        return 0;
    }

    /* Drop a callback left over from the previous channel. */
    osal_semaphore_reset(done_sem);

    PRINT("DMA%u channel %u: starting transfer", instance, channel_num);
    ret_val = dma_start_transfer(dma_handle);
    if (ret_val != 0)
    {
        ERROR("DMA%u channel %u: start failed", instance, channel_num);
        (void)dma_close(dma_handle);
        return 0;
    }

    wait_ret = osal_semaphore_wait(done_sem, DMA_WAIT_MS);
    if (wait_ret != pdTRUE)
    {
        ERROR("DMA%u channel %u: timed out waiting for callback",
                instance, channel_num);
        (void)dma_close(dma_handle);
        return 0;
    }

    cache_force_invalidate((void *)rx_buf[instance], sizeof(rx_buf[instance]));
    if (memcmp(tx_buf[instance], rx_buf[instance], sizeof(tx_buf[instance])) != 0)
    {
        ERROR("DMA%u channel %u: verification FAILED", instance, channel_num);
        (void)dma_close(dma_handle);
        return 0;
    }

    PRINT("DMA%u channel %u: PASSED", instance, channel_num);
    (void)dma_close(dma_handle);
    return 1;
}

void dma_task(void)
{
    static const uint32_t instances[] = { DMA_INSTANCE0, DMA_INSTANCE1 };
    static const uint32_t channels[] = { DMA_CH1, DMA_CH2, DMA_CH3, DMA_CH4 };
    uint32_t inst;
    uint32_t ch;
    uint32_t passed = 0U;
    uint32_t total = 0U;

    done_sem = osal_semaphore_create(&done_sem_mem);

    PRINT("DMA data transfer sample: both controllers, all 4 channels");

    for (inst = 0U; inst < (sizeof(instances) / sizeof(instances[0])); inst++)
    {
        for (ch = 0U; ch < (sizeof(channels) / sizeof(channels[0])); ch++)
        {
            total++;
            passed += (uint32_t)run_channel(instances[inst], channels[ch]);
        }
    }

    if (passed == total)
    {
        PRINT("DMA sample completed: %u of %u channels passed.", passed, total);
    }
    else
    {
        ERROR("DMA sample completed: %u of %u channels passed.", passed, total);
    }

    (void)osal_semaphore_delete(done_sem);
}
