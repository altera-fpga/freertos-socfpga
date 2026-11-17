/*
 * SPDX-FileCopyrightText: Copyright (C) 2025-2026 Altera Corporation
 *
 * SPDX-License-Identifier: MIT-0
 *
 * HAL driver implementation for UART
 */

/*
    File: UART Driver Implementation

    Implements the UART driver: 14 functions, 4 of them local to this file.
*/

#include <string.h>
#include <errno.h>
#include <stdbool.h>
#include "socfpga_uart.h"
#include "socfpga_uart_ll.h"
#include "socfpga_uart_reg.h"
#include "socfpga_interrupt.h"
#include "socfpga_dma.h"
#include "socfpga_cache.h"
#include "osal.h"
#include "osal_log.h"

#define GET_INT_ID(instance)    ((instance == 1U) ? (UART1IRQ) : (UART0IRQ))

#ifndef configUART_SYNC_TIMEOUT_MS
#define configUART_SYNC_TIMEOUT_MS  OSAL_TIMEOUT_WAIT_FOREVER
#endif

/* Context used to share a single DMA callback for TX and RX. */
typedef struct
{
    uart_handle_t huart;
    bool is_tx;
} uart_dma_cb_ctx_t;

struct uart_descriptor
{
    bool is_open;
    uint32_t instance;
    bool tx_is_busy;
    bool rx_is_busy;
    bool tx_is_async;
    bool rx_is_async;
    uint32_t base_address;
    size_t tx_bytes_left;
    size_t rx_bytes_left;
    size_t tx_size;
    size_t rx_size;
    uint8_t *tx_buf;
    uint8_t *rx_buf;
    uart_callback_t callback_fn;
    void *cb_user_context;
    osal_mutex_def_t mutex_mem;
    osal_semaphore_def_t wr_sem_mem;
    osal_semaphore_def_t rd_sem_mem;
    osal_mutex_t mutex;
    osal_semaphore_t rd_sem;
    osal_semaphore_t wr_sem;
    bool dma_enabled;
    dma_handle_t h_dma_tx;
    dma_handle_t h_dma_rx;
    uart_dma_cb_ctx_t dma_cb_tx_ctx;
    uart_dma_cb_ctx_t dma_cb_rx_ctx;
};

static struct uart_descriptor uart_descriptors[UART_MAX_INSTANCE];

static dma_xfer_cfg_t uart_tx_dma_xfer[UART_MAX_INSTANCE];
static dma_xfer_cfg_t uart_rx_dma_xfer[UART_MAX_INSTANCE];

/*
 * APB bus limitation: all DMA writes to peripheral registers must be 32-bit
 * wide. Each TX byte is expanded into a uint32_t (data in LSB, upper bytes
 * zero) so the DMA generates 32-bit AXI transactions to UART_THR.
 * In the RX direction the AXI bridge discards the upper bits automatically,
 * so 1-byte-wide DMA reads from UART_RBR work without any staging.
 */
#define UART_DMA_TX_MAX_SIZE    2048U
static uint32_t uart_dma_tx_staging[UART_MAX_INSTANCE][UART_DMA_TX_MAX_SIZE]
        __attribute__((aligned(64)));

#ifdef AGILEX27
/*
 * Agilex27 only accepts 32-bit reads from UART_RBR, so RX is also staged:
 * each received byte lands in the LSB of a uint32_t and is packed into the
 * caller's buffer on completion.
 */
#define UART_DMA_RX_MAX_SIZE    2048U
static uint32_t uart_dma_rx_staging[UART_MAX_INSTANCE][UART_DMA_RX_MAX_SIZE]
        __attribute__((aligned(64)));
#endif

static void uart_dma_callback(void *p_usr_cntxt);
static void uart_dma_close_channels(uart_handle_t huart);
static int32_t uart_dma_init(uart_handle_t huart, uart_dma_config_t *cfg);
static int32_t uart_dma_deinit(uart_handle_t huart);
static int32_t uart_dma_write(uart_handle_t huart, uint8_t *buf, uint32_t nbytes);
static int32_t uart_dma_read(uart_handle_t huart, uint8_t *buf, uint32_t nbytes);

void uart_isr(void *param);

/*
    Function: uart_is_handle_valid

    Check if the UART handle is valid
*/

