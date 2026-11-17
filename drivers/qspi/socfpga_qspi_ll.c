/*
 * SPDX-FileCopyrightText: Copyright (C) 2025 Altera Corporation
 *
 * SPDX-License-Identifier: MIT-0
 *
 * Low level driver implementation for QSPI
 */

#include <string.h>
#include <FreeRTOSConfig.h>

#include "socfpga_defines.h"
#include "socfpga_qspi_reg.h"
#include "socfpga_qspi_ll.h"

#ifdef AGILEX27
#include "FreeRTOS.h"
#include "socfpga_interrupt.h"
#include "socfpga_interrupt_priority.h"
#include "osal_log.h"

#define XSPI_CMD_REG0                 0x0000U
#define XSPI_CMD_STATUS               0x0044U
#define XSPI_CTRL_STATUS_OFFSET       0x0100U
#define XSPI_INTR_STATUS              0x0110U
#define XSPI_INTR_ENABLE              0x0114U
#define XSPI_CTRL_CONFIG              0x0230U
#define XSPI_SDMA_SIZE                0x0240U
#define XSPI_SDMA_TRD_INFO            0x0244U
#define XSPI_CTRL_VERSION             0x0F00U

#define XSPI_CTRL_BUSY                (1U << 7U)
#define XSPI_INTR_STIG_DONE            (1U << 23U)
#define XSPI_INTR_SDMA_ERROR           (1U << 22U)
#define XSPI_INTR_SDMA_TRIGGER         (1U << 21U)
#define XSPI_INTR_GLOBAL_ENABLE        (1U << 31U)
#define XSPI_INTR_POLL_EVENTS          (XSPI_INTR_STIG_DONE | \
        XSPI_INTR_SDMA_ERROR | XSPI_INTR_SDMA_TRIGGER)
#define XSPI_SDMA_DIR_WRITE            (1U << 8U)
#define XSPI_CMD_STATUS_COMPLETED      (1U << 15U)
#define XSPI_CMD_STATUS_FAILED         (1U << 14U)
#define XSPI_CMD_STIG_DONE_FLAG        (1U << 0U)
#define XSPI_CMD_INSTR_TYPE_DATA       1U
#define XSPI_CMD_INSTR_TYPE_DATA_SEQ   127U
#define XSPI_CTRL_WORK_MODE_MASK       (3U << 5U)
#define XSPI_CTRL_WORK_MODE_STIG       (1U << 5U)
#define XSPI_MAGIC_NUMBER              0x6522U
#define XSPI_TRANSFER_TIMEOUT_MS       5000U

#define XSPI_P1_R3_CMD_EXT_POS         8U
#define XSPI_P1_R3_CMD_POS             16U
#define XSPI_P1_R3_MODE_BYTE           (1U << 24U)
#define XSPI_P1_R3_ADDR_BYTES_POS      28U
#define XSPI_P1_R4_ADDR_IOS_POS        0U
#define XSPI_P1_R4_OPCODE_EXT_EN       (1U << 4U)
#define XSPI_P1_R4_CMD_IOS_POS         8U
#define XSPI_DSEQ_R3_DUMMY_POS         20U
#define XSPI_DSEQ_DUMMY_MAX            63U
#define XSPI_DSEQ_R4_DIR_WRITE         (1U << 4U)
#define XSPI_DSEQ_R4_DATA_IOS_POS      8U

static bool xspi_initialized;
static uint8_t xspi_cmd_ios = XSPI_IO_SINGLE;
static bool xspi_opcode_ext;
static osal_semaphore_t xspi_irq_semaphore;
static osal_semaphore_def_t xspi_irq_semaphore_mem;
static volatile uint32_t xspi_irq_events;
static volatile int32_t xspi_irq_error;
static uint8_t *xspi_irq_buffer;
static uint32_t xspi_irq_size;
static bool xspi_irq_read;

static uint32_t xspi_read(uint32_t offset)
{
    return RD_REG32(QSPI_CSR_BASE_ADDRESS + offset);
}

static void xspi_write(uint32_t offset, uint32_t value)
{
    WR_REG32(QSPI_CSR_BASE_ADDRESS + offset, value);
}

static int32_t xspi_wait_idle(void)
{
    for (uint32_t count = 0U; count < 1000000U; count++)
    {
        if ((xspi_read(XSPI_CTRL_STATUS_OFFSET) & XSPI_CTRL_BUSY) == 0U)
        {
            return 0;
        }
    }

    ERROR("XSPI controller idle timeout");
    return -1;
}

