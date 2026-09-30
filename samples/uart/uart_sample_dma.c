/*
 * SPDX-FileCopyrightText: Copyright (C) 2026 Altera Corporation
 *
 * SPDX-License-Identifier: MIT-0
 *
 * Sample application for UART (DMA)
 */

/**
 * @file uart_sample_dma.c
 * @brief Sample Application for UART (DMA)
 */

#include <string.h>
#include <stdio.h>
#include <errno.h>
#include "FreeRTOS.h"
#include "FreeRTOSConfig.h"
#include "task.h"
#include "socfpga_uart.h"
#include "socfpga_timer.h"
#include "osal.h"
#include "osal_log.h"

/**
 * @defgroup uart_sample_dma UART (DMA)
 * @ingroup samples
 *
 * Sample Application for UART using DMA
 *
 * @details
 * @section uart_dma_desc Description
 * This sample demonstrates using the UART driver in DMA mode. It performs a
 * bulk DMA write (TX) followed by a bulk DMA read (RX) of a fixed number of
 * bytes, then echoes the received data back to the sender for verification.
 * Transfer timing and throughput are printed after each operation.
 *
 * @section uart_dma_pre Prerequisites
 * - A serial terminal must be connected to the board's UART interface.
 * - DMA must be available and the selected DMA channels must be free.
 * - To prevent conflict with console output, ensure the macro below is
 *   configured as follows in
 *   @c FreeRTOS/Demo/SOCFPGA/FreeRTOSConfig.h: <br>
 *   @c \#define @c configENABLE_CONSOLE_UART @c 0
 *
 * @section uart_dma_param Configurable Parameters
 * - UART instance: @c UART_INSTANCE
 * - Baud rate: @c UART_BAUD_RATE
 * - Transfer size: @c XFER_SIZE
 * - DMA channel selection:
 *   - TX: @c UART_DMA_TX_INSTANCE, @c UART_DMA_TX_CHANNEL, @c UART_DMA_TX_PRIO
 *   - RX: @c UART_DMA_RX_INSTANCE, @c UART_DMA_RX_CHANNEL, @c UART_DMA_RX_PRIO
 *
 * @section uart_dma_how_to How to Run
 * 1. Build and flash the application.
 * 2. Connect a serial terminal at the configured baud rate.
 * 3. When prompted, send exactly @c XFER_SIZE bytes from the terminal.
 * 4. Observe the terminal for status and timing output.
 *
 * @section uart_dma_result Expected Results
 * - The sample writes a prompt message via DMA.
 * - @c XFER_SIZE bytes are received via DMA RX.
 * - The received bytes are echoed back via DMA TX.
 * - TX and RX throughput figures are printed.
 *
 * @{
 */
/** @} */

/**
 * Configurable parameters for UART controller
 */
#define UART_INSTANCE       0
#define UART_BAUD_RATE      115200U

/**
 * Number of bytes to receive and echo back in the DMA loopback test.
 * Keep this small enough to type easily on a terminal.
 */
#define XFER_SIZE           9

/**
 * Configurable parameters for UART DMA transfer
 */
#define UART_DMA_TX_INSTANCE    DMA_INSTANCE0
#define UART_DMA_TX_CHANNEL     DMA_CH1
#define UART_DMA_TX_PRIO        0U

#define UART_DMA_RX_INSTANCE    DMA_INSTANCE0
#define UART_DMA_RX_CHANNEL     DMA_CH2
#define UART_DMA_RX_PRIO        1U

/**
 * Timer configuration used to measure transfer time.
 * The timer counts down; elapsed time is computed from the delta of remaining
 * microseconds.
 */
#define TIMER_INSTANCE      TIMER_SYS0
#define TIMER_PERIOD_US     0xFFFFFFFFU

#define PROMPT_STR \
    "\n\rUART DMA sample: send " XFER_SIZE_TEXT " bytes to start the test.\n\r"

/* Two-level stringify: inner macro expands the token, outer stringifies it */
#define XFER_SIZE_STR_(x)    #x
#define XFER_SIZE_STR(x)     XFER_SIZE_STR_(x)
#define XFER_SIZE_TEXT       XFER_SIZE_STR(XFER_SIZE)

static uart_handle_t uart_handle;

static uint32_t timer_elapsed_us(uint32_t start_rem_us, uint32_t end_rem_us,
        uint32_t wrap_us)
{
    if (start_rem_us >= end_rem_us)
    {
        return start_rem_us - end_rem_us;
    }
    return start_rem_us + (wrap_us - end_rem_us);
}