static bool uart_is_handle_valid(uart_handle_t handle)
{
    if ((handle == &uart_descriptors[0]) || (handle == &uart_descriptors[1]))
    {
        return true;
    }
    return false;
}

uart_handle_t uart_open(uint32_t instance)
{
    uart_handle_t handle;
    socfpga_hpu_interrupt_t int_id;
    socfpga_interrupt_err_t int_ret;

    if (instance >= UART_MAX_INSTANCE)
    {
        return NULL;
    }

    handle = &(uart_descriptors[instance]);

    if (handle->is_open == true)
    {
        return NULL;
    }

    (void)memset(handle, 0, sizeof(struct uart_descriptor));
    handle->is_open = true;
    handle->instance = instance;
    handle->base_address = GET_UART_BASE_ADDRESS(instance);

    int_id = GET_INT_ID(instance);
    int_ret = interrupt_register_isr(int_id, uart_isr, handle);
    if (int_ret != ERR_OK)
    {
        return NULL;
    }

    int_ret = interrupt_enable(int_id, GIC_INTERRUPT_PRIORITY_UART);
    if (int_ret != ERR_OK)
    {
        return NULL;
    }

    handle->mutex = osal_mutex_create(&handle->mutex_mem);
    handle->rd_sem = osal_semaphore_create(&handle->rd_sem_mem);
    handle->wr_sem = osal_semaphore_create(&handle->wr_sem_mem);
    if ((handle->mutex == NULL) || (handle->rd_sem == NULL) || (handle->wr_sem == NULL))
    {
        handle->is_open = false;
        return NULL;
    }
    uart_init(instance);
    return handle;
}

int32_t uart_ioctl(uart_handle_t const huart, uart_ioctl_t cmd, void *const buf)
{
    uart_config_t config =
    {
        0
    };
    int32_t res = 0;
    uint16_t bytes_left;

    if (uart_is_handle_valid(huart) == false)
    {
        return -EINVAL;
    }
    if ((buf == NULL) && (cmd != UART_DISABLE_DMA))
    {
        return -EINVAL;
    }

    switch (cmd)
    {
        case UART_SET_CONFIG:
            if (huart->tx_is_busy || huart->rx_is_busy)
            {
                res = -EBUSY;
                break;
            }
            config = *(uart_config_t *)buf;

            uart_set_config(huart->base_address, config.parity,
                    config.stop_bits, config.wlen);

            if (uart_set_baud(huart->base_address, config.baud) != 1U)
            {
                res = -EINVAL;
            }
            break;

        case UART_GET_CONFIG:
            uart_get_config(huart->base_address, &config.baud, &config.parity,
                    &config.stop_bits, &config.wlen);
            *(uart_config_t *)buf = config;
            break;

        case UART_GET_TX_NBYTES:
            bytes_left = (uint16_t)((huart->tx_size - huart->tx_bytes_left) &
                    0xFFFFU);
            *(uint16_t *)buf = bytes_left;
            break;

        case UART_GET_RX_NBYTES:
            bytes_left = (uint16_t)((huart->rx_size - huart->rx_bytes_left) &
                    0xFFFFU);
            *(uint16_t *)buf = bytes_left;
            break;

        case UART_GET_TX_STATE:
            *(int32_t *)buf = 0;
            if (huart->tx_is_busy != 0)
            {
                *(int32_t *)buf = -EBUSY;
            }
            break;

        case UART_GET_RX_STATE:
            *(int32_t *)buf = 0;
            if (huart->rx_is_busy != 0)
            {
                *(int32_t *)buf = -EBUSY;
            }
            break;

        case UART_ENABLE_DMA:
            if (huart->tx_is_busy || huart->rx_is_busy)
            {
                res = -EBUSY;
                break;
            }
            if (huart->dma_enabled == true)
            {
                res = -EBUSY;
                break;
            }
            if (uart_dma_init(huart, (uart_dma_config_t *)buf) != 0)
            {
                res = -EIO;
            }
            break;

        case UART_DISABLE_DMA:
            if (huart->tx_is_busy || huart->rx_is_busy)
            {
                res = -EBUSY;
                break;
            }
            if (huart->dma_enabled == false)
            {
                res = -EINVAL;
                break;
            }
            res = uart_dma_deinit(huart);
            break;

        default:
            res = -EINVAL;
            break;
    }
    return res;
}

