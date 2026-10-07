/*
 * SPDX-FileCopyrightText: Copyright (C) 2025 Altera Corporation
 *
 * SPDX-License-Identifier: MIT-0
 *
 * Sample application for I3c
 */

/**
 * @file i3c_sample.c
 * @brief Sample Application for I3C
 */

#include <stdbool.h>
#include <string.h>
#include <socfpga_i3c.h>
#include "osal_log.h"

/**
 * @defgroup i3c_sample I3C
 * @ingroup samples
 *
 * Sample Application for I3C
 *
 * @details
 * @section i3c_desc Description
 * This sample writes and reads a legacy I2C EEPROM through the I3C controller.
 *
 * @section i3c_pre Prerequisites
 * - A serial EEPROM with an I2C interface shall be connected to the I3C bus.
 * - The slave address shall match @c EEPROM_ADDRESS.
 *
 * @section i3c_param Configurable Parameters
 * - The EEPROM slave address is @c EEPROM_ADDRESS.
 * - The memory address to write and read back is @c EEPROM_START_ADDR.
 * - The number of bytes to transfer is @c NUM_TEST_BYTES.
 *
 * @section i3c_how_to How to Run
 * 1. Follow the common README instructions to build and flash the application.
 * 2. Run the application on the board with the EEPROM connected.
 * 3. Observe the UART terminal for status messages.
 *
 * @section i3c_result Expected Results
 * - The write and read data to EEPROM are verified, and a success message is printed.
 */

#define I3C_INSTANCE         1
#define NUM_TEST_BYTES       32

/* EEPROM I2C Slave address */
#define EEPROM_ADDRESS       0x54
#define EEPROM_START_ADDR    0x00

/* EEPROM write buffer*/
uint8_t wr_buf[NUM_TEST_BYTES + 5];

/* EEPROM read buffer*/
uint8_t rd_buf[NUM_TEST_BYTES + 5];

static i3c_handle_t g_i3c_handle;

/* Legacy I2C EEPROM. The PID is zero and the static address is the slave address. */
static struct i3c_device connected_devices[] =
{
    {
        .static_address = EEPROM_ADDRESS,
        .device_id = 0x0,
        .preferred_dynamic_address = 0
    },
};

/*
 * @brief Fill the buffer with a sequential pattern starting at start_num
 */
static void fill_buffer(uint8_t *buf, uint32_t nbytes, uint8_t start_num)
{
    uint32_t i;
    for (i = 0; i < nbytes; i++)
    {
        *(buf + i) = start_num++;
    }
}

/*
 * @brief Verify buffer for the expected pattern
 */
static int verify_buffer(uint8_t *buf, uint32_t nbytes, uint8_t start_num)
{
    int ret = 0;
    uint32_t i;
    for (i = 0; i < nbytes; i++, start_num++)
    {
        if ((*(buf + i)) != start_num)
        {
            ERROR("mismatch at index %d: expected 0x%2.2X got 0x%2.2X", i,
                    start_num, (*(buf + i)));
            ret = -1;
            break;
        }
    }
    return ret;
}

/*
 * @brief Read from legacy I2C EEPROM.
 *
 *    For EEPROM read two transfer requests are to be sent. The first request is
 *    to write the desired offset. The second is the read transfer request.
 *    The first transfer request is a write operation which is indicated to the
 *    driver by setting 'read' flag of the request as false. The second transfer
 *    request is a read operation which is indicated to the driver by setting the
 *    'read' flag as true To indicate that this is a legacy I2C device the
 *    'is_i2c' flag is set.
 */
int eeprom_i3c_i2c_read(uint8_t reg_address, uint8_t *data, uint32_t num_bytes)
{

    int retval = 0;
    struct i3c_xfer_request xfer_request[2];
    uint8_t xfer_cmd[2];
    bool is_i2c = true;

    xfer_cmd[0] = (reg_address >> 8) & 0xFF;
    xfer_cmd[1] = reg_address & 0xFF;

    xfer_request[0].buffer = xfer_cmd;
    xfer_request[0].length = 2;
    xfer_request[0].read = false;

    memset(data, 0, num_bytes);
    xfer_request[1].buffer = data;
    xfer_request[1].length = num_bytes;
    xfer_request[1].read = true;

    /* The I2C transfer function */
    retval = i3c_transfer_sync(g_i3c_handle, EEPROM_ADDRESS, xfer_request, 2,
            is_i2c);

    return retval;
}