static int32_t xspi_wait_event(uint32_t event_mask)
{
    uint32_t timeout_count = XSPI_TRANSFER_TIMEOUT_MS;

    while (timeout_count-- > 0U)
    {
        if (xspi_irq_error != 0)
        {
            ERROR("XSPI SDMA transaction failed");
            return -1;
        }
        if ((xspi_irq_events & event_mask) == event_mask)
        {
            return 0;
        }
        (void)osal_semaphore_wait(xspi_irq_semaphore, 1U);
    }

    ERROR("XSPI event timeout, expected mask 0x%x", event_mask);
    ERROR("XSPI snapshot: intr=0x%x ctrl=0x%x cmd=0x%x config=0x%x",
            xspi_read(XSPI_INTR_STATUS), xspi_read(XSPI_CTRL_STATUS_OFFSET),
            xspi_read(XSPI_CMD_STATUS), xspi_read(XSPI_CTRL_CONFIG));
    ERROR("XSPI event enables=0x%x SDMA size=%u info=0x%x",
            xspi_read(XSPI_INTR_ENABLE), xspi_read(XSPI_SDMA_SIZE),
            xspi_read(XSPI_SDMA_TRD_INFO));
    return -1;
}

static int32_t xspi_check_command_status(void)
{
    uint32_t status = xspi_read(XSPI_CMD_STATUS);

    if (((status & XSPI_CMD_STATUS_COMPLETED) == 0U) ||
            ((status & XSPI_CMD_STATUS_FAILED) != 0U))
    {
        ERROR("XSPI command failed, status 0x%x", status);
        return -1;
    }
    return 0;
}

static void xspi_trigger_command(const uint32_t command[6])
{
    xspi_write(0x0014U, command[5]);
    xspi_write(0x0010U, command[4]);
    xspi_write(0x000CU, command[3]);
    xspi_write(0x0008U, command[2]);
    xspi_write(0x0004U, command[1]);
    xspi_write(XSPI_CMD_REG0, command[0]);
}

static void xspi_build_profile(uint32_t command[6], uint8_t opcode,
        uint32_t address, uint8_t address_bytes, bool mode_byte,
        bool has_data)
{
    uint64_t wide_address = address;

    memset(command, 0, sizeof(uint32_t) * 6U);
    command[0] = has_data ? 0U : XSPI_CMD_STIG_DONE_FLAG;
    command[1] = (has_data ? XSPI_CMD_INSTR_TYPE_DATA : 0U) |
            ((uint32_t)(wide_address & 0xFFU) << 24U);
    command[2] = (uint32_t)((wide_address >> 8U) & 0xFFU) |
            ((uint32_t)((wide_address >> 16U) & 0xFFU) << 8U) |
            ((uint32_t)((wide_address >> 24U) & 0xFFU) << 16U) |
            ((uint32_t)((wide_address >> 32U) & 0xFFU) << 24U);
    command[3] = (uint32_t)((wide_address >> 40U) & 0xFFU) |
            ((uint32_t)opcode << XSPI_P1_R3_CMD_POS) |
            (mode_byte ? XSPI_P1_R3_MODE_BYTE : 0U) |
            ((uint32_t)address_bytes << XSPI_P1_R3_ADDR_BYTES_POS);
    command[4] = ((uint32_t)xspi_cmd_ios << XSPI_P1_R4_ADDR_IOS_POS) |
            ((uint32_t)xspi_cmd_ios << XSPI_P1_R4_CMD_IOS_POS);
    if (xspi_opcode_ext)
    {
        /* Octal STR devices take the inverted opcode as the second byte */
        command[3] |= (uint32_t)(uint8_t)~opcode << XSPI_P1_R3_CMD_EXT_POS;
        command[4] |= XSPI_P1_R4_OPCODE_EXT_EN;
    }
}

void qspi_xspi_set_cmd_ios(uint8_t cmd_ios, bool opcode_ext)
{
    xspi_cmd_ios = cmd_ios;
    xspi_opcode_ext = opcode_ext;
}

static int32_t xspi_service_sdma(uint8_t *buffer, uint32_t size, bool read)
{
    uint32_t count;
    uint32_t transferred;
    uint32_t transfer_info;

    transferred = xspi_read(XSPI_SDMA_SIZE);
    transfer_info = xspi_read(XSPI_SDMA_TRD_INFO);
    if ((transferred != size) ||
            (((transfer_info & XSPI_SDMA_DIR_WRITE) != 0U) == read))
    {
        ERROR("XSPI SDMA mismatch: size %u/%u info 0x%x", transferred,
                size, transfer_info);
        return -1;
    }

    for (count = 0U; (count + sizeof(uint32_t)) <= size;
            count += sizeof(uint32_t))
    {
        if (read)
        {
            uint32_t value = RD_REG32(QSPI_DATA_BASE + count);
            (void)memcpy(&buffer[count], &value, sizeof(value));
        }
        else
        {
            uint32_t value;
            (void)memcpy(&value, &buffer[count], sizeof(value));
            WR_REG32(QSPI_DATA_BASE + count, value);
        }
    }

    for (; count < size; count++)
    {
        volatile uint8_t *aperture =
                (volatile uint8_t *)(uintptr_t)(QSPI_DATA_BASE + count);

        if (read)
        {
            buffer[count] = *aperture;
        }
        else
        {
            *aperture = buffer[count];
        }
    }

    return 0;
}

