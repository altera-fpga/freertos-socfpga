/*
 * SPDX-FileCopyrightText: Copyright (C) 2025 Altera Corporation
 *
 * SPDX-License-Identifier: MIT-0
 *
 * HAL driver implementation for iossm
 */

/*
    File: IOSSM Driver Implementation

    HAL driver implementation for iossm.
*/

#include <stdio.h>
#include <errno.h>
#include <stdbool.h>
#include "socfpga_iossm.h"
#include "socfpga_iossm_ll.h"
#include "socfpga_interrupt.h"
#include "socfpga_cache.h"
#include "osal_log.h"
#include "osal.h"

#define CFG_USE_DUAL_INSTANCE   0
#define IOSSM_NUM_INSTANCE    2
#define IOSSM_DBE_NOTICE_MAX  32U

static void *error_inj_mem_sb = NULL;
static void *error_inj_mem_db = NULL;

static iossm_context_t iossm_var[IOSSM_NUM_INSTANCE];

static const socfpga_hpu_interrupt_t iossm_dbe_irq[IOSSM_NUM_INSTANCE] =
{
    IO96B0_DBE_IRQ,
    IO96B1DBE_IRQ
};

void iossm_irq_handler(void *pparam);

static void iossm_lock_error_queue(bool from_isr, UBaseType_t *saved_state)
{
    if (from_isr == true)
    {
        *saved_state = taskENTER_CRITICAL_FROM_ISR();
    }
    else
    {
        taskENTER_CRITICAL();
        *saved_state = 0U;
    }
}

static void iossm_unlock_error_queue(bool from_isr, UBaseType_t saved_state)
{
    if (from_isr == true)
    {
        taskEXIT_CRITICAL_FROM_ISR(saved_state);
    }
    else
    {
        taskEXIT_CRITICAL();
    }
}

typedef struct
{
    uint32_t err_type;
    uint32_t err_offset;
} iossm_dbe_notice_t;

/*
 * Double-bit errors claimed from task context. The interrupt handler
 * delivers each one, so the handler still runs once in interrupt context.
 */
static iossm_dbe_notice_t iossm_dbe_notice[IOSSM_NUM_INSTANCE][IOSSM_DBE_NOTICE_MAX];
static uint8_t iossm_dbe_notice_head[IOSSM_NUM_INSTANCE];
static uint8_t iossm_dbe_notice_tail[IOSSM_NUM_INSTANCE];
static uint8_t iossm_dbe_notice_count[IOSSM_NUM_INSTANCE];

static void iossm_dbe_notice_reset(uint32_t instance)
{
    iossm_dbe_notice_head[instance] = 0U;
    iossm_dbe_notice_tail[instance] = 0U;
    iossm_dbe_notice_count[instance] = 0U;
}

static bool iossm_dbe_notice_push(uint32_t instance, uint32_t err_type,
        uint32_t err_offset)
{
    uint8_t head;

    if (iossm_dbe_notice_count[instance] >= IOSSM_DBE_NOTICE_MAX)
    {
        return false;
    }

    head = iossm_dbe_notice_head[instance];
    iossm_dbe_notice[instance][head].err_type = err_type;
    iossm_dbe_notice[instance][head].err_offset = err_offset;
    head++;
    if (head >= IOSSM_DBE_NOTICE_MAX)
    {
        head = 0U;
    }
    iossm_dbe_notice_head[instance] = head;
    iossm_dbe_notice_count[instance]++;

    return true;
}

static bool iossm_dbe_notice_pop(uint32_t instance, uint32_t *err_type,
        uint32_t *err_offset)
{
    uint8_t tail;

    if (iossm_dbe_notice_count[instance] == 0U)
    {
        return false;
    }

    tail = iossm_dbe_notice_tail[instance];
    *err_type = iossm_dbe_notice[instance][tail].err_type;
    *err_offset = iossm_dbe_notice[instance][tail].err_offset;
    tail++;
    if (tail >= IOSSM_DBE_NOTICE_MAX)
    {
        tail = 0U;
    }
    iossm_dbe_notice_tail[instance] = tail;
    iossm_dbe_notice_count[instance]--;

    return true;
}