/*
 * @brief Write to legacy I2C EEPROM.
 *
 *    For EEPROM write one transfer request is sufficient. The first
 *    two bytes of the transfer is used to indicate the offset and the rest
 *    is the data. For write operation the 'read' flag of the transfer is
 *    set as false. To indicate that this is a legacy I2C device 'is_i2c'
 *    flag is set.
 */
int eeprom_i3c_i2c_write(uint8_t reg_address, uint8_t *data, uint8_t num_bytes)
{
    int32_t retval = 0;
    uint8_t xfer_data[num_bytes + 2], i;
    bool is_i2c = true;

    struct i3c_xfer_request xfer_request;

    xfer_data[0] = (reg_address >> 8) & 0xFF;
    xfer_data[1] = reg_address & 0xFF;

    for (i = 0; i < num_bytes; i++)
    {
        xfer_data[2 + i] = data[i];
    }
    xfer_request.buffer = xfer_data;
    xfer_request.length = num_bytes + 2;
    xfer_request.read = false;

    retval = i3c_transfer_sync(g_i3c_handle, EEPROM_ADDRESS, &xfer_request, 1,
            is_i2c);
    return retval;
}

void i3c_task(void)
{
    struct i3c_dev_list dev_list =
    {
        .num_devices = 1,
        .list = connected_devices,
    };
    int32_t retval;
    i3c_handle_t hi3c;

    PRINT("Starting I3C sample application.");

    hi3c = i3c_open(I3C_INSTANCE);
    if (hi3c == NULL)
    {
        ERROR("i3c instance not initialized");
        return;
    }
    g_i3c_handle = hi3c;

    PRINT("Attaching the EEPROM to the bus ...");
    retval = i3c_ioctl(hi3c, I3C_IOCTL_TARGET_ATTACH, &dev_list);
    if (retval != 0)
    {
        ERROR("I3C Target not attached");
        (void)i3c_close(hi3c);
        return;
    }
    PRINT("Done.");

    PRINT("Checking if I2C device is valid ...");
    retval = i3c_ioctl(hi3c, I2C_IOCTL_ADDRESS_VALID, &connected_devices[0]);
    if (retval != 0)
    {
        PRINT("Invalid I2C device address");
        (void)i3c_close(hi3c);
        return;
    }
    PRINT("Done.");

    fill_buffer(wr_buf, NUM_TEST_BYTES, 0x30);
    PRINT("Write data :");
    for (int i = 0; i < NUM_TEST_BYTES; i++)
    {
        PRINT("0x%02X", wr_buf[i]);
    }
    PRINT("Writing %d bytes to the offset 0x%x in EEPROM ...",
            NUM_TEST_BYTES, EEPROM_START_ADDR);
    retval = eeprom_i3c_i2c_write(EEPROM_START_ADDR, wr_buf, NUM_TEST_BYTES);
    if (retval != 0)
    {
        ERROR("Failed to write data to the EEPROM");
    }
    PRINT("Done.");

    PRINT("Reading %d bytes from the offset 0x%x in EEPROM ...",
            NUM_TEST_BYTES, EEPROM_START_ADDR);
    retval = eeprom_i3c_i2c_read(EEPROM_START_ADDR, rd_buf, NUM_TEST_BYTES);
    PRINT("Read data :");
    for (int i = 0; i < NUM_TEST_BYTES; i++)
    {
        PRINT("0x%02X", rd_buf[i]);
    }
    if (retval != 0)
    {
        PRINT("Failed to read  data from the EEPROM");
    }
    PRINT("Done.");
    retval = verify_buffer(rd_buf, NUM_TEST_BYTES, 0x30);
    if (retval == 0)
    {
        PRINT("EEPROM read and write successful");
    }
    else
    {
        PRINT("EEPROM read and write mismatch");
    }

    (void)i3c_close(hi3c);
    PRINT("I3C sample completed.");
}