int32_t uart_set_callback(uart_handle_t const huart, uart_callback_t callback,
        void *param)
{
    if (huart == NULL)
    {
        return -EINVAL;
    }

    if (osal_mutex_lock(huart->mutex, OSAL_TIMEOUT_WAIT_FOREVER))
    {
        if (huart->tx_is_busy || huart->rx_is_busy)
        {
            if (osal_mutex_unlock(huart->mutex) == false)
            {
                return -EIO;
            }
            return -EBUSY;
        }

        huart->callback_fn = callback;
        huart->cb_user_context = param;

        if (osal_mutex_unlock(huart->mutex) == false)
        {
            return -EIO;
        }
    }

    return 0;
}

/*
    Function: uart_write

    Start writing data to transmit FIFO and enable tx interrupt Update the
    number of bytes
*/

static void uart_write(uart_handle_t huart, uint8_t *const buffer,
        uint32_t nbytes)
{
    uint16_t byte_count = 0U;
    huart->tx_bytes_left = nbytes;

    byte_count = uart_write_fifo(huart->base_address, buffer, nbytes);

    huart->tx_bytes_left = huart->tx_bytes_left - byte_count;
    huart->tx_buf += byte_count;

    uart_enable_interrupt(huart->base_address, INTERRUPT_TX);
}

/*
    Function: uart_read

    Start reading data from receive FIFO Enable rx interrupt if required
*/

static int32_t uart_read(uart_handle_t huart, uint8_t *const buffer,
        uint32_t nbytes)
{
    uint16_t byte_count = 0U;
    huart->rx_bytes_left = nbytes;

    byte_count = uart_read_fifo(huart->base_address, buffer, nbytes);

    huart->rx_bytes_left -= byte_count;
    huart->rx_buf += byte_count;

    if (huart->rx_bytes_left > 0U)
    {
        uart_enable_interrupt(huart->base_address, INTERRUPT_RX);
    }
    else
    {
        if (huart->rx_is_async == true)
        {

            if (huart->callback_fn != NULL)
            {
                huart->callback_fn(UART_RD_DONE, huart->cb_user_context);
            }
            huart->rx_is_async = false;
            huart->rx_is_busy = false;
        }
        else
        {
            if (osal_semaphore_post(huart->rd_sem) == false)
            {
                return -EIO;
            }
        }
    }

    return 0;
}

int32_t uart_write_async(uart_handle_t const huart, uint8_t *const buf,
        uint32_t nbytes)
{
    if ((uart_is_handle_valid(huart) == false) || (buf == NULL) || (nbytes == 0U))
    {
        return -EINVAL;
    }

    if (osal_mutex_lock(huart->mutex, OSAL_TIMEOUT_WAIT_FOREVER))
    {
        if (huart->is_open == false)
        {
            if (osal_mutex_unlock(huart->mutex) == false)
            {
                return -EIO;
            }
            return -EINVAL;
        }

        if (huart->tx_is_busy == true)
        {
            if (osal_mutex_unlock(huart->mutex) == false)
            {
                return -EIO;
            }
            return -EBUSY;
        }

        huart->tx_is_busy = true;
        huart->tx_is_async = true;
        if (osal_mutex_unlock(huart->mutex) == false)
        {
            return -EIO;
        }
    }

    huart->tx_buf = buf;
    huart->tx_size = nbytes;

    if (huart->dma_enabled == true)
    {
        if (uart_dma_write(huart, buf, nbytes) != 0)
        {
            huart->tx_is_busy = false;
            huart->tx_is_async = false;
            return -EIO;
        }
        return 0;
    }

    uart_write(huart, buf, nbytes);

    return 0;
}