void qspi_xspi_isr(void *context)
{
    uint32_t status = xspi_read(XSPI_INTR_STATUS);
    uint32_t handled = status & XSPI_INTR_POLL_EVENTS;

    (void)context;
    if (handled == 0U)
    {
        return;
    }

    if ((handled & XSPI_INTR_SDMA_ERROR) != 0U)
    {
        xspi_irq_error = -1;
    }
    if ((handled & XSPI_INTR_SDMA_TRIGGER) != 0U)
    {
        if ((xspi_irq_buffer == NULL) ||
                (xspi_service_sdma(xspi_irq_buffer, xspi_irq_size,
                xspi_irq_read) != 0))
        {
            xspi_irq_error = -1;
        }
        else
        {
            xspi_irq_events |= XSPI_INTR_SDMA_TRIGGER;
        }
    }
    if ((handled & XSPI_INTR_STIG_DONE) != 0U)
    {
        xspi_irq_events |= XSPI_INTR_STIG_DONE;
    }

    xspi_write(XSPI_INTR_STATUS, handled);
    (void)osal_semaphore_post(xspi_irq_semaphore);
}

int32_t qspi_xspi_init(void)
{
    uint32_t version;
    uint32_t config;
    uint32_t event_enable;
    socfpga_interrupt_err_t interrupt_status;

    if (xspi_initialized)
    {
        return 0;
    }

    version = xspi_read(XSPI_CTRL_VERSION);
    if ((version >> 16U) != XSPI_MAGIC_NUMBER)
    {
        ERROR("Unexpected XSPI controller version 0x%x", version);
        return -1;
    }

    config = xspi_read(XSPI_CTRL_CONFIG);
    config = (config & ~XSPI_CTRL_WORK_MODE_MASK) | XSPI_CTRL_WORK_MODE_STIG;
    xspi_write(XSPI_CTRL_CONFIG, config);
    if (xspi_wait_idle() != 0)
    {
        return -1;
    }

    xspi_irq_semaphore = osal_semaphore_create(&xspi_irq_semaphore_mem);
    if (xspi_irq_semaphore == NULL)
    {
        ERROR("XSPI interrupt semaphore creation failed");
        return -1;
    }
    interrupt_status = interrupt_register_isr(HPS_XSPI_INTR, qspi_xspi_isr,
            NULL);
    if (interrupt_status != ERR_OK)
    {
        ERROR("XSPI interrupt registration failed: %d", interrupt_status);
        return -1;
    }
    interrupt_status = interrupt_enable(HPS_XSPI_INTR,
            GIC_INTERRUPT_PRIORITY_QSPI);
    if (interrupt_status != ERR_OK)
    {
        ERROR("XSPI interrupt enable failed: %d", interrupt_status);
        return -1;
    }

    event_enable = xspi_read(XSPI_INTR_ENABLE);
    event_enable |= XSPI_INTR_POLL_EVENTS | XSPI_INTR_GLOBAL_ENABLE;
    xspi_write(XSPI_INTR_ENABLE, event_enable);
    xspi_initialized = true;
    return 0;
}