iossm_context_t *iossm_open(uint32_t instance)
{
    iossm_response_data_t resp_data;
    iossm_type_t iossm_desc;
    socfpga_interrupt_err_t int_ret;
    iossm_context_t *iossm_handle;
    UBaseType_t saved_state;


    if (instance >= IOSSM_NUM_INSTANCE)
    {
        ERROR("Invalid instance");
        return NULL;
    }

    iossm_handle = &iossm_var[instance];

    if (iossm_handle->iossm_instance_is_open == true)
    {
        ERROR("Instance opened previously");
        return NULL;
    }
    iossm_handle->iossm_base_addr = IOSSM0_BASE_ADDR + (instance *
            IOSSM_INSTANCE_OFFSET);
    int_ret = interrupt_register_isr(iossm_dbe_irq[instance], iossm_irq_handler,
            iossm_handle);
    if (int_ret != ERR_OK)
    {
        return NULL;
    }

    /*
     * Drop handlers left by a previous open before the line can run.
     * The GIC line stays disabled until the context and ECC mask are ready.
     */
    iossm_lock_error_queue(false, &saved_state);
    iossm_handle->iossm_cb_fun = NULL;
    iossm_handle->iossm_dbe_fun = NULL;
    iossm_dbe_notice_reset(instance);
    iossm_unlock_error_queue(false, saved_state);
    iossm_handle->iossm_instance_is_open = true;

    iossm_desc.base_addr = iossm_handle->iossm_base_addr;
    iossm_desc.ip_type = 0U;
    iossm_desc.instance_id = 0U;
    /*send command to get the interface id and ip_type*/
    resp_data = iossm_send_command(&iossm_desc, GET_SYS_INFO, NO_PARAM);

 #if CFG_USE_DUAL_INSTANCE
    if ((resp_data.resp0 & 0x1FFFFFFFU) != 1U)
    {
        if ((resp_data.resp1 & 0x1FFFFFFFU) == 1U)
        {
            iossm_handle->iossm_instance_id = resp_data.resp1 & 0xE1FFFFFFU;
            iossm_handle->iossm_ip_type = 1U;
        }

        else
        {
            /*No instance found*/
            iossm_handle->iossm_ip_type = 0U;
        }
    }
    else
    {
        iossm_handle->iossm_instance_id = resp_data.resp0 & 0xE1FFFFFFU;
        iossm_handle->iossm_ip_type = 1U;
    }
#else
    iossm_handle->iossm_instance_id = resp_data.resp0 & 0xE1FFFFFFU;
    iossm_handle->iossm_ip_type = 1U;
#endif

    if (iossm_is_ecc_enabled(iossm_handle) == 0)
    {
        ERROR("No ECC present or ECC disabled");
    }

    if (iossm_enable_ecc_interrupts(iossm_handle) != 0)
    {
        ERROR("Failed to enable ECC interrupt notifications");
        iossm_handle->iossm_instance_is_open = false;
        return NULL;
    }

    int_ret = interrupt_spi_enable(iossm_dbe_irq[instance], SPI_INTERRUPT_TYPE_EDGE,
            SPI_INTERRUPT_MODE_TARGET, GIC_INTERRUPT_PRIORITY_IOSSM);
    if (int_ret != ERR_OK)
    {
        (void)interrupt_spi_disable(iossm_dbe_irq[instance]);
        iossm_handle->iossm_instance_is_open = false;
        return NULL;
    }

    return iossm_handle;
}

int32_t iossm_is_ecc_enabled(const iossm_context_t *xhandle)
{
    uint32_t ecc_status;

    if (xhandle == NULL)
    {
        ERROR("Invalid handle");
        return -EINVAL;
    }

    if (xhandle->iossm_instance_is_open == false)
    {
        ERROR("Instance is not opened");
        return -EIO;
    }

    ecc_status = iossm_read_register(xhandle->iossm_base_addr, IOSSM_ECC_ENABLE_INFO);
    ecc_status = ecc_status & IOSSM_ECC_ENABLE_MASK;

    return (ecc_status != 0U) ? 1 : 0;
}

