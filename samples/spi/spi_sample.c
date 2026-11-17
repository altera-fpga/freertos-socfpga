/*
 * SPDX-FileCopyrightText: Copyright (C) 2025-2026 Altera Corporation
 *
 * SPDX-License-Identifier: MIT-0
 *
 * Sample application for SPI
 */

/*
    File: SPI Sample

    Sample Application for SPI
*/

#include <string.h>
#include <stdio.h>
#include <errno.h>
#include "FreeRTOS.h"
#include "FreeRTOSConfig.h"
#include "task.h"
#ifdef AGILEX27
#include "socfpga_console.h"
#endif
#include "socfpga_spi.h"
#include "osal.h"
#include "osal_log.h"

#ifdef AGILEX27
/**
 * @defgroup spi_sample SPI
 * @ingroup samples
 *
 * Sample Application for SPI
 *
 * @details
 * @section spi_desc Description
 * This is a sample application to demonstrate the usage of SPI driver.
 * It erases, programs, and reads a SPI NOR flash sector.
 *
 * @section spi_pre Prerequisites
 * - A SPI NOR flash model must be connected to the SPI bus.
 *
 * @section spi_param Configurable Parameters
 * - SPI instance can be configured in @c SPI_INSTANCE macro.
 * - The memory address to write and read back can be configured in
 *   @c FLASH_ADDR macro.
 * - The number of bytes to transfer can be configured in @c XFER_SIZE
 *   macro.
 * - Slave select can be configured in @c SLAVE_SELECT_NUM macro.
 * @note Ensure the instance and slave select are valid.
 * Flash commands and geometry must match the connected NOR flash model.
 *
 * @section spi_how_to How to Run
 * 1. Follow the common README instructions to build and flash the application.
 * 2. Run the application with the SPI NOR flash model connected.
 * 3. Observe the UART terminal for status messages.
 *
 * @section spi_result Expected Results
 * - The application erases the containing flash sector, programs data, and
 *   reads it back.
 * - The read and written data are compared, and a success message is printed
 *   on match.
 */

/**
 * SPI NOR flash commands
 */
#define FLASH_READ             0x03U
#define FLASH_PAGE_PROGRAM     0x02U
#define FLASH_SECTOR_ERASE     0xD8U
#define FLASH_WRITE_ENABLE     0x06U
#define FLASH_READ_STATUS      0x05U
#define FLASH_WIP_MASK         0x01U
#define FLASH_WIP_TIMEOUT_MS   10000U
#define FLASH_WIP_POLL_MS      5U

/**
 * Configurable parameters for NOR flash data transfer.
 * The model uses 64 KiB sectors and 256-byte program pages.
 */
#define FLASH_ADDR             0x2780U
#define FLASH_SECTOR_SIZE      65536U
#define FLASH_PAGE_SIZE        256U
#define XFER_SIZE              64U

/**
 * Configurable parameters for SPI controller
 */
#define SPI_INSTANCE         0
#define SLAVE_SELECT_NUM     1
#define SPI_FREQ             500000U
spi_handle_t spi_handle;

static uint32_t min_size(uint32_t a, uint32_t b)
{
    return (a < b) ? a : b;
}

static void print_buf(const char *label, const uint8_t *buf, uint32_t len)
{
    uint32_t i;

    if (label != NULL)
    {
        PRINT("%s", label);
    }

    for (i = 0; i < len; i++)
    {
        printf(" 0x%02x ", buf[i]);
        if (((i + 1U) % 16U) == 0U)
        {
            printf("\r\n");
        }
    }
    printf("\r\n");
}

/**
 * @brief Send Write Enable command to NOR flash.
 *
 * Write enable command should be sent before any write operation.
 */
static int32_t flash_enable_write(void)
{
    uint8_t cmd = FLASH_WRITE_ENABLE;

    if (spi_xfer_sync(spi_handle, &cmd, NULL, 1) != 0)
    {
        return -EIO;
    }

    return 0;
}

/**
 * @brief Read NOR flash status register.
 */