int32_t qspi_xspi_transfer(uint8_t opcode, uint32_t address,
        uint8_t address_bytes, uint8_t dummy_cycles, uint8_t data_ios,
        uint8_t *buffer, uint32_t size, bool read)
{
    uint32_t command[6];
    uint32_t status;
    /* The first dummy cycles are sent as a mode byte on the address lanes */
    uint8_t mode_byte_cycles = (uint8_t)(8U >> xspi_cmd_ios);
    bool mode_byte = (size != 0U) && (dummy_cycles >= mode_byte_cycles);

    if (mode_byte)
    {
        dummy_cycles -= mode_byte_cycles;
    }
    if (((size != 0U) && (buffer == NULL)) || (address_bytes > 6U) ||
            (dummy_cycles > XSPI_DSEQ_DUMMY_MAX) ||
            (data_ios > XSPI_IO_OCTAL) || (size > 0xFFFFU))
    {
        return -1;
    }
    if (!xspi_initialized && (qspi_xspi_init() != 0))
    {
        return -1;
    }
    if (xspi_wait_idle() != 0)
    {
        return -1;
    }

    status = xspi_read(XSPI_INTR_STATUS);
    if (status != 0U)
    {
        xspi_write(XSPI_INTR_STATUS, status & XSPI_INTR_POLL_EVENTS);
    }
    while (osal_semaphore_wait(xspi_irq_semaphore, 0U))
    {
    }
    xspi_irq_events = 0U;
    xspi_irq_error = 0;
    xspi_irq_buffer = buffer;
    xspi_irq_size = size;
    xspi_irq_read = read;

    xspi_build_profile(command, opcode, address, address_bytes, mode_byte,
            size != 0U);
    xspi_trigger_command(command);

    if (size != 0U)
    {
        memset(command, 0, sizeof(command));
        command[0] = XSPI_CMD_STIG_DONE_FLAG;
        command[1] = XSPI_CMD_INSTR_TYPE_DATA_SEQ;
        command[2] = (size & 0xFFFFU) << 16U;
        command[3] = ((size >> 16U) & 0xFFFFU) |
                ((uint32_t)dummy_cycles << XSPI_DSEQ_R3_DUMMY_POS);
        command[4] = ((uint32_t)data_ios << XSPI_DSEQ_R4_DATA_IOS_POS) |
                (read ? 0U : XSPI_DSEQ_R4_DIR_WRITE);
        xspi_trigger_command(command);

        if (xspi_wait_event(XSPI_INTR_SDMA_TRIGGER) != 0)
        {
            xspi_irq_buffer = NULL;
            return -1;
        }
    }

    if (xspi_wait_event(XSPI_INTR_STIG_DONE) != 0)
    {
        xspi_irq_buffer = NULL;
        return -1;
    }
    int32_t result = xspi_check_command_status();
    xspi_irq_buffer = NULL;
    return result;
}

/**
 * @brief Check whether the flash device is busy.
 *
 * @param NONE
 *
 * @return 0 if the device is idle.
 * @return 1 if the device is busy.
 */
uint32_t qspi_is_busy(void)
{
    uint32_t count = 0U;
    uint32_t ctrl_status;
    /* Check the busy status for
     * some iterartions as this a
     * retimed signal
     */
    while (count < 1000U)
    {
        ctrl_status = RD_REG32(XSPI_CTRL_STATUS);
        if ((ctrl_status & XSPI_CTRL_BUSY_MASK) == 0U)
        {
            /* Idle mode */
            return 0U;
        }
        count++;
    }
    return 1U;
}

/**
 * @brief Disable the QSPI controller.
 *
 * @param NONE
 *
 * @return NONE
 */
#else
/**
 * @brief Check whether the flash device is busy.
 *
 * @param NONE
 *
 * @return 0 if the device is idle.
 * @return 1 if the device is busy.
 */
uint32_t qspi_is_busy(void)
{
    uint32_t count = 0U;
    uint32_t status = 0U;
    /* Check the busy status for
     * some iterartions as this a
     * retimed signal
     */
    while (count < 1000U)
    {
        if ((RD_REG32(QSPI_CFG) & QSPI_CFG_IDLE_MASK) != 0U)
        {
            /* Idle mode */
            status = 0U;
            break;
        }
        count++;
    }
    if (count >= 1000U)
    {
        status = 1U;
    }
    return status;
}

/**
 * @brief Disable the QSPI controller.
 *
 * @param NONE
 *
 * @return NONE
 */
#endif
void qspi_disable(void)
{
    uint32_t cfg = RD_REG32(QSPI_CFG);
    cfg &= ~(QSPI_CFG_EN_MASK);
    WR_REG32(QSPI_CFG, cfg);
}

/*
    Function: qspi_flash_cmd_rddata0

    Read the lower 4 bytes of response from flash.

    Parameters:

        NONE -

    Returns:

        data The lower 4 bytes of data.
*/
uint32_t qspi_flash_cmd_rddata0(void)
{
    return RD_REG32(QSPI_FLASHCMDRDDATALO);
}

/*
    Function: qspi_flash_cmd_rddata1

    Read the higher 4 bytes of response from flash.

    Parameters:

        NONE -

    Returns:

        data The higher 4 bytes of data.
*/
uint32_t qspi_flash_cmd_rddata1(void)
{
    return RD_REG32(QSPI_FLASHCMDRDDATAUP);
}

/*
    Function: qspi_flash_cmd_wrdata0

    Write the lower 4 bytes of data to be sent to the flash device.

    Parameters:

        data - The lower 4 bytes of data to be sent to the flash device.

    Returns:

        NONE
*/
void qspi_flash_cmd_wrdata0(uint32_t data)
{
    WR_REG32(QSPI_FLASHCMDWRDATALO, data);
}

