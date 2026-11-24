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
 * This sample demonstrates using the UART driver in DMA mode. The user types
 * a line of up to @c UART_DMA_MAX_XFER_SIZE bytes and presses Enter. Every
 * byte is received with a DMA RX transfer, and the whole line is then echoed
 * back with a single DMA TX transfer.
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
 * - Maximum line length: @c UART_DMA_MAX_XFER_SIZE
 * - DMA channel selection:
 *   - TX: @c UART_DMA_TX_INSTANCE, @c UART_DMA_TX_CHANNEL, @c UART_DMA_TX_PRIO
 *   - RX: @c UART_DMA_RX_INSTANCE, @c UART_DMA_RX_CHANNEL, @c UART_DMA_RX_PRIO
 *
 * @section uart_dma_how_to How to Run
 * 1. Build and flash the application.
 * 2. Connect a serial terminal at the configured baud rate.
 * 3. When prompted, type 0 to @c UART_DMA_MAX_XFER_SIZE bytes and press
 *    Enter. Input also ends automatically once the maximum is reached.
 * 4. Observe the terminal for the echoed data and status output.
 *
 * @section uart_dma_result Expected Results
 * - The received bytes are echoed back via DMA TX.
 * - The number of received bytes is printed.
 * - If Enter is pressed without any data, the sample reports that there
 *   is nothing to echo and completes.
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
 * Maximum number of bytes accepted in one line. The UART driver limits a
 * single DMA transfer to 2048 bytes.
 */
#define UART_DMA_MAX_XFER_SIZE    256U

/**
 * Configurable parameters for UART DMA transfer
 */
#define UART_DMA_TX_INSTANCE    DMA_INSTANCE0
#define UART_DMA_TX_CHANNEL     DMA_CH1
#define UART_DMA_TX_PRIO        0U

#define UART_DMA_RX_INSTANCE    DMA_INSTANCE0
#define UART_DMA_RX_CHANNEL     DMA_CH2
#define UART_DMA_RX_PRIO        1U

static uart_handle_t uart_handle;

/**
 * @brief Print a string with polling (bypasses DMA).
 */
static void uart_puts(const char *str)
{
    (void)uart_write_polling(uart_handle, (uint8_t *)str,
            (uint32_t)strlen(str));
}

/**
 * @brief Receive a line via DMA, one byte per DMA transfer.
 *
 * Stops on carriage return / line feed or when @p max_len bytes are received.
 * The terminating character is not stored.
 *
 * @param[out] buf      Buffer to receive into.
 * @param[in]  max_len  Maximum number of bytes to receive.
 * @param[out] len      Number of bytes received.
 * @return 0 on success, negative errno on failure.
 */
static int32_t uart_dma_read_line(uint8_t *buf, uint32_t max_len,
        uint32_t *len)
{
    /* Cache-line aligned so the driver's cache maintenance stays local */
    static uint8_t rx_byte[64] __attribute__((aligned(64)));
    uint32_t count = 0U;

    while (count < max_len)
    {
        if (uart_read_sync(uart_handle, rx_byte, 1U) != 0)
        {
            return -EIO;
        }
        if ((rx_byte[0] == (uint8_t)'\r') || (rx_byte[0] == (uint8_t)'\n'))
        {
            break;
        }
        buf[count] = rx_byte[0];
        count++;
    }

    *len = count;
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
    static uint8_t rx_buf[UART_DMA_MAX_XFER_SIZE] __attribute__((aligned(64)));
    static uint8_t tx_buf[UART_DMA_MAX_XFER_SIZE] __attribute__((aligned(64)));

    uart_config_t uart_cfg;
    uart_dma_config_t dma_cfg;
    char msg[96];
    uint32_t rx_len = 0U;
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
     * Send the prompt BEFORE enabling DMA.
     * String literals live in .rodata (flash); the DMA engine cannot read
     * from flash. uart_write_polling bypasses DMA and cache entirely.
     * ------------------------------------------------------------------ */
    (void)snprintf(msg, sizeof(msg),
            "\n\rUART DMA sample: type up to %u bytes and press Enter.\n\r",
            UART_DMA_MAX_XFER_SIZE);
    uart_puts(msg);

    /* ------------------------------------------------------------------
     * Enable DMA on the UART
     * ------------------------------------------------------------------ */
    dma_cfg.tx_instance = UART_DMA_TX_INSTANCE;
    dma_cfg.tx_channel  = UART_DMA_TX_CHANNEL;
    dma_cfg.tx_prio     = UART_DMA_TX_PRIO;
    dma_cfg.rx_instance = UART_DMA_RX_INSTANCE;
    dma_cfg.rx_channel  = UART_DMA_RX_CHANNEL;
    dma_cfg.rx_prio     = UART_DMA_RX_PRIO;

    retval = uart_ioctl(uart_handle, UART_ENABLE_DMA, &dma_cfg);
    if (retval != 0)
    {
        ERROR("Failed to enable UART DMA");
        (void)uart_close(uart_handle);
        return;
    }

    /* ------------------------------------------------------------------
     * DMA RX: receive until Enter or the maximum size
     * ------------------------------------------------------------------ */
    uart_puts("Waiting for DMA RX...\n\r");

    (void)memset(rx_buf, 0, sizeof(rx_buf));
    retval = uart_dma_read_line(rx_buf, UART_DMA_MAX_XFER_SIZE, &rx_len);
    if (retval != 0)
    {
        ERROR("DMA RX failed");
        (void)uart_ioctl(uart_handle, UART_DISABLE_DMA, NULL);
        (void)uart_close(uart_handle);
        return;
    }

    (void)snprintf(msg, sizeof(msg), "DMA RX done: %u bytes received.\n\r",
            (unsigned int)rx_len);
    uart_puts(msg);

    /* ------------------------------------------------------------------
     * DMA TX: echo received data back.
     * tx_buf is a static RAM buffer — safe for DMA source.
     * ------------------------------------------------------------------ */
    if (rx_len == 0U)
    {
        uart_puts("No data received, nothing to echo.\n\r");
    }
    else
    {
        uart_puts("Echoing back via DMA TX...\n\r");
        (void)memcpy(tx_buf, rx_buf, rx_len);

        retval = uart_write_sync(uart_handle, tx_buf, rx_len);
        if (retval != 0)
        {
            ERROR("DMA TX failed");
            (void)uart_ioctl(uart_handle, UART_DISABLE_DMA, NULL);
            (void)uart_close(uart_handle);
            return;
        }
        uart_puts("\n\rDMA TX echo done.\n\r");
    }

    /* ------------------------------------------------------------------
     * Disable DMA, release resources
     * ------------------------------------------------------------------ */
    retval = uart_ioctl(uart_handle, UART_DISABLE_DMA, NULL);
    if (retval != 0)
    {
        ERROR("Failed to disable UART DMA");
    }

    uart_puts("UART DMA sample application completed.\n\r");

    retval = uart_close(uart_handle);
    if (retval != 0)
    {
        ERROR("Failed to close UART instance");
        return;
    }
}