static int32_t flash_read_status(uint8_t *status)
{
    uint8_t cmd[2] = { FLASH_READ_STATUS, 0x00 };
    uint8_t rx[2] = { 0 };

    if (status == NULL)
    {
        return -EINVAL;
    }

    if (spi_xfer_sync(spi_handle, cmd, rx, 2) != 0)
    {
        return -EIO;
    }

    *status = rx[1];
    return 0;
}

/**
 * @brief Wait until the NOR flash is ready.
 */
static int32_t flash_wait_ready(void)
{
    uint8_t status = 0;
    uint32_t elapsed_ms;
    int32_t ret;

    for (elapsed_ms = 0; elapsed_ms < FLASH_WIP_TIMEOUT_MS;
            elapsed_ms += FLASH_WIP_POLL_MS)
    {
        ret = flash_read_status(&status);
        if (ret != 0)
        {
            return ret;
        }

        if ((status & FLASH_WIP_MASK) == 0U)
        {
            return 0;
        }

        osal_delay_ms(FLASH_WIP_POLL_MS);
    }

    return -ETIMEDOUT;
}

static int32_t flash_erase_sector(uint32_t mem_addr)
{
    uint32_t sector_addr = mem_addr & ~(FLASH_SECTOR_SIZE - 1U);
    uint8_t cmd[4];
    int32_t ret;

    ret = flash_enable_write();
    if (ret != 0)
    {
        return ret;
    }

    cmd[0] = FLASH_SECTOR_ERASE;
    cmd[1] = (sector_addr >> 16U) & 0xFFU;
    cmd[2] = (sector_addr >> 8U) & 0xFFU;
    cmd[3] = sector_addr & 0xFFU;

    if (spi_xfer_sync(spi_handle, cmd, NULL, sizeof(cmd)) != 0)
    {
        return -EIO;
    }

    return flash_wait_ready();
}

/**
 * @brief Program one NOR flash page.
 *
 * Only one page can be written at a time.
 * writing more than one page at a time will result in wrapping around
 * and overwriting the previous data.
 */
static int32_t flash_program_page(const uint8_t *buf, uint32_t size,
        uint32_t mem_addr)
{
    uint8_t cmd[FLASH_PAGE_SIZE + 4U] = { 0 };
    uint32_t i;
    int32_t ret;

    if ((size == 0U) || (size > FLASH_PAGE_SIZE) ||
            ((mem_addr & (FLASH_PAGE_SIZE - 1U)) + size > FLASH_PAGE_SIZE))
    {
        return -EINVAL;
    }

    ret = flash_enable_write();
    if (ret != 0)
    {
        return ret;
    }

    cmd[0] = FLASH_PAGE_PROGRAM;
    cmd[1] = (mem_addr >> 16U) & 0xFFU;
    cmd[2] = (mem_addr >> 8U) & 0xFFU;
    cmd[3] = mem_addr & 0xFFU;

    for (i = 0; i < size; i++)
    {
        cmd[i + 4U] = buf[i];
    }

    /* For write operations using transfer the rxbuf is NULL */
    if (spi_xfer_sync(spi_handle, cmd, NULL, (uint16_t)(size + 4U)) != 0)
    {
        return -EIO;
    }

    return flash_wait_ready();
}

static int32_t flash_write_buf(const uint8_t *buf, uint32_t size,
        uint32_t mem_addr)
{
    uint32_t offset = 0;
    int32_t ret;

    while (offset < size)
    {
        uint32_t page_remaining;
        uint32_t chunk;

        page_remaining = FLASH_PAGE_SIZE -
            ((mem_addr + offset) & (FLASH_PAGE_SIZE - 1U));
        chunk = min_size(page_remaining, size - offset);

        ret = flash_program_page(&buf[offset], chunk, mem_addr + offset);
        if (ret != 0)
        {
            return ret;
        }
        offset += chunk;
    }

    return 0;
}

/**
 * @brief Read data from NOR flash.
 *
 * The read command is followed by address and dummy bytes.
 * The first four bytes contain the command and address and should be
 * ignored; subsequent transmitted bytes provide dummy clocks.
 */