/*
    Function: qspi_flash_cmd_wrdata1

    Write the higher 4 bytes of data to be sent to the flash device.

    Parameters:

        data - The higher 4 bytes of data to be sent to the flash device.

    Returns:

        NONE
*/
void qspi_flash_cmd_wrdata1(uint32_t data)
{
    WR_REG32(QSPI_FLASHCMDWRDATAUP, data);
}

/*
    Function: qspi_set_instruction_width

    Set the instruction width.

    Parameters:

        width - The instruction width that has to be configured.

    Returns:

        NONE
*/
void qspi_set_instruction_width(uint32_t width)
{
    uint32_t devrd = RD_REG32(QSPI_DEVRD);
    devrd = (devrd & ~((uint32_t)0x3U << 8U)) | ((width & 0x3U) << 8U);
    WR_REG32(QSPI_DEVRD, devrd);
}

/*
    Function: qspi_set_addr_width

    Set the address width in the devrd register.

    Parameters:

        width - The address width.

    Returns:

        NONE
*/
void qspi_set_addr_width(uint32_t width)
{
    uint32_t devrd = RD_REG32(QSPI_DEVRD);
    devrd = (devrd & ~((uint32_t)0x3U << 12U)) | ((width & 0x3U) << 12U);
    WR_REG32(QSPI_DEVRD, devrd);
}

/*
    Function: qspi_set_data_width

    Set the data width in devrd register.

    Parameters:

        width - The data width.

    Returns:

        NONE
*/
void qspi_set_data_width(uint32_t width)
{
    uint32_t devrd = RD_REG32(QSPI_DEVRD);
    devrd = (devrd & ~((uint32_t)0x3U << 16U)) | ((width & 0x3U) << 16U);
    WR_REG32(QSPI_DEVRD, devrd);
}

/*
    Function: qspi_enable_mode_bit

    Enable or disable the mode bit in the devrd register.

    Parameters:

        enable - 1 for enable and 0 for disable.

    Returns:

        NONE
*/
void qspi_enable_mode_bit(uint32_t enable)
{
    uint32_t devrd = RD_REG32(QSPI_DEVRD);
    if (enable != 0U)
    {
        devrd |= ((uint32_t)1U << 20U);
    }
    else
    {
        devrd &= ~((uint32_t)1U << 20U);
    }
    WR_REG32(QSPI_DEVRD, devrd);
}

/*
    Function: qspi_enable_fast_read_mode

    Enable fast read mode.

    Parameters:

        NONE -

    Returns:

        NONE
*/
void qspi_enable_fast_read_mode(void)
{
    uint32_t devrd = RD_REG32(QSPI_DEVRD);
    devrd &= ~(0xFU);
    devrd |= (0xBU);
    WR_REG32(QSPI_DEVRD, devrd);
}

/*
    Function: qspi_cfg_write_mode

    Obtain a flash handle.

    Parameters:

        flash_dev - Instance of the I3C controller.

    Returns:

        NULL if invalid argument is passed.
        flash_handle_t if open is successful.
*/
void qspi_cfg_write_mode(void)
{
    uint32_t devwr = RD_REG32(QSPI_DEVWR);
    devwr &= ~(0xFU);
    devwr |= (0x2U);
    WR_REG32(QSPI_DEVWR, devwr);
}

/*
    Function: qspi_set_dummy_delay

    Configure the dummy delay.

    Parameters:

        dum_delay - The dummy delay value.

    Returns:

        NONE
*/
void qspi_set_dummy_delay(uint8_t dum_delay)
{
    uint32_t delay = RD_REG32(QSPI_DEVRD);
    delay = (delay & ~((uint32_t)0x1FU << 24U)) | (((uint32_t)dum_delay &
            0x1FU) << 24U);
    WR_REG32(QSPI_DEVRD, delay);
}

/*
    Function: qspi_set_bytes_per_page

    Set the number of bytes per page.

    Parameters:

        page_bytes - The number of bytes to be configured per page.

    Returns:

        NONE
*/
void qspi_set_bytes_per_page(uint32_t page_bytes)
{
    uint32_t devsz = RD_REG32(QSPI_DEVSZ);
    devsz = (devsz & ~(0xFFFU << 4U)) | ((page_bytes & 0xFFFU) << 4U);
    WR_REG32(QSPI_DEVSZ, devsz);
}

/*
    Function: qspi_set_nss_delay

    Set the nss delay value in delay register.

    Parameters:

        nss_delay - The nss delay value.

    Returns:

        NONE
*/
void qspi_set_nss_delay(uint32_t nss_delay)
{
    uint32_t delay = RD_REG32(QSPI_DELAY);
    delay = (delay & ~((uint32_t)0xFFU << 24U)) | ((nss_delay & 0xFFU) << 24U);
    WR_REG32(QSPI_DELAY, delay);
}

