#ifdef AGILEX72
/*
 * SPDX-FileCopyrightText: Copyright (C) 2025 Altera Corporation
 *
 * SPDX-License-Identifier: MIT-0
 *
 * Sample application for QSPI
 */

/**
 * @file qspi_sample.c
 * @brief Sample Application for QSPI
 */

#include "FreeRTOS.h"
#include "FreeRTOSConfig.h"
#include "task.h"
#include <stdio.h>
#include <string.h>
#include "socfpga_flash.h"
#include "socfpga_qspi_ll.h"
#include "socfpga_cache.h"
#include "osal_log.h"

/**
 * @defgroup qspi_sample QSPI Flash
 * @ingroup samples
 *
 * Sample Application for QSPI Flash
 *
 * @details
 * @section qspi_desc Description
 * This is a sample application to demonstrate the usage of QSPI flash driver.
 * It writes data to flash using QSPI, reads it back and then verifies it.

 * This sample app was  tested with Micron MT25QU02GCBB Serial NOR Flash Memory.
 *
 * @section qspi_pre Prerequisites
 * - A QSPI flash device shall be present in the QSPI bus
 *
 * @section qspi_param Configurable Parameters
 * - The memory address to write and read back can be configured in @c START_ADDRESS macro.
 * - The number of bytes to transfer can be configured in @c TEST_DATA_SIZE macro.
 *
 * @section qspi_how_to How to Run
 * 1. Follow the common README instructions to build and flash the application.
 * 2. Run the application on the board.
 * 3. Observe the UART terminal for status messages.
 *
 * @section qspi_result Expected Results
 * - The read and written data are compared, and a success message is printed on match.
 */

/* The size of the data to be written and verified*/
#define TEST_DATA_SIZE    ((4 * 1024 * 1024))

/*The QSPI flash starting offset used in the sample*/
#define START_ADDRESS    0x05000000
#define FLASH_OK         0

/*Buffer to hold the write values*/
uint8_t w_buf[TEST_DATA_SIZE];

/*Buffer to hold the read values*/
uint8_t r_buf[TEST_DATA_SIZE];

/*
 * @brief Initialize test data
 */
void init_test_data() {
    for (int i = 0; i < TEST_DATA_SIZE; i++)
    {
        w_buf[i] = i % 256;
    }
}