static int32_t flash_read_chunk(uint8_t *buf, uint32_t size,
        uint32_t mem_addr)
{
    uint8_t cmd[FLASH_PAGE_SIZE + 4U] = { 0 };
    uint8_t rx[FLASH_PAGE_SIZE + 4U] = { 0 };
    uint32_t i;

    if (size > FLASH_PAGE_SIZE)
    {
        return -EINVAL;
    }

    cmd[0] = FLASH_READ;
    cmd[1] = (mem_addr >> 16U) & 0xFFU;
    cmd[2] = (mem_addr >> 8U) & 0xFFU;
    cmd[3] = mem_addr & 0xFFU;

    for (i = 0; i < size; i++)
    {
        cmd[i + 4U] = 0xFFU;
    }

    /* For read operations using transfer the txbuf contains dummy data */
    if (spi_xfer_sync(spi_handle, cmd, rx, (uint16_t)(size + 4U)) != 0)
    {
        return -EIO;
    }

    memcpy(buf, &rx[4], size);
    return 0;
}

static int32_t flash_read_buf(uint8_t *buf, uint32_t size, uint32_t mem_addr)
{
    uint32_t offset = 0;
    int32_t ret;

    while (offset < size)
    {
        uint32_t page_remaining;
        uint32_t chunk;

        page_remaining = FLASH_PAGE_SIZE -
            ((mem_addr + offset) & (FLASH_PAGE_SIZE - 1U));
        chunk = min_size(page_remaining, size - offset);

        ret = flash_read_chunk(&buf[offset], chunk, mem_addr + offset);
        if (ret != 0)
        {
            return ret;
        }
        offset += chunk;
    }

    return 0;
}