/*
    Function: qspi_set_btwn_delay

    Set the btwn delay value in delay register.

    Parameters:

        btwn_delay - The btwn delay value.

    Returns:

        NONE
*/
void qspi_set_btwn_delay(uint32_t btwn_delay)
{
    uint32_t delay = RD_REG32(QSPI_DELAY);
    delay = (delay & ~((uint32_t)0xFFU << 16U)) | ((btwn_delay & 0xFFU) << 16U);
    WR_REG32(QSPI_DELAY, delay);
}

/*
    Function: qspi_set_after_delay

    Set the after delay in the delay register.

    Parameters:

        after_delay - The after delay value.

    Returns:

        NONE
*/
void qspi_set_after_delay(uint32_t after_delay)
{
    uint32_t delay = RD_REG32(QSPI_DELAY);
    delay = (delay & ~((uint32_t)0xFFU << 8U)) | ((after_delay & 0xFFU) << 8U);
    WR_REG32(QSPI_DELAY, delay);
}

/*
    Function: qspi_set_init_delay

    Set the init delay in the delay register.

    Parameters:

        init_delay - The init delay value.

    Returns:

        NONE
*/
void qspi_set_init_delay(uint32_t init_delay)
{
    uint32_t delay = RD_REG32(QSPI_DELAY);
    delay = (delay & ~0xFFU) | (init_delay & 0xFFU);
    WR_REG32(QSPI_DELAY, delay);
}

/*
    Function: qspi_set_remap_address

    Set the remap address.

    Parameters:

        address - The remap address to be configured.

    Returns:

        NONE
*/
void qspi_set_remap_address(uint32_t address)
{
    WR_REG32(QSPI_REMAPADDR, address);
}

/*
    Function: qspi_set_baud_divisor

    Set the baud divisor.

    Parameters:

        divisor - The baud divisor factor.

    Returns:

        NONE
*/
void qspi_set_baud_divisor(uint32_t divisor)
{
    uint32_t cfg = RD_REG32(QSPI_CFG);
    cfg = (cfg & ~((uint32_t)0xFU << 19U)) | (divisor << 19U);
    WR_REG32(QSPI_CFG, cfg);
}

/*
    Function: qspi_enable

    Enable the qspi controller.

    Parameters:

        NONE -

    Returns:

        NONE
*/
void qspi_enable(void)
{
    uint32_t cfg = RD_REG32(QSPI_CFG);
    cfg |= (QSPI_CFG_EN_MASK);
    WR_REG32(QSPI_CFG, cfg);
}

/*
    Function: qspi_set_indwrstaddr

    Set the indirect read start address.

    Parameters:

        address - The start address.

    Returns:

        NONE
*/
void qspi_set_indwrstaddr(uint32_t address)
{
    WR_REG32(QSPI_INDWRSTADDR, address);
}

/*
    Function: qspi_set_indwrcnt

    Set the indirect write count.

    Parameters:

        n_bytes - The number of bytes.

    Returns:

        NONE
*/
void qspi_set_indwrcnt(uint32_t n_bytes)
{
    WR_REG32(QSPI_INDWRCNT, n_bytes);
}

/*
    Function: qspi_start_indwr

    Start the indirect write operation.

    Parameters:

        NONE -

    Returns:

        NONE
*/
void qspi_start_indwr(void)
{
    uint32_t indwr = RD_REG32(QSPI_INDWR);
    indwr |= (1U << 0U);
    WR_REG32(QSPI_INDWR, indwr);
}

/*
    Function: qspi_set_indwrwater

    Set the indirect write water mark level.

    Parameters:

        level - The write water mark level.

    Returns:

        NONE
*/
void qspi_set_indwrwater(uint32_t level)
{
    WR_REG32(QSPI_INDWRWATER, level);
}

/*
    Function: qspi_set_indrdwater

    Set the indirect read water mark level.

    Parameters:

        level - The read water mark level.

    Returns:

        NONE
*/
void qspi_set_indrdwater(uint32_t level)
{
    WR_REG32(QSPI_INDRDWATER, level);
}

/*
    Function: qspi_set_indrdstaddr

    Set the indirect read start address.

    Parameters:

        address - The start address for indirect read.

    Returns:

        NONE
*/
void qspi_set_indrdstaddr(uint32_t address)
{
    WR_REG32(QSPI_INDRDSTADDR, address);
}

/*
    Function: qspi_set_indrdcnt

    Set the indirect read count.

    Parameters:

        n_bytes - The number of bytes for indirect read.

    Returns:

        NONE
*/
void qspi_set_indrdcnt(uint32_t n_bytes)
{
    WR_REG32(QSPI_INDRDCNT, n_bytes);
}