int qspi_task(void) {
    PRINT("QSPI flash driver example.");
    PRINT("Estimated Time for Completion: 50 Seconds.");
    int status;
    flash_handle_t flash_handle;

    /*Populate the write data*/
    PRINT("Preparing 4 MiB test buffer...");
    init_test_data();
    PRINT("Writing test buffer back from cache...");
    cache_force_write_back((void *)w_buf, sizeof(w_buf));
    PRINT("Test buffer ready.");

    /*Initialise the flash driver*/
    PRINT("Opening flash controller...");
    flash_handle = flash_open(QSPI_DEV0);
    if (flash_handle == NULL)
    {
        ERROR("Flash initialization failed; stopping QSPI sample.");
        return -1;
    }

    PRINT("Erase in progess...");
    status = flash_erase_sectors(flash_handle, START_ADDRESS, TEST_DATA_SIZE);
    if (status < FLASH_OK)
    {
        ERROR("Erase failed with error code %d", status);
        return -1;
    }
    PRINT("Erased %d sectors from start address : 0x%x", status, START_ADDRESS);

    PRINT("Done.");

    PRINT("Writing 4MB of data to the offset  0x%x...", START_ADDRESS);
    status =
            flash_write_sync(flash_handle, START_ADDRESS, w_buf,
            TEST_DATA_SIZE);
    if (status != FLASH_OK)
    {
        ERROR("Write failed with error code %d\r\n", status);
        return -1;
    }
    PRINT("Done.");

    for (int i = 0; i < TEST_DATA_SIZE; i++)
    {
        r_buf[i] = 0x00;
    }
    cache_force_write_back((void *)r_buf, sizeof(r_buf));

    PRINT("Reading 4MB of data from the offset 0x%x...", START_ADDRESS);
    status =
            flash_read_sync(flash_handle, START_ADDRESS, r_buf, TEST_DATA_SIZE);
    if (status != FLASH_OK)
    {
        ERROR("Read failed with error code %d", status);
        return -1;
    }
    PRINT("Done.");

    PRINT("Validating read values...");
    if (memcmp(r_buf, w_buf, TEST_DATA_SIZE) == 0)
    {
        PRINT("Done.");
    }
    else
    {
        for (uint32_t offset = 0U; offset < TEST_DATA_SIZE; offset++)
        {
            if (r_buf[offset] != w_buf[offset])
            {
                ERROR("Data mismatch at flash offset 0x%x: expected 0x%02x, read 0x%02x",
                        (unsigned int)(START_ADDRESS + offset),
                        (unsigned int)w_buf[offset], (unsigned int)r_buf[offset]);
                uint32_t probe_offset = offset & ~15U;
                uint8_t probe[16] = { 0U };
                int probe_result = flash_read_sync(flash_handle,
                    START_ADDRESS + probe_offset, probe, sizeof(probe));
                uint8_t address_probe[16] = { 0U };
                int address_result = qspi_xspi_transfer(0x13U,
                    START_ADDRESS + probe_offset, 4U, 0U, address_probe,
                    sizeof(address_probe), true);
                uint8_t preceding_address_probe[16] = { 0U };
                int preceding_address_result = qspi_xspi_transfer(0x13U,
                    START_ADDRESS + probe_offset - 1U, 4U, 0U,
                    preceding_address_probe, sizeof(preceding_address_probe),
                    true);
                PRINT("Verification probe: short-read result %d", probe_result);
                PRINT("Four-byte READ probe: command result %d", address_result);
                PRINT("Four-byte READ at preceding address: result %d",
                        preceding_address_result);
                if (address_result == FLASH_OK)
                {
                    for (uint32_t index = 0U; index < sizeof(address_probe); index++)
                    {
                    PRINT("0x%x expected=%02x four-byte=%02x",
                        (unsigned int)(START_ADDRESS + probe_offset + index),
                        (unsigned int)w_buf[probe_offset + index],
                        (unsigned int)address_probe[index]);
                    }
                }
                if (preceding_address_result == FLASH_OK)
                {
                    for (uint32_t index = 0U;
                            index < sizeof(preceding_address_probe); index++)
                    {
                        PRINT("0x%x preceding-address read=%02x expected=%02x",
                                (unsigned int)(START_ADDRESS + probe_offset + index),
                                (unsigned int)preceding_address_probe[index],
                                (unsigned int)w_buf[probe_offset + index]);
                    }
                }
                for (uint32_t index = 0U; index < sizeof(probe); index++)
                {
                    if (probe_result == FLASH_OK)
                    {
                    PRINT("0x%x expected=%02x bulk=%02x short=%02x",
                        (unsigned int)(START_ADDRESS + probe_offset + index),
                        (unsigned int)w_buf[probe_offset + index],
                        (unsigned int)r_buf[probe_offset + index],
                        (unsigned int)probe[index]);
                    }
                    else
                    {
                    PRINT("0x%x expected=%02x bulk=%02x",
                        (unsigned int)(START_ADDRESS + probe_offset + index),
                        (unsigned int)w_buf[probe_offset + index],
                        (unsigned int)r_buf[probe_offset + index]);
                    }
                }
                break;
            }
        }
        status = -1;
    }
    flash_close(flash_handle);

    if (status == FLASH_OK)
    {
        PRINT("QSPI Flash driver example completed");
    }
    return status;
}
#else
/*
 * SPDX-FileCopyrightText: Copyright (C) 2025 Altera Corporation
 *
 * SPDX-License-Identifier: MIT-0
 *
 * Sample application for QSPI
 */

/**
 * @file qspi_sample.c
 * @brief Sample Application for QSPI
 */