void spi_task(void)
{
    uint8_t rd_buf[XFER_SIZE] = { 0 };
    uint8_t wr_buf[XFER_SIZE] = { 0 };

    int32_t retval = 0;
    spi_cfg_t config;
    int i;

    /*
     * SPI mode specifies the clock phase (CPH) and clock polarity (CPO)
     * Mode0: CPH toggles in the middle of first bit and CPO is inactive when
     *        high
     * Mode1: CPH toggles at the start of first bit and CPO is inactive when
     *        high
     * Mode2: CPH toggles in the middle of first bit and CPO is inactive when
     *        low
     * Mode3: CPH toggles at the start of first bit and CPO is inactive when
     *        low
        * The mode should match the SPI flash model's supported mode.
        * The Simics flash model is configured for Mode 3.
     */
    config.mode = SPI_MODE3;
    config.clk = SPI_FREQ;

    PRINT("Sample application to erase, program, and read NOR flash using SPI");
    PRINT("Configuring SPI Master...");

    spi_handle = spi_open(SPI_INSTANCE);
    if (spi_handle == NULL)
    {
        ERROR("SPI instance cannot be open");
        return;
    }

    retval = spi_ioctl(spi_handle, SPI_SET_CONFIG, &config);
    if (retval != 0)
    {
        ERROR("Failed. Exiting the sample application");
        return;
    }
    PRINT("Done");

    spi_select_slave(spi_handle, SLAVE_SELECT_NUM);

    for (i = 0; i < (int)XFER_SIZE; i++)
    {
        wr_buf[i] = (uint8_t)(i & 0xFF);
    }

    print_buf("Write Data", wr_buf, XFER_SIZE);

    PRINT("Erasing 64 KiB flash sector containing address 0x%x...", FLASH_ADDR);
    retval = flash_erase_sector(FLASH_ADDR);
    if (retval != 0)
    {
        ERROR("Flash sector erase failed");
        return;
    }
    PRINT("Done");

    PRINT("Programming %d bytes at flash address 0x%x...", XFER_SIZE,
            FLASH_ADDR);
    retval = flash_write_buf(wr_buf, XFER_SIZE, FLASH_ADDR);
    if (retval != 0)
    {
        ERROR("Failed");
        return;
    }
    PRINT("Done");

    PRINT("Reading back %d bytes from flash address 0x%x...", XFER_SIZE,
            FLASH_ADDR);
    retval = flash_read_buf(rd_buf, XFER_SIZE, FLASH_ADDR);
    if (retval != 0)
    {
        ERROR("Failed");
        return;
    }
    PRINT("Done");

    print_buf("Read Data", rd_buf, XFER_SIZE);

    retval = memcmp(wr_buf, rd_buf, XFER_SIZE);
    if (retval != 0)
    {
        ERROR("Comparison failed");
        ERROR("Exiting the sample application");
        return;
    }

    PRINT("Closing SPI instance...");
    retval = spi_close(spi_handle);
    if (retval != 0)
    {
        ERROR("Failed");
        ERROR("Exiting the sample application");
        return;
    }
    PRINT("Done");

    PRINT("SPI sample application completed");
}
#else
/**
 * @defgroup spi_sample SPI
 * @ingroup samples
 *
 * Sample Application for SPI
 *
 * @details
 * @section spi_desc Description
 * This is a sample application to demonstrate the usage of SPI driver.
 * It writes data to an EEPROM using SPI and then reads it back.
 *
 * @section spi_pre Prerequisites
 * - A serial EEPROM with SPI interface must be connected to the SPI bus.
 *
 * @section spi_param Configurable Parameters
 * - SPI instance can be configured in @c SPI_INSTANCE macro.
 * - The memory address to write and read back can be configured in
 *   @c EEPROM_ADDR macro.
 * - The number of bytes to transfer can be configured in @c XFER_SIZE
 *   macro.
 * - Slave select can be configured in @c SLAVE_SELECT_NUM macro.
 * @note Ensure the instance and slave select are valid.
 * The EEPROM commands and address can vary depending on the EEPROM used.
 *
 * @section spi_how_to How to Run
 * 1. Follow the common README instructions to build and flash the application.
 * 2. Run the application on the board with the EEPROM connected.
 * 3. Observe the UART terminal for status messages.
 *
 * @section spi_result Expected Results
 * - The application sends the Write Enable and Write commands to store data in
 *   EEPROM.
 * - It then reads the data back using the Read command.
 * - The read and written data are compared, and a success message is printed
 *   on match.
 */

    Sample Application for SPI

    Description:

    This is a sample application to demonstrate the usage of SPI driver. It
    writes data to an EEPROM using SPI and then reads it back.

    Prerequisites:

    - A serial EEPROM with SPI interface must be connected to the SPI bus.

    Configurable Parameters:

    - SPI instance can be configured in SPI_INSTANCE macro.
    - The memory address to write and read back can be configured in
    EEPROM_ADDR macro.
    - The number of bytes to transfer can be configured in XFER_SIZE
    macro.
    - Slave select can be configured in SLAVE_SELECT_NUM macro.

    How to Run:

    1. Follow the common README instructions to build and flash the application.
    2. Run the application on the board with the EEPROM connected.
    3. Observe the UART terminal for status messages.

    Expected Results:

    - The application sends the Write Enable and Write commands to store data in
    EEPROM.
    - It then reads the data back using the Read command.
    - The read and written data are compared, and a success message is printed
    on match.

    Notes:

        Ensure the instance and slave select are valid.
        The EEPROM commands and address can vary depending on the EEPROM used.
*/

/*
    Constant: EEPROM_READ

    EEPROM commands
*/
#define EEPROM_READ          0x03
#define EEPROM_WRITE         0x02
#define EEPROM_WR_DISABLE    0x04
#define EEPROM_WR_ENABLE     0x06
#define EEPROM_RD_SR         0x05
#define EEPROM_WR_SR         0x01
#define EEPROM_WIP_MASK      0x01
#define EEPROM_WIP_TIMEOUT_MS 10

/*
    Constant: EEPROM_ADDR

    Configurable parameters for EEPROM data transfer The EEPROM page size is
    64 bytes. Valid address range is 0x00 to 0x3FFF.
*/
#define EEPROM_ADDR          0x2780
#define EEPROM_PAGE_SIZE     64U
#define XFER_SIZE            64U

/*
    Constant: SPI_INSTANCE

    Configurable parameters for SPI controller
*/
#define SPI_INSTANCE         0
#define SLAVE_SELECT_NUM     1
#define SPI_FREQ             500000U
spi_handle_t spi_handle;

/*
    Function: min_size
*/
static uint32_t min_size(uint32_t a, uint32_t b)
{
    return (a < b) ? a : b;
}