/*
    Function: qspi_start_indrd

    Start the indirect read operation.

    Parameters:

        NONE -

    Returns:

        NONE
*/
void qspi_start_indrd(void)
{
    uint32_t indrd = RD_REG32(QSPI_INDRD);
    indrd |= (1U << 0U);
    WR_REG32(QSPI_INDRD, indrd);
}

/*
    Function: qspi_set_enablecmdaddr

    Indicate that command is associated with an address.

    Parameters:

        NONE -

    Returns:

        NONE
*/
void qspi_set_enablecmdaddr(void)
{
    uint32_t flashcmd = RD_REG32(QSPI_FLASHCMD);
    flashcmd |= QSPI_FLASHCMD_ENCMDADDR_MASK;
    WR_REG32(QSPI_FLASHCMD, flashcmd);
}

/*
    Function: qspi_set_flashcmdaddrbytes

    Set the number of address bytes required for the flash command address.

    Parameters:

        addr_bytes - The number of bytes required.

    Returns:

        NONE
*/
void qspi_set_flashcmdaddrbytes(uint32_t addr_bytes)
{
    uint32_t flashcmd = RD_REG32(QSPI_FLASHCMD);
    flashcmd |= ((addr_bytes - 1U) << QSPI_FLASHCMD_NUMADDRBYTES_POS);
    WR_REG32(QSPI_FLASHCMD, flashcmd);
}

/*
    Function: qspi_set_flashcmdaddr

    Set the flash command address register.

    Parameters:

        address - The address to be configured to the flash command
            address register.

    Returns:

        NONE
*/
void qspi_set_flashcmdaddr(uint32_t address)
{
    WR_REG32(QSPI_FLASHCMDADDR, address);
}

/*
    Function: qspi_set_flashcmd

    Set the flash command in the flash command register.

    Parameters:

        cmd_opcode - The opcode to be configured in the flash command
            register.

    Returns:

        NONE
*/
void qspi_set_flashcmd(uint32_t cmd_opcode)
{
    uint32_t flashcmd = 0;
/*    flashcmd &= ~( QSPI_FLASHCMD_NUMDUMMYBYTES_MASK
 | QSPI_FLASHCMD_WR_DATA_BYTES_MASK |
            QSPI_FLASHCMD_ENWRDATA_MASK | QSPI_FLASHCMD_NUMADDRBYTES_MASK |
            QSPI_FLASHCMD_ENMODEBIT_MASK | QSPI_FLASHCMD_ENCMDADDR_MASK |
            QSPI_FLASHCMD_RD_DATA_BYTES_MASK | QSPI_FLASHCMD_ENRDDATA_MASK |
            QSPI_FLASHCMD_CMDOPCODE_MASK);*/
    flashcmd = ((uint32_t)cmd_opcode << 24U);
    WR_REG32(QSPI_FLASHCMD, flashcmd);
}

/*
    Function: qspi_flashcmd_exec

    Start the flash operation.

    Parameters:

        NONE -

    Returns:

        NONE
*/
void qspi_flashcmd_exec(void)
{
    uint32_t flashcmd = RD_REG32(QSPI_FLASHCMD);
    flashcmd |= (QSPI_FLASHCMD_EXECUTE_POS << 0);
    WR_REG32(QSPI_FLASHCMD, flashcmd);
}

/*
    Function: qspi_flashcmd_read_data

    Enable read data from flash.

    Parameters:

        NONE -

    Returns:

        NONE
*/
void qspi_flashcmd_read_data(void)
{
    uint32_t flashcmd = RD_REG32(QSPI_FLASHCMD);
    flashcmd |= ((uint32_t)1U << QSPI_FLASHCMD_ENRDDATA_POS);
    WR_REG32(QSPI_FLASHCMD, flashcmd);
}

/*
    Function: qspi_flashcmd_write_data

    Enable the sending of data to the flash device.

    Parameters:

        NONE -

    Returns:

        NONE
*/
void qspi_flashcmd_write_data(void)
{
    uint32_t flashcmd = RD_REG32(QSPI_FLASHCMD);
    flashcmd |= ((uint32_t)1U << QSPI_FLASHCMD_ENWRDATA_POS);
    WR_REG32(QSPI_FLASHCMD, flashcmd);
}

/*
    Function: qspi_flashcmd_read_bytes

    Set the number of bytes to be read from flash.

    Parameters:

        bytes - The number of bytes.

    Returns:

        NONE
*/
void qspi_flashcmd_read_bytes(uint32_t bytes)
{
    uint32_t flashcmd = RD_REG32(QSPI_FLASHCMD);
    flashcmd |= ((bytes - 1U) << QSPI_FLASHCMD_RD_DATA_BYTES_POS);
    WR_REG32(QSPI_FLASHCMD, flashcmd);
}

