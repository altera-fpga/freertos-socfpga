/*
 * SPDX-FileCopyrightText: Copyright (C) 2025 Altera Corporation
 *
 * SPDX-License-Identifier: MIT-0
 *
 * Sample application for I3c
 */

/*
    File: I3C Sample

    Sample Application for I3C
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
 * This is a sample application to demonstrate the usage of I3C driver.
 * On Agilex5 it uses two devices for the data transfer. The first is an I3C
 * temperature sensor. And the second is a legacy I2C EEPROM.
 * The sample uses LPS27HHW temperature sensor as the I3C slave. The application reads
 * temperature from the sensor for 10 iterations.
 * It performs writes and reads to the legacy I2C EEPROM device.
 * On Agilex27 only the legacy I2C EEPROM is exercised, because the Simics
 * model does not provide the temperature sensor.
 *
 * @section i3c_pre Prerequisites
 * - A serial EEPROM with I2C interface may be connected to the I3C bus.
 * - If the I2C device is connected, the slave address shall be updated in this file.
 * - On Agilex5, a LPS27HHW temperature sensor shall be connected to the I3C bus.
 *
 * @section i3c_param Configurable Parameters
 * - The connected_devices structure shall be initialized with the correct device properties
 * - The memory address to write and read back can be configured in @c EEPROM_START_ADDRESS macro.
 * - The number of bytes to transfer can be configured in @c NUM_TEST_BYTES macro.
 * - On Agilex5 the I2C test can be disabled or enabled with macro @c ENABLE_I2C_I3C_TEST .
 *
 * @section i3c_how_to How to Run
 * 1. Follow the common README instructions to build and flash the application.
 * 2. Run the application on the board with the EEPROM connected.
 * 3. Observe the UART terminal for status messages.
 *
 * @section i3c_result Expected Results
 * - The write and read data to EEPROM are verified, and a success message is printed.
 * - On Agilex5, temperature in degree Celsius from the LPS27HHW sensor is
 *   printed 10 times.
 */

#ifdef AGILEX27

#define I3C_INSTANCE         1
#define NUM_TEST_BYTES       32

/* EEPROM I2C Slave address */
#define EEPROM_ADDRESS       0x54
#define EEPROM_START_ADDR    0x00

#else

/* I2C test macro */
#define ENABLE_I2C_I3C_TEST    1
#define ENABLE_I3C_IBI_SAMPLE 0

#define I3C_INSTANCE      1
#define DEV_ADDRESS       0
#define NUM_TEST_BYTES    64

/* LPS27HHW register addresses */
#define WHOAMI    0x0F
#define IF_CTRL    0x0E

#define CTRL_1    0x10
#define CTRL_2    0x11
#define CTRL_3    0x12

#define TEMP_OUT_L    0x2B
#define TEMP_OUT_H    0x2C

#define STATUS    0x27

/* LPS27HHW Device ID */
#define LPS27HHW_DEV_ID      0xB3

#define IBI_PAYLOAD_MAX            32U

/* EEPROM I2C Slave address */
#define EEPROM_ADDRESS       0x54
#define EEPROM_START_ADDR    0x00

#endif /* AGILEX27 */

/* EEPROM write buffer*/
uint8_t wr_buf[NUM_TEST_BYTES + 5];

/* EEPROM read buffer*/
uint8_t rd_buf[NUM_TEST_BYTES + 5];

#if !defined(AGILEX27) && ENABLE_I3C_IBI_SAMPLE
static volatile bool ibi_pending;
static uint8_t ibi_payload[IBI_PAYLOAD_MAX];
static volatile uint8_t ibi_payload_len;
static volatile uint8_t ibi_status;
static volatile uint8_t ibi_id;
static osal_semaphore_def_t ibi_event_sem_mem;
static osal_semaphore_t ibi_event_sem;
#endif

static i3c_handle_t g_i3c_handle;

#ifdef AGILEX27

/* Legacy I2C EEPROM. The PID is zero and the static address is the slave address. */
static struct i3c_device connected_devices[] =
{
    {
        .static_address = EEPROM_ADDRESS,
        .device_id = 0x0,
        .preferred_dynamic_address = 0
    },
};

#else

/* Structure to describe the devices connected to the I3C bus. I3C controller supports both
 * I3C devices and legacy I2C devices. For I3C devices both the static address and
 * preferred dynamic address is set as zero and  device_id is set with the PID of the slave device.
 * For legacy I2C device the PID is set a zero and the static address field is set with the address
 * of the device.
 */