int32_t uart_write_sync(uart_handle_t const huart, uint8_t *const buf,
        uint32_t nbytes)
{
    bool tx_sem_return;
    if ((uart_is_handle_valid(huart) == false) || (buf == NULL) || (nbytes == 0U))
    {
        return -EINVAL;
    }

    if (osal_mutex_lock(huart->mutex, OSAL_TIMEOUT_WAIT_FOREVER))
    {
        if (huart->is_open == false)
        {
            if (osal_mutex_unlock(huart->mutex) == false)
            {
                return -EIO;
            }
            return -EINVAL;
        }

        if (huart->tx_is_busy == true)
        {
            if (osal_mutex_unlock(huart->mutex) == false)
            {
                return -EIO;
            }
            return -EBUSY;
        }

        huart->tx_is_busy = true;
        huart->tx_is_async = false;
        if (osal_mutex_unlock(huart->mutex) == false)
        {
            return -EIO;
        }
    }

    huart->tx_buf = buf;
    huart->tx_size = nbytes;

    if (huart->dma_enabled == true)
    {
        if (uart_dma_write(huart, buf, nbytes) != 0)
        {
            huart->tx_is_busy = false;
            huart->tx_is_async = false;
            return -EIO;
        }
        tx_sem_return =
                osal_semaphore_wait(huart->wr_sem, configUART_SYNC_TIMEOUT_MS);
        if (tx_sem_return == true)
        {
            huart->tx_is_busy = false;
        }
        return 0;
    }

    uart_write(huart, buf, nbytes);

    tx_sem_return =
            osal_semaphore_wait(huart->wr_sem, configUART_SYNC_TIMEOUT_MS);
    if (tx_sem_return == true)
    {
        huart->tx_is_busy = false;
    }

    return 0;
}

int32_t uart_write_polling(uart_handle_t const huart, uint8_t *const buf,
        uint32_t nbytes)
{
    uint32_t written;

    if ((uart_is_handle_valid(huart) == false) || (buf == NULL) || (nbytes == 0U))
    {
        return -EINVAL;
    }

    if (huart->is_open == false)
    {
        return -EINVAL;
    }

    huart->tx_is_busy = true;
    huart->tx_is_async = false;
    written = uart_tx_polling(huart->base_address, buf, nbytes);
    huart->tx_is_busy = false;

    if (written != nbytes)
    {
        return -EIO;
    }
    return 0;
}

int32_t uart_read_async(uart_handle_t const huart, uint8_t *const buf,
        uint32_t nbytes)
{
    if ((uart_is_handle_valid(huart) == false) || (buf == NULL) || (nbytes == 0U))
    {
        return -EINVAL;
    }

    if (osal_mutex_lock(huart->mutex, OSAL_TIMEOUT_WAIT_FOREVER))
    {
        if (huart->is_open == false)
        {
            if (osal_mutex_unlock(huart->mutex) == false)
            {
                return -EIO;
            }
            return -EINVAL;
        }

        if (huart->rx_is_busy == true)
        {
            if (osal_mutex_unlock(huart->mutex) == false)
            {
                return -EIO;
            }
            return -EBUSY;
        }

        huart->rx_is_busy = true;
        huart->rx_is_async = true;
        if (osal_mutex_unlock(huart->mutex) == false)
        {
            return -EIO;
        }
    }

    huart->rx_buf = buf;
    huart->rx_size = nbytes;

    if (huart->dma_enabled == true)
    {
        if (uart_dma_read(huart, buf, nbytes) != 0)
        {
            huart->rx_is_busy = false;
            huart->rx_is_async = false;
            return -EIO;
        }
        return 0;
    }

    if (uart_read(huart, buf, nbytes) != 0)
    {
        return -EIO;
    }

    return 0;
}

int32_t uart_read_sync(uart_handle_t const huart, uint8_t *const buf,
        uint32_t nbytes)
{
    bool rx_sem_return;

    if ((uart_is_handle_valid(huart) == false) || (buf == NULL) || (nbytes == 0U))
    {
        return -EINVAL;
    }
    if (osal_mutex_lock(huart->mutex, OSAL_TIMEOUT_WAIT_FOREVER))
    {
        if (huart->is_open == false)
        {
            if (osal_mutex_unlock(huart->mutex) == false)
            {
                return -EIO;
            }
            return -EINVAL;
        }

        if (huart->rx_is_busy == true)
        {
            if (osal_mutex_unlock(huart->mutex) == false)
            {
                return -EIO;
            }
            return -EBUSY;
        }

        huart->rx_is_busy = true;
        huart->rx_is_async = false;
        if (osal_mutex_unlock(huart->mutex) == false)
        {
            return -EIO;
        }
    }
    huart->rx_buf = buf;
    huart->rx_size = nbytes;

    if (huart->dma_enabled == true)
    {
        if (uart_dma_read(huart, buf, nbytes) != 0)
        {
            huart->rx_is_busy = false;
            huart->rx_is_async = false;
            return -EIO;
        }
        rx_sem_return =
                osal_semaphore_wait(huart->rd_sem, configUART_SYNC_TIMEOUT_MS);
        huart->rx_is_busy = false;
        return 0;
    }

    if (uart_read(huart, buf, nbytes) != 0)
    {
        return -EIO;
    }

    rx_sem_return =
            osal_semaphore_wait(huart->rd_sem, configUART_SYNC_TIMEOUT_MS);

    if (rx_sem_return == false)
    {
        uart_disable_interrupt(huart->base_address, INTERRUPT_RX);
        huart->rx_is_busy = false;
    }
    else
    {
        huart->rx_is_busy = false;
    }

    return 0;
}