int32_t iossm_get_calibration_state(const iossm_context_t *xhandle,
        iossm_cal_state_t *state)
{
    uint32_t status;

    if ((xhandle == NULL) || (state == NULL))
    {
        ERROR("Invalid handle");
        return -EINVAL;
    }

    if (xhandle->iossm_instance_is_open == false)
    {
        ERROR("Instance is not opened");
        return -EIO;
    }

    status = iossm_read_register(xhandle->iossm_base_addr,
            CALIBRATION_STAT_REG_OFFSET);

    if ((status & IOSSM_STATUS_CAL_BUSY) != 0U)
    {
        *state = IOSSM_CAL_STATE_BUSY;
    }
    else if ((status & IOSSM_STATUS_CAL_FAIL) != 0U)
    {
        *state = IOSSM_CAL_STATE_FAIL;
    }
    else if ((status & IOSSM_STATUS_CAL_SUCCESS) != 0U)
    {
        *state = IOSSM_CAL_STATE_SUCCESS;
    }
    else
    {
        *state = IOSSM_CAL_STATE_UNKNOWN;
    }

    return 0;
}

int32_t iossm_read_ecc_status(const iossm_context_t *xhandle)
{
    uint32_t status;

    if (xhandle == NULL)
    {
        ERROR("Invalid handle");
        return -EINVAL;
    }

    if (xhandle->iossm_instance_is_open == false)
    {
        ERROR("Instance is not opened");
        return -EIO;
    }

    status = iossm_read_register(xhandle->iossm_base_addr, IOSSM_ECC_ERROR_STATUS);
    status = status & IOSSM_ECC_COUNT_MASK;

    return (int32_t)status;
}

int32_t iossm_clear_ecc_buffer(iossm_context_t *xhandle)
{
    iossm_response_data_t resp_data;
    iossm_type_t iossm_desc;
    uint32_t status;
    UBaseType_t saved_state;

    if (xhandle == NULL)
    {
        ERROR("Invalid handle");
        return -EINVAL;
    }

    if (xhandle->iossm_instance_is_open == false)
    {
        ERROR("Instance is not opened");
        return -EIO;
    }

    iossm_desc.base_addr = xhandle->iossm_base_addr;
    iossm_desc.ip_type = xhandle->iossm_ip_type;
    iossm_desc.instance_id = xhandle->iossm_instance_id;
    /*send command to read the ecc status */
    resp_data = iossm_send_command(&iossm_desc, ECC_CLEAR_ERR, NO_PARAM);

    if ((resp_data.status & 1U) != 1U)
    {
        return -EIO;
    }

    /* The queue restarts at the first entry once it has been emptied */
    iossm_lock_error_queue(false, &saved_state);
    xhandle->iossm_reported_errs = 0U;
    iossm_unlock_error_queue(false, saved_state);

    status = ((resp_data.status >> 16U) & 0x7U);
    return status;
}

int32_t iossm_inject_sbit_err(const iossm_context_t *xhandle)
{
    iossm_response_data_t resp_data;
    iossm_type_t iossm_desc;

    if (xhandle == NULL)
    {
        ERROR("Invalid handle");
        return -EINVAL;
    }
    if (xhandle->iossm_instance_is_open == false)
    {
        ERROR("Instance is not opened");
        return -EIO;
    }

    if (error_inj_mem_sb == NULL)
    {
        error_inj_mem_sb = pvPortMallocCoherent(10);
        if (error_inj_mem_sb == NULL)
        {
            return -ENOMEM;
        }
    }

    iossm_desc.base_addr = xhandle->iossm_base_addr;
    iossm_desc.ip_type = xhandle->iossm_ip_type;
    iossm_desc.instance_id = xhandle->iossm_instance_id;
    /*send command to inject single bit error*/
    osal_enter_critical();
    resp_data = iossm_err_inject_command(&iossm_desc, error_inj_mem_sb, SING_BIT_ERR_PARAM);
    osal_exit_critical();

    cache_force_invalidate(error_inj_mem_sb, 8);

    if ((resp_data.status & 1U) != 1U)
    {
        return -EIO;
    }

    return 0;
}

int32_t iossm_inject_dbit_err(const iossm_context_t *xhandle)
{
    iossm_response_data_t resp_data;
    iossm_type_t iossm_desc;

    if (xhandle == NULL)
    {
        ERROR("Invalid handle");
        return -EINVAL;
    }
    if (xhandle->iossm_instance_is_open == false)
    {
        ERROR("Instance is not opened");
        return -EIO;
    }

    if (error_inj_mem_db == NULL)
    {
        error_inj_mem_db = pvPortMallocCoherent(10);
        if (error_inj_mem_db == NULL)
        {
            return -ENOMEM;
        }
    }

    iossm_desc.base_addr = xhandle->iossm_base_addr;
    iossm_desc.ip_type = xhandle->iossm_ip_type;
    iossm_desc.instance_id = xhandle->iossm_instance_id;
    /*send command to inject double bit error*/
    osal_enter_critical();
    resp_data = iossm_err_inject_command(&iossm_desc, error_inj_mem_db, DBL_BIT_ERR_PARAM);
    osal_exit_critical();

    cache_force_invalidate(error_inj_mem_db, 8);

    if ((resp_data.status & 1U) != 1U)
    {
        return -EIO;
    }

    return 0;
}