/**
 * @brief Perform a DMA bulk write and return elapsed time in microseconds.
 *
 * @param[in]  buf         Buffer to transmit (must be cache-line aligned).
 * @param[in]  nbytes      Number of bytes to transmit.
 * @param[out] elapsed_us  Time taken for the transfer.
 * @param[in]  timer_h     Open timer handle used for timing.
 * @param[in]  timer_wrap  Timer wrap value in microseconds.
 * @return 0 on success, negative errno on failure.
 */
static int32_t uart_dma_timed_write(uint8_t *buf, uint32_t nbytes,
        uint32_t *elapsed_us, timer_handle_t timer_h, uint32_t timer_wrap)
{
    uint32_t start_us = 0U;
    uint32_t end_us = 0U;

    if (timer_get_value_us(timer_h, &start_us) != 0)
    {
        return -EIO;
    }

    if (uart_write_sync(uart_handle, buf, nbytes) != 0)
    {
        return -EIO;
    }

    if (timer_get_value_us(timer_h, &end_us) != 0)
    {
        return -EIO;
    }

    *elapsed_us = timer_elapsed_us(start_us, end_us, timer_wrap);
    return 0;
}

/**
 * @brief Perform a DMA bulk read and return elapsed time in microseconds.
 *
 * @param[in]  buf         Buffer to receive into (must be cache-line aligned).
 * @param[in]  nbytes      Number of bytes to receive.
 * @param[out] elapsed_us  Time taken for the transfer.
 * @param[in]  timer_h     Open timer handle used for timing.
 * @param[in]  timer_wrap  Timer wrap value in microseconds.
 * @return 0 on success, negative errno on failure.
 */
static int32_t uart_dma_timed_read(uint8_t *buf, uint32_t nbytes,
        uint32_t *elapsed_us, timer_handle_t timer_h, uint32_t timer_wrap)
{
    uint32_t start_us = 0U;
    uint32_t end_us = 0U;

    if (timer_get_value_us(timer_h, &start_us) != 0)
    {
        return -EIO;
    }

    if (uart_read_sync(uart_handle, buf, nbytes) != 0)
    {
        return -EIO;
    }

    if (timer_get_value_us(timer_h, &end_us) != 0)
    {
        return -EIO;
    }

    *elapsed_us = timer_elapsed_us(start_us, end_us, timer_wrap);
    return 0;
}

/**
 * @brief Main UART DMA sample task.
 */
