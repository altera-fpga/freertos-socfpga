/*
 * SPDX-FileCopyrightText: Copyright (C) 2025 Altera Corporation
 *
 * SPDX-License-Identifier: MIT-0
 *
 * sample implementation for iossm
 */
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <errno.h>
#include "FreeRTOS.h"
#include "task.h"
#include "socfpga_iossm.h"
#include "iossm_sample.h"
#include "osal_log.h"

/**
 * @defgroup iossm_sample IOSSM
 * @ingroup samples
 * Sample Application for IOSSM
 * @details
 * @section iossm_desc Description
 * The Sample application demonstrates the use of the IOSSM driver.
 * It performs the following operations:
 * - Initializes the IOSSM module.
 * - Reports ECC enable and post-boot calibration state.
 * - Injects single-bit and double-bit ECC errors to simulate fault conditions.
 * - Demonstrates the handling and reporting of ECC error events.
 *
 * This sample can be used as a reference for understanding how to:
 * - Simulate ECC error scenarios for testing and validation.
 * - Integrate IOSSM callbacks for error reporting in embedded systems.
 * @section iossm_pre Prerequisites
 * - Requires IOSSM enabled jic image
 *
 * @section iossm_how_to How to Run
 * 1. Follow the common README for build and flashing instructions.
 * 2. Ensure IOSSM is enabled in the ATF
 * 3. Run the sample binary
 *
 * @section iossm_result Expected Results
 * - After ATF reports calibration success, the sample prints calibration state
 *   success and ECC enabled.
 * - Double-bit injection raises the IO96B interrupt; the driver logs DBE and
 *   dbe count increases.
 * - Single-bit injection completes with a correctable mailbox ack; sbe count may
 *   stay zero because injection does not always add a queue entry on this board.
 */

static iossm_context_t *handle;

void error_handler(void);

static void print_calibration_state(iossm_cal_state_t state)
{
    switch (state)
    {
    case IOSSM_CAL_STATE_SUCCESS:
        PRINT("Calibration state: success");
        break;
    case IOSSM_CAL_STATE_FAIL:
        PRINT("Calibration state: fail");
        break;
    case IOSSM_CAL_STATE_BUSY:
        PRINT("Calibration state: busy");
        break;
    default:
        PRINT("Calibration state: unknown");
        break;
    }
}

void iossm_task(void)
{
    int ret;
    uint32_t resp_state;
    int32_t ecc_status;
    int32_t ecc_enabled;
    iossm_cal_state_t cal_state;

    PRINT("The IOSSM sample application for error injection starts");
    handle = iossm_open(IOSSM_INSTANCE_0);
    if (handle == NULL)
    {
        ERROR("Failed to open iossm instande");
        ERROR("Exiting from iossm sample");
        return;
    }

    ret = iossm_get_calibration_state(handle, &cal_state);
    if (ret < 0)
    {
        ERROR("Unable to read calibration state %d", ret);
        return;
    }
    print_calibration_state(cal_state);
    if (cal_state != IOSSM_CAL_STATE_SUCCESS)
    {
        ERROR("Unexpected calibration state after boot");
        return;
    }

    ecc_enabled = iossm_is_ecc_enabled(handle);
    if (ecc_enabled < 0)
    {
        ERROR("Unable to read ECC enable status %d", ecc_enabled);
        return;
    }
    PRINT("ECC enabled: %d", ecc_enabled);
    if (ecc_enabled == 0)
    {
        ERROR("ECC is disabled; error injection sample cannot run");
        return;
    }

    ecc_status = iossm_read_ecc_status(handle);
    PRINT("Reading number of errors (%d)", ecc_status);

    ret = iossm_clear_ecc_buffer(handle);
    if (ret < 0)
    {
        ERROR("Unable to clear ecc buffer");
        ERROR("Exiting from iossm sample %d", ret);
        return;
    }

    ecc_status = iossm_read_ecc_status(handle);
    if (ecc_status < 0)
    {
        ERROR("Unable to read ecc status");
        ERROR("Exiting from iossm sample %d", ret);
        return;
    }
    PRINT("Clearing errors (%d)", ecc_status);

    iossm_set_callback(handle, error_handler);

    /* Inject double bit error*/

    resp_state = iossm_inject_dbit_err(handle);
    if (resp_state == 0)
    {
        PRINT("double bit error injected succesfully");
    }
    else
    {
        ERROR("double bit error injection failedn");
        return;
    }

    /* Allow the IO96B ECC interrupt to run before the mailbox ack clears it */
    vTaskDelay(pdMS_TO_TICKS(50U));

    resp_state = iossm_ack_int(handle, IOSSM_ECC_UNCRCT_EVENT_DET);
    if (resp_state == 0)
    {
        PRINT("uncorrectable interrupt acknowledged succesfully");
    }
    else
    {
        ERROR("failed to acknowledge uncorrectable interrupt");
        return;
    }

    /* Inject single bit error*/

    resp_state = iossm_inject_sbit_err(handle);
    if (resp_state == 0)
    {
        PRINT("single bit error injected succesfully");
    }
    else
    {
        ERROR("single bit error injection failed");
        return;
    }

    resp_state = iossm_ack_int(handle, IOSSM_ECC_CRCT_EVENT_DET);
    if (resp_state == 0)
    {
        PRINT("correctable interrupt acknowledged succesfully");
    }
    else
    {
        ERROR("failed to acknowledge correctable interrupt");
        return;
    }

    PRINT("Error counts: sbe %d dbe %d", iossm_get_sbe_error_count(handle),
            iossm_get_dbe_error_count(handle));
    PRINT("The IOSSM sample application for error injection completed");

    vTaskDelete(NULL);
}

/*
    Function: error_handler

    Calls <iossm_read_ecc_status>.
*/
void error_handler(void)
{
    uint32_t ecc_status;

    ecc_status = iossm_read_ecc_status(handle);
    PRINT("iossm error interrupt triggered (%d)\r\n", ecc_status);
}