int32_t uart_cancel(uart_handle_t const huart)
{
    if ((huart == NULL) || (uart_is_handle_valid(huart) == false))
    {
        return -EINVAL;
    }
    return -ENOSYS;
}

int32_t uart_close(uart_handle_t const huart)
{

    if ((huart == NULL) || (huart->is_open == false))
    {
        return -EINVAL;
    }

    if (osal_semaphore_delete(huart->rd_sem) == false)
    {
        return -EFAULT;
    }
    if (osal_semaphore_delete(huart->wr_sem) == false)
    {
        return -EFAULT;
    }

    if (huart->dma_enabled == true)
    {
        (void)uart_dma_deinit(huart);
    }

    uart_deinit(huart->instance);
    huart->is_open = false;

    return 0;
}
/*
    Function: uart_isr

    Interrupt handler for UART
*/
void uart_isr(void *param)
{
    uart_handle_t huart;
    uint32_t id;
    uint16_t rx_byte_count;
    uint16_t tx_byte_count;

    huart = (uart_handle_t)param;
    if (uart_is_handle_valid(huart) == false)
    {
        return;
    }

    id = get_int_status(huart->base_address);

    switch (id)
    {
        case UART_RXBUF_RDY_INT:
            if (huart->rx_bytes_left == 0U)
            {
                /*
                 * No read pending: discard the RX FIFO, otherwise the
                 * RX data / character timeout condition re-triggers forever.
                 */
                uint8_t discard[16];

                while (uart_read_fifo(huart->base_address, discard,
                        (uint32_t)sizeof(discard)) != 0U)
                {
                }
                uart_disable_interrupt(huart->base_address, INTERRUPT_RX);
                break;
            }
            if (huart->dma_enabled == true)
            {
                /* The DMA RX channel drains the FIFO */
                break;
            }
            if (huart->rx_bytes_left > 0U)
            {
                rx_byte_count = uart_read_fifo(huart->base_address,
                        huart->rx_buf,
                        huart->rx_bytes_left);

                huart->rx_bytes_left -= rx_byte_count;
                huart->rx_buf += rx_byte_count;
            }
            if (huart->rx_bytes_left == 0U)
            {
                uart_disable_interrupt(huart->base_address, INTERRUPT_RX);

                if (huart->rx_is_async == true)
                {

                    if (huart->callback_fn != NULL)
                    {
                        huart->callback_fn(UART_RD_DONE,
                                huart->cb_user_context);
                    }
                    huart->rx_is_async = false;
                    huart->rx_is_busy = false;
                }
                else
                {
                    (void)osal_semaphore_post(huart->rd_sem);
                }
            }

            break;

        case UART_TXBUF_EMPTY_INT:
            if (huart->tx_bytes_left > 0U)
            {
                tx_byte_count = uart_write_fifo(huart->base_address,
                        huart->tx_buf,
                        huart->tx_bytes_left);

                huart->tx_bytes_left = huart->tx_bytes_left - tx_byte_count;
                huart->tx_buf += tx_byte_count;
            }
            else
            {
                uart_disable_interrupt(huart->base_address, INTERRUPT_TX);
                if (huart->tx_is_async == true)
                {

                    if (huart->callback_fn != NULL)
                    {
                        huart->callback_fn(UART_WR_DONE,
                                huart->cb_user_context);
                    }
                    huart->tx_is_async = false;
                    huart->tx_is_busy = false;
                }
                else
                {
                    (void)osal_semaphore_post(huart->wr_sem);
                }
            }
            break;

        case UART_HW_ERR_INT:
            break;

        default:
            /* do nothing */
            break;
    }
}

/* -------------------------------------------------------------------------
 * DMA helper functions
 * ---------------------------------------------------------------------- */