void uart_dma_task(void)
{
    /*
     * DMA buffers must be cache-line aligned (64 bytes) so that
     * cache_force_write_back / cache_force_invalidate operate on whole
     * cache lines and do not corrupt adjacent data.
     */
    static uint8_t rx_buf[XFER_SIZE] __attribute__((aligned(64)));
    static uint8_t tx_buf[XFER_SIZE] __attribute__((aligned(64)));

    uart_config_t uart_cfg;
    uart_dma_config_t dma_cfg;
    timer_handle_t timer_handle;
    uint32_t timer_wrap_us = 0U;
    uint32_t tx_time_us = 0U;
    uint32_t rx_time_us = 0U;
    uint64_t tx_bps = 0U;
    uint64_t rx_bps = 0U;
    int32_t retval;

    PRINT("Sample application for UART (DMA)");

    /* ------------------------------------------------------------------
     * Open and configure UART
     * ------------------------------------------------------------------ */
    uart_handle = uart_open(UART_INSTANCE);
    if (uart_handle == NULL)
    {
        ERROR("Failed to open UART instance");
        return;
    }

    uart_cfg.baud      = UART_BAUD_RATE;
    uart_cfg.wlen      = 8U;
    uart_cfg.parity    = UART_PARITY_NONE;
    uart_cfg.stop_bits = UART_STOP_BITS_1;

    retval = uart_ioctl(uart_handle, UART_SET_CONFIG, &uart_cfg);
    if (retval != 0)
    {
        ERROR("Failed to configure UART");
        (void)uart_close(uart_handle);
        return;
    }
    PRINT("UART configured: %u baud, 8N1", UART_BAUD_RATE);

    /* ------------------------------------------------------------------
     * Open and start the timer used for throughput measurement
     * ------------------------------------------------------------------ */
    timer_handle = timer_open(TIMER_INSTANCE);
    if (timer_handle == NULL)
    {
        ERROR("Failed to open timer instance");
        (void)uart_close(uart_handle);
        return;
    }

    if (timer_set_period_us(timer_handle, TIMER_PERIOD_US) != 0)
    {
        ERROR("Failed to set timer period");
        (void)timer_close(timer_handle);
        (void)uart_close(uart_handle);
        return;
    }

    if (timer_start(timer_handle) != 0)
    {
        ERROR("Failed to start timer");
        (void)timer_close(timer_handle);
        (void)uart_close(uart_handle);
        return;
    }

    if (timer_get_value_us(timer_handle, &timer_wrap_us) != 0)
    {
        ERROR("Failed to read timer wrap value");
        (void)timer_close(timer_handle);
        (void)uart_close(uart_handle);
        return;
    }

    /* ------------------------------------------------------------------
     * Enable DMA on the UART
     * ------------------------------------------------------------------ */
    dma_cfg.tx_instance = UART_DMA_TX_INSTANCE;
    dma_cfg.tx_channel  = UART_DMA_TX_CHANNEL;
    dma_cfg.tx_prio     = UART_DMA_TX_PRIO;
    dma_cfg.rx_instance = UART_DMA_RX_INSTANCE;
    dma_cfg.rx_channel  = UART_DMA_RX_CHANNEL;
    dma_cfg.rx_prio     = UART_DMA_RX_PRIO;

    /* ------------------------------------------------------------------
     * Send the prompt BEFORE enabling DMA.
     * String literals live in .rodata (flash); the DMA engine cannot read
     * from flash. uart_write_polling bypasses DMA and cache entirely.
     * ------------------------------------------------------------------ */
    (void)uart_write_polling(uart_handle, (uint8_t *)PROMPT_STR,
            sizeof(PROMPT_STR) - 1U);

    retval = uart_ioctl(uart_handle, UART_ENABLE_DMA, &dma_cfg);
    if (retval != 0)
    {
        ERROR("Failed to enable UART DMA");
        (void)timer_close(timer_handle);
        (void)uart_close(uart_handle);
        return;
    }

    /* ------------------------------------------------------------------
     * DMA RX: receive XFER_SIZE bytes
     * ------------------------------------------------------------------ */
    (void)uart_write_polling(uart_handle,
            (uint8_t *)"Waiting for DMA RX...\n\r", 24U);

    (void)memset(rx_buf, 0, sizeof(rx_buf));

    retval = uart_dma_timed_read(rx_buf, XFER_SIZE, &rx_time_us,
            timer_handle, timer_wrap_us);
    if (retval != 0)
    {
        ERROR("DMA RX failed");
        (void)uart_ioctl(uart_handle, UART_DISABLE_DMA, NULL);
        (void)timer_close(timer_handle);
        (void)uart_close(uart_handle);
        return;
    }

    if (rx_time_us == 0U)
    {
        ERROR("RX time measured as 0 us");
        (void)uart_ioctl(uart_handle, UART_DISABLE_DMA, NULL);
        (void)timer_close(timer_handle);
        (void)uart_close(uart_handle);
        return;
    }

    rx_bps = ((uint64_t)XFER_SIZE * 1000000ULL) / rx_time_us;
    (void)uart_write_polling(uart_handle,
            (uint8_t *)"DMA RX done. Echoing back via DMA TX...\n\r", 42U);

    /* ------------------------------------------------------------------
     * DMA TX: echo received data back.
     * tx_buf is a static RAM buffer — safe for DMA source.
     * ------------------------------------------------------------------ */
    (void)memcpy(tx_buf, rx_buf, XFER_SIZE);

    retval = uart_dma_timed_write(tx_buf, XFER_SIZE, &tx_time_us,
            timer_handle, timer_wrap_us);
    if (retval != 0)
    {
        ERROR("DMA TX failed");
        (void)uart_ioctl(uart_handle, UART_DISABLE_DMA, NULL);
        (void)timer_close(timer_handle);
        (void)uart_close(uart_handle);
        return;
    }

    if (tx_time_us == 0U)
    {
        ERROR("TX time measured as 0 us");
        (void)uart_ioctl(uart_handle, UART_DISABLE_DMA, NULL);
        (void)timer_close(timer_handle);
        (void)uart_close(uart_handle);
        return;
    }

    tx_bps = ((uint64_t)XFER_SIZE * 1000000ULL) / tx_time_us;
    (void)uart_write_polling(uart_handle,
            (uint8_t *)"\n\rDMA TX echo done.\n\r", 21U);

    /* ------------------------------------------------------------------
     * Disable DMA, release resources
     * ------------------------------------------------------------------ */
    retval = uart_ioctl(uart_handle, UART_DISABLE_DMA, NULL);
    if (retval != 0)
    {
        ERROR("Failed to disable UART DMA");
    }

    (void)timer_close(timer_handle);

    (void)uart_write_polling(uart_handle,
            (uint8_t *)"UART DMA sample application completed.\n\r", 40U);

    retval = uart_close(uart_handle);
    if (retval != 0)
    {
        ERROR("Failed to close UART instance");
        return;
    }
}