int32_t iossm_mask_int(const iossm_context_t *xhandle, uint32_t mask_bits)
{
    iossm_response_data_t resp_data;
    iossm_type_t iossm_desc;

    if (xhandle == NULL)
    {
        ERROR("Invalid handle");
        return -EINVAL;
    }

    if (xhandle->iossm_instance_is_open == false)
    {
        ERROR("Instance is not opened");
        return -EIO;
    }

    iossm_desc.base_addr = xhandle->iossm_base_addr;
    iossm_desc.ip_type = xhandle->iossm_ip_type;
    iossm_desc.instance_id = xhandle->iossm_instance_id;
    resp_data = iossm_send_command(&iossm_desc, ECC_INT_MASK, mask_bits);

    if ((resp_data.status & 1U) != 1U)
    {
        return -EIO;
    }

    return 0;
}

int32_t iossm_enable_ecc_interrupts(const iossm_context_t *xhandle)
{
    return iossm_mask_int(xhandle, IOSSM_ECC_INT_MASK_NONE);
}

int32_t iossm_ack_int(const iossm_context_t *xhandle, uint32_t interrupts)
{
    iossm_response_data_t resp_data;
    iossm_type_t iossm_desc;

    if (xhandle == NULL)
    {
        ERROR("Invalid handle");
        return -EINVAL;
    }
    if (xhandle->iossm_instance_is_open == false)
    {
        ERROR("Instance is not opened");
        return -EIO;
    }

    iossm_desc.base_addr = xhandle->iossm_base_addr;
    iossm_desc.ip_type = xhandle->iossm_ip_type;
    iossm_desc.instance_id = xhandle->iossm_instance_id;
    /*send command to acknowledge the ecc interrupts*/
    resp_data = iossm_send_command(&iossm_desc, ECC_INT_ACK, interrupts);

    if ((resp_data.status & 1U) != 1U)
    {
        return -EIO;
    }

    return 0;
}

int32_t iossm_get_err_type(const iossm_context_t *xhandle, uint32_t index)
{
    uint32_t status;

    if (xhandle == NULL)
    {
        ERROR("Invalid handle");
        return -EINVAL;
    }

    if (xhandle->iossm_instance_is_open == false)
    {
        ERROR("Instance is not opened");
        return -EIO;
    }

    status = iossm_read_register(xhandle->iossm_base_addr, IOSSM_ECC_GET_ERR_TYPE(index));
    return (int32_t)IOSSM_ECC_ERR_TYP_FIELD(status);
}

int32_t iossm_get_err_addr_offset(const iossm_context_t *xhandle, uint32_t index)
{
    int32_t offset;

    if (xhandle == NULL)
    {
        ERROR("Invalid handle");
        return -EINVAL;
    }

    if (xhandle->iossm_instance_is_open == false)
    {
        ERROR("Instance is not opened");
        return -EIO;
    }

    offset =
            (int32_t)iossm_read_register(xhandle->iossm_base_addr, IOSSM_ECC_GET_ERR_OFFSET(index));

    return offset;
}

static bool iossm_err_type_is_dbe(uint32_t err_type)
{
    bool is_dbe;

    switch (err_type)
    {
        case IOSSM_ERR_TYPE_SINGLE_DBE:
        case IOSSM_ERR_TYPE_MULTI_DBE:
        case IOSSM_ERR_TYPE_WRITE_LINK_DBE:
        case IOSSM_ERR_TYPE_READ_LINK_DBE:
        case IOSSM_ERR_TYPE_READ_LINK_RMW_DBE:
            is_dbe = true;
            break;

        default:
            is_dbe = false;
            break;
    }

    return is_dbe;
}

/*
 * Claim one new queue entry. Hardware keeps an entry's offset until the
 * queue is cleared, so the cursor resumes past entries already claimed.
 * Caller holds the error-queue lock.
 */