/**
 * @brief DMA completion callback shared by TX and RX channels.
 *        TX and RX are independent for UART; each fires its own completion.
 */
static void uart_dma_callback(void *p_usr_cntxt)
{
    uart_dma_cb_ctx_t *ctx = (uart_dma_cb_ctx_t *)p_usr_cntxt;
    uart_handle_t huart;

    if ((ctx == NULL) || (ctx->huart == NULL))
    {
        return;
    }

    huart = ctx->huart;

    if (ctx->is_tx == true)
    {
        huart->tx_bytes_left = 0U;

        if (huart->tx_is_async == true)
        {
            huart->tx_is_async = false;
            huart->tx_is_busy = false;
            if (huart->callback_fn != NULL)
            {
                huart->callback_fn(UART_WR_DONE, huart->cb_user_context);
            }
        }
        else
        {
            (void)osal_semaphore_post(huart->wr_sem);
        }
    }
    else
    {
#ifdef AGILEX27
        uint32_t *staging = uart_dma_rx_staging[huart->instance];
        size_t i;

        cache_force_invalidate(staging, huart->rx_size * sizeof(uint32_t));
        for (i = 0U; i < huart->rx_size; i++)
        {
            huart->rx_buf[i] = (uint8_t)staging[i];
        }
#endif
        huart->rx_bytes_left = 0U;

        if (huart->rx_is_async == true)
        {
            huart->rx_is_async = false;
            huart->rx_is_busy = false;
            if (huart->callback_fn != NULL)
            {
                huart->callback_fn(UART_RD_DONE, huart->cb_user_context);
            }
        }
        else
        {
            (void)osal_semaphore_post(huart->rd_sem);
        }
    }
}

/**
 * @brief Close and nullify both UART DMA channel handles.
 */
static void uart_dma_close_channels(uart_handle_t huart)
{
    if (huart->h_dma_tx != NULL)
    {
        (void)dma_close(huart->h_dma_tx);
        huart->h_dma_tx = NULL;
    }
    if (huart->h_dma_rx != NULL)
    {
        (void)dma_close(huart->h_dma_rx);
        huart->h_dma_rx = NULL;
    }
}

/**
 * @brief Open and configure DMA channels for UART TX and RX.
 */
static int32_t uart_dma_init(uart_handle_t huart, uart_dma_config_t *cfg)
{
    dma_config_t tx_cfg = { 0 };
    dma_config_t rx_cfg = { 0 };
    dma_peri_id_t tx_peri_id;
    dma_peri_id_t rx_peri_id;

    tx_peri_id = (huart->instance == 1U) ? DMA_ID_UART1_TX : DMA_ID_UART0_TX;
    rx_peri_id = (huart->instance == 1U) ? DMA_ID_UART1_RX : DMA_ID_UART0_RX;

    huart->h_dma_tx = dma_open(cfg->tx_instance, cfg->tx_channel);
    huart->h_dma_rx = dma_open(cfg->rx_instance, cfg->rx_channel);
    if ((huart->h_dma_tx == NULL) || (huart->h_dma_rx == NULL))
    {
        uart_dma_close_channels(huart);
        return -EIO;
    }

    tx_cfg.instance  = cfg->tx_instance;
    tx_cfg.ch_dir    = DMA_MEM_TO_PERI_DMAC;
    tx_cfg.ch_prio   = cfg->tx_prio;
    tx_cfg.peri_id   = tx_peri_id;
    tx_cfg.callback  = uart_dma_callback;
    huart->dma_cb_tx_ctx.huart = huart;
    huart->dma_cb_tx_ctx.is_tx = true;
    tx_cfg.usr_cntxt = &huart->dma_cb_tx_ctx;

    rx_cfg.instance  = cfg->rx_instance;
    rx_cfg.ch_dir    = DMA_PERI_TO_MEM_DMAC;
    rx_cfg.ch_prio   = cfg->rx_prio;
    rx_cfg.peri_id   = rx_peri_id;
    rx_cfg.callback  = uart_dma_callback;
    huart->dma_cb_rx_ctx.huart = huart;
    huart->dma_cb_rx_ctx.is_tx = false;
    rx_cfg.usr_cntxt = &huart->dma_cb_rx_ctx;

    if (dma_config(huart->h_dma_tx, &tx_cfg) != 0)
    {
        uart_dma_close_channels(huart);
        return -EIO;
    }

    if (dma_config(huart->h_dma_rx, &rx_cfg) != 0)
    {
        uart_dma_close_channels(huart);
        return -EIO;
    }

    uart_enable_dma_mode(huart->base_address);
    huart->dma_enabled = true;
    return 0;
}