#include "FreeRTOS.h"
#include "FreeRTOSConfig.h"
#include "task.h"
#include <stdio.h>
#include <string.h>
#include "socfpga_flash.h"
#include "socfpga_cache.h"
#include "osal_log.h"

/**
 * @defgroup qspi_sample QSPI Flash
 * @ingroup samples
 *
 * Sample Application for QSPI Flash
 *
 * @details
 * @section qspi_desc Description
 * This is a sample application to demonstrate the usage of QSPI flash driver.
 * It writes data to flash using QSPI, reads it back and then verifies it.

 * This sample app was  tested with Micron MT25QU02GCBB Serial NOR Flash Memory.
 *
 * @section qspi_pre Prerequisites
 * - A QSPI flash device shall be present in the QSPI bus
 *
 * @section qspi_param Configurable Parameters
 * - The memory address to write and read back can be configured in @c START_ADDRESS macro.
 * - The number of bytes to transfer can be configured in @c TEST_DATA_SIZE macro.
 *
 * @section qspi_how_to How to Run
 * 1. Follow the common README instructions to build and flash the application.
 * 2. Run the application on the board.
 * 3. Observe the UART terminal for status messages.
 *
 * @section qspi_result Expected Results
 * - The read and written data are compared, and a success message is printed on match.
 */

/* The size of the data to be written and verified*/
#define TEST_DATA_SIZE    ((4 * 1024 * 1024))

/*The QSPI flash starting offset used in the sample*/
#define START_ADDRESS    0x05000000
#define FLASH_OK         0

/*Buffer to hold the write values*/
uint8_t w_buf[TEST_DATA_SIZE];

/*Buffer to hold the read values*/
uint8_t r_buf[TEST_DATA_SIZE];

/*
 * @brief Initialize test data
 */
void init_test_data() {
    for (int i = 0; i < TEST_DATA_SIZE; i++)
    {
        w_buf[i] = i % 256;
    }
}

int qspi_task(void) {
    PRINT("QSPI flash driver example.");
    PRINT("Estimated Time for Completion: 50 Seconds.");
    int status;
    flash_handle_t flash_handle;

    /*Populate the write data*/
    init_test_data();
    cache_force_write_back((void *)w_buf, sizeof(w_buf));

    /*Initialise the flash driver*/
    flash_handle = flash_open(QSPI_DEV0);

    PRINT("Erase in progess...");
    status = flash_erase_sectors(flash_handle, START_ADDRESS, TEST_DATA_SIZE);
    if (status < FLASH_OK)
    {
        ERROR("Erase failed with error code %d", status);
        return -1;
    }
    PRINT("Erased %d sectors from start address : 0x%x", status, START_ADDRESS);

    PRINT("Done.");

    PRINT("Writing 4MB of data to the offset  0x%x...", START_ADDRESS);
    status =
            flash_write_sync(flash_handle, START_ADDRESS, w_buf,
            TEST_DATA_SIZE);
    if (status != FLASH_OK)
    {
        ERROR("Write failed with error code %d\r\n", status);
        return -1;
    }
    PRINT("Done.");

    for (int i = 0; i < TEST_DATA_SIZE; i++)
    {
        r_buf[i] = 0x00;
    }
    cache_force_write_back((void *)r_buf, sizeof(r_buf));

    PRINT("Reading 4MB of data from the offset 0x%x...", START_ADDRESS);
    status =
            flash_read_sync(flash_handle, START_ADDRESS, r_buf, TEST_DATA_SIZE);
    if (status != FLASH_OK)
    {
        ERROR("Read failed with error code %d", status);
        return -1;
    }
    PRINT("Done.");
    cache_force_invalidate((void *)r_buf, sizeof(r_buf));

    PRINT("Validating read values...");
    if (memcmp(r_buf, w_buf, TEST_DATA_SIZE) == 0)
    {
        PRINT("Done.");
    }
    else
    {
        ERROR("Data Mismatch.");
    }
    flash_close(flash_handle);

    PRINT("QSPI Flash driver example completed");

    return 0;
}
#endif