struct i3c_device connected_devices[] =
{
    {
        .static_address = EEPROM_ADDRESS,
        .device_id = 0x0,
        .preferred_dynamic_address = 0
    },
};

#endif /* AGILEX27 */

/*
    Function: fill_buffer

    Fill the buffer with a sequential pattern starting at start_num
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
    Function: verify_buffer

    Verify buffer for the expected pattern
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

#if !defined(AGILEX27) && ENABLE_I3C_IBI_SAMPLE
static void i3c_ibi_callback(uint8_t ibi_id_cb, uint8_t ibi_status_cb,
        const uint8_t *payload, uint8_t payload_len, void *param)
{
    (void)param;
    uint8_t copy_len = payload_len;
    if (copy_len > IBI_PAYLOAD_MAX)
    {
        copy_len = IBI_PAYLOAD_MAX;
    }

    for (uint8_t i = 0; i < copy_len; i++)
    {
        ibi_payload[i] = payload[i];
    }

    ibi_payload_len = copy_len;
    ibi_status = ibi_status_cb;
    ibi_id = ibi_id_cb;
    ibi_pending = true;
    (void)osal_semaphore_post(ibi_event_sem);
}
#endif

/*
    Function: eeprom_i3c_i2c_read

    Read from legacy I2C EEPROM.

    For EEPROM read two transfer requests are to be sent. The first request is
    to write the desired offset. The second is the read transfer request. The
    first transfer request is a write operation which is indicated to the
    driver by setting 'read' flag of the request as false. The second transfer
    request is a read operation which is indicated to the driver by setting
    the 'read' flag as true To indicate that this is a legacy I2C device the
    'is_i2c' flag is set.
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
    Function: eeprom_i3c_i2c_write

    Write to legacy I2C EEPROM.

    For EEPROM write one transfer request is sufficient. The first two bytes
    of the transfer is used to indicate the offset and the rest is the data.
    For write operation the 'read' flag of the transfer is set as false. To
    indicate that this is a legacy I2C device 'is_i2c' flag is set.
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

#ifndef AGILEX27

/*
    Function: lps27hhw_read_register

    Read lps27hhw device register.

    The lps27hhw sensor is an I3C slave. The I3C controller communicates with
    the sensor using the dynamic address allocated to the device by the I3C
    controller. The read operation is carried out using two transfer requests.
    The first one is a write request to send the register address. The second
    request is a read transaction to get the register value. To indicate that
    the device is not a legacy I2C device the 'is_i2c' flag is set as false.
*/
int lps27hhw_read_register(uint8_t reg_address, uint8_t *data,
        uint8_t num_bytes)
{
    int32_t retval = 0;
    struct i3c_xfer_request xfer_request[2];
    bool is_i2c = false;

    xfer_request[0].buffer = &reg_address;
    xfer_request[0].length = sizeof(reg_address);
    xfer_request[0].read = 0;

    memset(data, 0, num_bytes);
    xfer_request[1].buffer = data;
    xfer_request[1].length = num_bytes;
    xfer_request[1].read = 1;

    retval = i3c_transfer_sync(g_i3c_handle,
            connected_devices[0].dynamic_address,
            xfer_request, 2, is_i2c);

    return retval;
}

/*
    Function: lps27hhw_write_register

    Write to lps27hhw device.

    The lps27hhw sensor is an I3C slave. The I3C controller communicates with
    the sensor using the dynamic address allocated to the device by the I3C
    controller. The write operation is carried out using one write transfer
    request. This is a write request with register address and write data. To
    indicate that the device is not a legacy I2C device the 'is_i2c' flag is
    to be set as false.
*/
int lps27hhw_write_register(uint8_t reg_address, uint8_t *data,
        uint8_t num_bytes)
{
    int32_t retval = 0;
    uint8_t xfer_data[10], i;
    bool is_i2c = false;

    struct i3c_xfer_request xfer_request;

    xfer_data[0] = reg_address;
    for (i = 0; i < num_bytes; i++)
    {
        xfer_data[1 + i] = data[i];
    }

    xfer_request.buffer = xfer_data;
    xfer_request.length = num_bytes + 1; /* for register address */
    xfer_request.read = 0; /* write request */

    retval = i3c_transfer_sync(g_i3c_handle,
            connected_devices[0].dynamic_address,
            &xfer_request, 1, is_i2c);

    return retval;
}

#endif /* !AGILEX27 */

#ifdef AGILEX27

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

#else /* !AGILEX27 */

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

#endif /* AGILEX27 */