/**
 * @brief Disable DMA mode and release both DMA channels.
 */
static int32_t uart_dma_deinit(uart_handle_t huart)
{
    uart_disable_dma_mode(huart->base_address);
    uart_dma_close_channels(huart);
    huart->dma_enabled = false;
    return 0;
}

/**
 * @brief Start a DMA TX transfer: memory -> UART THR.
 *
 * The UART is on the APB bus which requires 32-bit transactions. Each source
 * byte is expanded into a uint32_t in the staging buffer so the DMA issues
 * 32-bit writes to UART_THR (matching the behaviour of uart_tx_polling).
 */
static int32_t uart_dma_write(uart_handle_t huart, uint8_t *buf,
        uint32_t nbytes)
{
    dma_xfer_cfg_t *xfer = &uart_tx_dma_xfer[huart->instance];
    uint32_t *staging = uart_dma_tx_staging[huart->instance];
    uint32_t i;

    if (nbytes > UART_DMA_TX_MAX_SIZE)
    {
        return -EINVAL;
    }

    /* Expand each byte into a uint32_t (APB requires 32-bit writes). */
    for (i = 0U; i < nbytes; i++)
    {
        staging[i] = (uint32_t)buf[i];
    }

    cache_force_write_back(staging, nbytes * sizeof(uint32_t));

    xfer->src           = (uint64_t)(uintptr_t)staging;
    xfer->dst           = (uint64_t)(uintptr_t)(huart->base_address + UART_THR);
    xfer->blk_size      = nbytes * (uint32_t)sizeof(uint32_t);
    xfer->src_burst_len = DMA_BURST_LEN_1;
    xfer->dst_burst_len = DMA_BURST_LEN_1;
    xfer->next_xfer_cfg = NULL;

    huart->tx_bytes_left = nbytes;

    if (dma_setup_transfer(huart->h_dma_tx, xfer, 1U,
            DMA_XFER_WIDTH4, DMA_XFER_WIDTH4) != 0)
    {
        return -EIO;
    }

    if (dma_start_transfer(huart->h_dma_tx) != 0)
    {
        return -EIO;
    }

    return 0;
}

/**
 * @brief Start a DMA RX transfer: UART RBR -> memory.
 */
static int32_t uart_dma_read(uart_handle_t huart, uint8_t *buf,
        uint32_t nbytes)
{
    dma_xfer_cfg_t *xfer = &uart_rx_dma_xfer[huart->instance];
#ifdef AGILEX27
    uint32_t *staging = uart_dma_rx_staging[huart->instance];

    (void)buf;
    if (nbytes > UART_DMA_RX_MAX_SIZE)
    {
    return -EINVAL;
    }

    cache_force_invalidate(staging, nbytes * sizeof(uint32_t));

    xfer->src           = (uint64_t)(uintptr_t)(huart->base_address + UART_RBR);
    xfer->dst           = (uint64_t)(uintptr_t)staging;
    xfer->blk_size      = nbytes * (uint32_t)sizeof(uint32_t);
#else
    cache_force_invalidate(buf, nbytes);

    xfer->src           = (uint64_t)(uintptr_t)(huart->base_address + UART_RBR);
    xfer->dst           = (uint64_t)(uintptr_t)buf;
    xfer->blk_size      = nbytes;
#endif
    xfer->src_burst_len = DMA_BURST_LEN_1;
    xfer->dst_burst_len = DMA_BURST_LEN_1;
    xfer->next_xfer_cfg = NULL;

    huart->rx_bytes_left = nbytes;

#ifdef AGILEX27
    if (dma_setup_transfer(huart->h_dma_rx, xfer, 1U,
            DMA_XFER_WIDTH4, DMA_XFER_WIDTH4) != 0)
#else
    if (dma_setup_transfer(huart->h_dma_rx, xfer, 1U,
            DMA_XFER_WIDTH1, DMA_XFER_WIDTH1) != 0)
#endif
    {
        return -EIO;
    }

    if (dma_start_transfer(huart->h_dma_rx) != 0)
    {
        return -EIO;
    }

    return 0;
}