/*
    Function: print_buf
*/
static void print_buf(const char *label, const uint8_t *buf, uint32_t len)
{
    uint32_t i;

    if (label != NULL)
    {
        PRINT("%s", label);
    }

    for (i = 0; i < len; i++)
    {
        printf(" 0x%02x ", buf[i]);
        if (((i + 1U) % 16U) == 0U)
        {
            printf("\r\n");
        }
    }
    printf("\r\n");
}

/*
    Function: eeprom_enable_write

    Send Write Enable command to EEPROM

    Write enable command should be sent before any write operation.
*/

static int32_t eeprom_enable_write(void)
{
    uint8_t cmd = EEPROM_WR_ENABLE;

    if (spi_xfer_sync(spi_handle, &cmd, NULL, 1) != 0)
    {
        return -EIO;
    }

    return 0;
}

/*
    Function: eeprom_read_status

    Read EEPROM status register
*/

static int32_t eeprom_read_status(uint8_t *status)
{
    uint8_t cmd[2] = { EEPROM_RD_SR, 0x00 };
    uint8_t rx[2] = { 0 };

    if (status == NULL)
    {
        return -EINVAL;
    }

    if (spi_xfer_sync(spi_handle, cmd, rx, 2) != 0)
    {
        return -EIO;
    }

    *status = rx[1];
    return 0;
}

/*
    Function: eeprom_wait_ready

    Wait until EEPROM write cycle completes
*/

static int32_t eeprom_wait_ready(void)
{
    uint8_t status = 0;
    uint64_t delay_ticks = 5;
    uint32_t i;
    int32_t ret;

    for (i = 0; i < EEPROM_WIP_TIMEOUT_MS; i++)
    {
        ret = eeprom_read_status(&status);
        if (ret != 0)
        {
            return ret;
        }

        if ((status & EEPROM_WIP_MASK) == 0U)
        {
            return 0;
        }

        osal_delay_ms(delay_ticks);
    }

    return -ETIMEDOUT;
}

/*
    Function: eeprom_write_page

    Send write command followed by address and data to EEPROM

    Only one page can be written at a time. writing more than one page at a
    time will result in wrapping around and overwriting the previous data.
*/

static int32_t eeprom_write_page(const uint8_t *buf, uint32_t size,
        uint16_t mem_addr)
{
    uint8_t cmd[EEPROM_PAGE_SIZE + 3] = { 0 };
    uint32_t i;
    int32_t ret;

    if (size > EEPROM_PAGE_SIZE)
    {
        return -EINVAL;
    }

    ret = eeprom_enable_write();
    if (ret != 0)
    {
        return ret;
    }

    cmd[0] = EEPROM_WRITE;
    cmd[1] = (mem_addr >> 8) & 0xFF;
    cmd[2] = mem_addr & 0xFF;

    for (i = 0; i < size; i++)
    {
        cmd[i + 3] = buf[i];
    }

    /* For write operations using transfer the rxbuf is NULL */
    if (spi_xfer_sync(spi_handle, cmd, NULL, (uint16_t)(size + 3U)) != 0)
    {
        return -EIO;
    }

    return eeprom_wait_ready();
}

/*
    Function: eeprom_write_buf

    Calls <min_size> and <eeprom_write_page>.
*/
static int32_t eeprom_write_buf(const uint8_t *buf, uint32_t size,
        uint16_t mem_addr)
{
    uint32_t offset = 0;
    int32_t ret;

    while (offset < size)
    {
        uint32_t chunk;

        chunk = min_size(EEPROM_PAGE_SIZE, size - offset);

        ret = eeprom_write_page(&buf[offset], chunk,
                (uint16_t)(mem_addr + offset));
        if (ret != 0)
        {
            return ret;
        }
        offset += chunk;
    }

    return 0;
}

/*
    Function: eeprom_read_chunk

    Read data from EEPROM

    The read command is followed by address and dummy bytes. The number of
    dummy bytes is equal to the number of bytes to be read. The first three
    bytes of the read data will be dummy bytes and should be ignored.
*/