static bool iossm_claim_next_error(iossm_context_t *iossm_handle,
        uint32_t *err_type, uint32_t *err_offset, bool *is_dbe,
        bool *queue_overflow)
{
    uint32_t ecc_error_status;
    uint32_t err_count;
    uint32_t index;

    ecc_error_status = iossm_read_register(iossm_handle->iossm_base_addr,
            IOSSM_ECC_ERROR_STATUS);

    if ((ecc_error_status & IOSSM_ECC_OVERFLOW_MASK) != 0U)
    {
        *queue_overflow = true;
    }

    err_count = ecc_error_status & IOSSM_ECC_COUNT_MASK;

    if (err_count < iossm_handle->iossm_reported_errs)
    {
        /* The queue shrank, so it was emptied outside of this driver */
        iossm_handle->iossm_reported_errs = 0U;
    }

    if (iossm_handle->iossm_reported_errs >= err_count)
    {
        return false;
    }

    index = iossm_handle->iossm_reported_errs;
    *err_type = IOSSM_ECC_ERR_TYP_FIELD(iossm_read_register(
            iossm_handle->iossm_base_addr, IOSSM_ECC_GET_ERR_TYPE(index)));
    *err_offset = iossm_read_register(iossm_handle->iossm_base_addr,
            IOSSM_ECC_GET_ERR_OFFSET(index));
    *is_dbe = iossm_err_type_is_dbe(*err_type);

    if (*is_dbe == true)
    {
        iossm_handle->iossm_dbe_count++;
    }
    else
    {
        iossm_handle->iossm_sbe_count++;
    }

    iossm_handle->iossm_reported_errs = index + 1U;

    return true;
}

static void iossm_decode_error_queue(iossm_context_t *iossm_handle,
        bool from_isr)
{
    bool queue_overflow;
    bool overflow_logged;
    bool claimed;
    bool is_dbe;
    bool notice_waiting;
    bool deferred;
    bool retry_pending;
    uint32_t instance;
    uint32_t err_type;
    uint32_t err_offset;
    uint32_t saved_reported;
    uint32_t saved_sbe;
    uint32_t saved_dbe;
    iossm_dbe_handler_t dbe_handler;
    iossm_cb_handler_t cb_handler;
    UBaseType_t saved_state;

    overflow_logged = false;
    is_dbe = false;
    deferred = false;
    retry_pending = false;
    err_type = 0U;
    err_offset = 0U;
    instance = (uint32_t)(iossm_handle - iossm_var);

    for (;;)
    {
        iossm_lock_error_queue(from_isr, &saved_state);

        notice_waiting = false;
        if (from_isr == true)
        {
            notice_waiting = iossm_dbe_notice_pop(instance, &err_type, &err_offset);
        }

        if (notice_waiting == true)
        {
            dbe_handler = iossm_handle->iossm_dbe_fun;
            iossm_unlock_error_queue(from_isr, saved_state);

            if (dbe_handler != NULL)
            {
                dbe_handler(err_type, err_offset);
            }
            continue;
        }

        queue_overflow = false;
        saved_reported = iossm_handle->iossm_reported_errs;
        saved_sbe = iossm_handle->iossm_sbe_count;
        saved_dbe = iossm_handle->iossm_dbe_count;
        claimed = iossm_claim_next_error(iossm_handle, &err_type, &err_offset,
                &is_dbe, &queue_overflow);

        if ((claimed == true) && (is_dbe == true) && (from_isr == false))
        {
            if (iossm_dbe_notice_push(instance, err_type, err_offset) == false)
            {
                iossm_handle->iossm_reported_errs = saved_reported;
                iossm_handle->iossm_sbe_count = saved_sbe;
                iossm_handle->iossm_dbe_count = saved_dbe;
                iossm_unlock_error_queue(false, saved_state);

                /*
                 * The notice queue is full. Wake the interrupt handler so it
                 * can deliver what is already queued, then claim this entry
                 * again. A second full queue means the handler has not run yet;
                 * leave the entry for that handler.
                 */
                if (retry_pending == true)
                {
                    break;
                }
                retry_pending = true;
                (void)interrupt_spi_set_pending(iossm_dbe_irq[instance]);
                continue;
            }
            deferred = true;
            retry_pending = false;
        }

        dbe_handler = iossm_handle->iossm_dbe_fun;
        iossm_unlock_error_queue(from_isr, saved_state);

        if ((queue_overflow == true) && (overflow_logged == false))
        {
            /* Entries were dropped, so the queue no longer lists every error */
            ERROR("ECC error queue overflowed");
            overflow_logged = true;
        }

        if (claimed == false)
        {
            break;
        }

        if (is_dbe == true)
        {
            ERROR("Double bit error detected: type %x offset %x", err_type,
                    err_offset);

            if ((from_isr == true) && (dbe_handler != NULL))
            {
                dbe_handler(err_type, err_offset);
            }
        }
        else
        {
            ERROR("Single bit error detected: type %x offset %x", err_type,
                    err_offset);
        }
    }

    if (from_isr == true)
    {
        iossm_lock_error_queue(true, &saved_state);
        cb_handler = iossm_handle->iossm_cb_fun;
        iossm_unlock_error_queue(true, saved_state);

        if (cb_handler != NULL)
        {
            cb_handler();
        }
    }
    else if (deferred == true)
    {
        iossm_lock_error_queue(false, &saved_state);
        notice_waiting = (iossm_dbe_notice_count[instance] != 0U);
        iossm_unlock_error_queue(false, saved_state);

        if (notice_waiting == true)
        {
            (void)interrupt_spi_set_pending(iossm_dbe_irq[instance]);
        }
    }
}