/*
    Function: qspi_flashcmd_write_bytes

    Set the number of bytes to be written for command to be sent to flash.

    Parameters:

        bytes - The number of bytes.

    Returns:

        NONE
*/
void qspi_flashcmd_write_bytes(uint32_t bytes)
{
    uint32_t flashcmd = RD_REG32(QSPI_FLASHCMD);
    flashcmd |= ((bytes - 1U) << QSPI_FLASHCMD_WR_DATA_BYTES_POS);
    WR_REG32(QSPI_FLASHCMD, flashcmd);
}

/*
    Function: qspi_get_flashcmd_stat

    Read the status of the flash command operation from the flash command.

    Parameters:

        NONE -

    Returns:

        value in flash command register.
*/
uint32_t qspi_get_flashcmd_stat(void)
{
    uint32_t flashcmd = RD_REG32(QSPI_FLASHCMD);
    flashcmd &= (QSPI_FLASHCMD_EXECSTAT_POS);
    return flashcmd;
}

/*
    Function: qspi_select_chip

    Configure the chip select.

    Parameters:

        cs - The chip select.

    Returns:

        NONE
*/
void qspi_select_chip(uint32_t cs)
{
    uint32_t cfg = RD_REG32(QSPI_CFG);
    cfg &= ~(QSPI_CFG_PERCSLINES_MASK);
    cfg |= ((0U << cs) << QSPI_CFG_PERCSLINES_POS);
    WR_REG32(QSPI_CFG, cfg);
}

/*
    Function: qspi_get_sramfill

    Get the fill level of the SRAM.

    Parameters:

        NONE -

    Returns:

        level The fill level of the SRAM.
*/
uint32_t qspi_get_sramfill(void)
{
    return RD_REG32(QSPI_SRAMFILL);
}

/*
    Function: qspi_get_indwr_multiop_status

    Check the status of the indirect write operation.

    Parameters:

        NONE -

    Returns:

        status The status of the indirect write operation.
*/
uint32_t qspi_get_indwr_multiop_status(void)
{
    return ((RD_REG32(QSPI_INDWR) & 0x60U) >> 5U);
}

/*
    Function: qspi_clear_indwr_op_status

    Clear the indirect write operation done write status.

    Parameters:

        NONE -

    Returns:

        NONE
*/
void qspi_clear_indwr_op_status(void)
{
    uint32_t cfg = RD_REG32(QSPI_INDWR);
    cfg |= (1U << 5U);
    WR_REG32(QSPI_INDWR, cfg);
}

/*
    Function: qspi_clear_indrd_op_status

    Clear the indirect read operation done status.

    Parameters:

        NONE -

    Returns:

        NONE
*/
void qspi_clear_indrd_op_status(void)
{
    uint32_t cfg = RD_REG32(QSPI_INDRD);
    cfg |= ((uint32_t)1 << (uint32_t)5);
    WR_REG32(QSPI_INDRD, cfg);
}

/*
    Function: qspi_reg_get_data

    Get the value of a register.

    Parameters:

        reg - The register whose value is to be obtained.

    Returns:

        The value within the register.
*/
uint32_t qspi_reg_get_data(uint32_t reg)
{
    return RD_REG32(reg);
}

/*
    Function: qspi_get_int_status

    Obtain the interrupt status.

    Parameters:

        NONE -

    Returns:

        status Returns the value of the irqstat register.
*/
uint32_t qspi_get_int_status(void)
{
    uint32_t status = RD_REG32(QSPI_IRQSTAT);
    return status;
}

/*
    Function: qspi_set_int_status

    Set interrupt status (to clear).

    Parameters:

        status - The value that has to be written to the irq register.

    Returns:

        NONE
*/
void qspi_set_int_status(uint32_t status)
{
    WR_REG32(QSPI_IRQSTAT, status);
}

/*
    Function: qspi_enable_interrupt

    Enable the interrupt in irqmask register.

    Parameters:

        irqmask - The mask for the interrupts that have to be enabled.

    Returns:

        NONE
*/
void qspi_enable_interrupt(uint32_t irqmask)
{
    uint32_t temp_mask = RD_REG32(QSPI_IRQMASK);
    temp_mask |= irqmask;
    WR_REG32(QSPI_IRQMASK, temp_mask);
}

/*
    Function: qspi_disable_interrupt

    Disable the interrupt in irqmask register.

    Parameters:

        irqmask - The mask for disabling the interrupt.

    Returns:

        NONE
*/
void qspi_disable_interrupt(uint32_t irqmask)
{

    uint32_t temp_mask = RD_REG32(QSPI_IRQMASK);
    temp_mask &= ~irqmask;
    WR_REG32(QSPI_IRQMASK, temp_mask);
}