static int32_t eeprom_read_chunk(uint8_t *buf, uint32_t size,
        uint16_t mem_addr)
{
    uint8_t cmd[EEPROM_PAGE_SIZE + 3] = { 0 };
    uint8_t rx[EEPROM_PAGE_SIZE + 3] = { 0 };
    uint32_t i;

    if (size > EEPROM_PAGE_SIZE)
    {
        return -EINVAL;
    }

    cmd[0] = EEPROM_READ;
    cmd[1] = (mem_addr >> 8) & 0xFF;
    cmd[2] = mem_addr & 0xFF;

    for (i = 0; i < size; i++)
    {
        cmd[i + 3] = i + 0x0F;
    }

    /* For read operations using transfer the txbuf contains dummy data */
    if (spi_xfer_sync(spi_handle, cmd, rx, (uint16_t)(size + 3U)) != 0)
    {
        return -EIO;
    }

    memcpy(buf, &rx[3], size);
    return 0;
}

/*
    Function: eeprom_read_buf

    Calls <min_size> and <eeprom_read_chunk>.
*/
static int32_t eeprom_read_buf(uint8_t *buf, uint32_t size, uint16_t mem_addr)
{
    uint32_t offset = 0;
    int32_t ret;

    while (offset < size)
    {
        uint32_t chunk;

        chunk = min_size(EEPROM_PAGE_SIZE, size - offset);

        ret = eeprom_read_chunk(&buf[offset], chunk,
                (uint16_t)(mem_addr + offset));
        if (ret != 0)
        {
            return ret;
        }
        offset += chunk;
    }

    return 0;
}

/*
    Function: spi_task
*/
void spi_task(void)
{
    uint8_t rd_buf[XFER_SIZE] = { 0 };
    uint8_t wr_buf[XFER_SIZE] = { 0 };

    int32_t retval = 0;
    spi_cfg_t config;
    int i;

    /*
     * SPI mode specifies the clock phase (CPH) and clock polarity (CPO)
     * Mode0: CPH toggles in the middle of first bit and CPO is inactive when
     *        high
     * Mode1: CPH toggles at the start of first bit and CPO is inactive when
     *        high
     * Mode2: CPH toggles in the middle of first bit and CPO is inactive when
     *        low
     * Mode3: CPH toggles at the start of first bit and CPO is inactive when
     *        low
     * The mode should match the EEPROM's SPI mode.
     * The EEPROM used in this sample application supports Mode 3.
     */
    config.mode = SPI_MODE3;
    config.clk = SPI_FREQ;

    PRINT("Sample application to write and read EEPROM using SPI");
    PRINT("Configuring SPI Master...");
    spi_handle = spi_open(SPI_INSTANCE);
    if (spi_handle == NULL)
    {
        ERROR("SPI instance cannot be open");
        return;
    }

    retval = spi_ioctl(spi_handle, SPI_SET_CONFIG, &config);
    if (retval != 0)
    {
        ERROR("Failed. Exiting the sample application");
        return;
    }
    PRINT("Done");

    spi_select_slave(spi_handle, SLAVE_SELECT_NUM);

    for (i = 0; i < (int)XFER_SIZE; i++)
    {
        wr_buf[i] = (uint8_t)(i & 0xFF);
    }

    print_buf("Write Data", wr_buf, XFER_SIZE);

    PRINT("Writing %d bytes to EEPROM at address 0x%x...", XFER_SIZE,
            EEPROM_ADDR);
    retval = eeprom_write_buf(wr_buf, XFER_SIZE, EEPROM_ADDR);
    if (retval != 0)
    {
        ERROR("Failed");
        return;
    }
    PRINT("Done");

    PRINT("Reading back %d bytes from EEPROM at address 0x%x...", XFER_SIZE,
            EEPROM_ADDR);
    retval = eeprom_read_buf(rd_buf, XFER_SIZE, EEPROM_ADDR);
    if (retval != 0)
    {
        ERROR("Failed");
        return;
    }
    PRINT("Done");

    print_buf("Read Data", rd_buf, XFER_SIZE);

    retval = memcmp(wr_buf, rd_buf, XFER_SIZE);
    if (retval != 0)
    {
        ERROR("Comparison failed");
        ERROR("Exiting the sample application");
        return;
    }

    PRINT("Closing SPI instance...");
    retval = spi_close(spi_handle);
    if (retval != 0)
    {
        ERROR("Failed");
        ERROR("Exiting the sample application");
        return;
    }
    PRINT("Done");

    PRINT("SPI sample application completed");
}
#endif