int32_t iossm_process_ecc_errors(iossm_context_t *xhandle)
{
    if (xhandle == NULL)
    {
        ERROR("Invalid handle");
        return -EINVAL;
    }

    if (xhandle->iossm_instance_is_open == false)
    {
        ERROR("Instance is not opened");
        return -EIO;
    }

    iossm_decode_error_queue(xhandle, false);

    return 0;
}

void iossm_irq_handler(void *pparam)
{
    iossm_context_t *iossm_handle = (iossm_context_t *)pparam;

    iossm_decode_error_queue(iossm_handle, true);
}

int32_t iossm_get_sbe_error_count(const iossm_context_t *xhandle)
{
    if (xhandle == NULL)
    {
        ERROR("Invalid handle");
        return -EINVAL;
    }

    if (xhandle->iossm_instance_is_open == false)
    {
        ERROR("Instance is not opened");
        return -EIO;
    }

    return (int32_t)xhandle->iossm_sbe_count;
}

int32_t iossm_get_dbe_error_count(const iossm_context_t *xhandle)
{
    if (xhandle == NULL)
    {
        ERROR("Invalid handle");
        return -EINVAL;
    }

    if (xhandle->iossm_instance_is_open == false)
    {
        ERROR("Instance is not opened");
        return -EIO;
    }

    return (int32_t)xhandle->iossm_dbe_count;
}

void iossm_set_callback(iossm_context_t *xhandle, iossm_cb_handler_t call_back_fun)
{
    UBaseType_t saved_state;

    iossm_lock_error_queue(false, &saved_state);
    xhandle->iossm_cb_fun = call_back_fun;
    iossm_unlock_error_queue(false, saved_state);
}

void iossm_set_dbe_handler(iossm_context_t *xhandle, iossm_dbe_handler_t dbe_handler)
{
    UBaseType_t saved_state;

    iossm_lock_error_queue(false, &saved_state);
    xhandle->iossm_dbe_fun = dbe_handler;
    iossm_unlock_error_queue(false, saved_state);
}

int32_t iossm_close(uint32_t instance)
{
    socfpga_interrupt_err_t int_ret;
    UBaseType_t saved_state;

    if (instance >= IOSSM_NUM_INSTANCE)
    {
        ERROR("Invalid instance");
        return -EINVAL;
    }
    if (iossm_var[instance].iossm_instance_is_open == false)
    {
        ERROR("Instance is not opened");
        return -EIO;
    }
    int_ret = interrupt_spi_disable(iossm_dbe_irq[instance]);
    if (int_ret != ERR_OK)
    {
        ERROR("Unable to disable interrupt");
        return -EIO;
    }
    iossm_lock_error_queue(false, &saved_state);
    iossm_var[instance].iossm_cb_fun = NULL;
    iossm_var[instance].iossm_dbe_fun = NULL;
    iossm_dbe_notice_reset(instance);
    iossm_var[instance].iossm_instance_is_open = false;
    iossm_unlock_error_queue(false, saved_state);
    return 0;
}
