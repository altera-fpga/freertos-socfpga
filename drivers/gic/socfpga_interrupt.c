/*
 * SPDX-FileCopyrightText: Copyright (C) 2025 Altera Corporation
 *
 * SPDX-License-Identifier: MIT-0
 *
 * Implementation of interrupt APIs for SoC FPGA
 */

/*
    File: GIC Interrupt Driver Implementation

    Implements the GIC Interrupt driver: 9 functions, 1 of them local to
    this file.
*/

#include "socfpga_interrupt.h"
#include "arm_gic.h"
#include "arm_gic_reg.h"
#include "osal_log.h"

#define SOCFPGA_DEFAULT_INTERRUPT_SPIN

#define SOCFPGA_PPI_START    22
#define SOCFPGA_MAX_PPI      30
#define SOCFPGA_SPI_START    SDM_APS_MAILBOX_INTR
#define SOCFPGA_MAX_SPI      MAX_HPU_SPI_INTERRUPT

/*
    Struct: interrupt_handler_t

    Handler for the GIC Interrupt driver, holding callback and data. Declared as interrupt_callbacks[] in socfpga_interrupt.c.
*/
typedef struct
{
    socfpga_interrupt_callback_t callback;
    void *data;
} interrupt_handler_t;

static interrupt_handler_t interrupt_callbacks[MAX_SPI_HPU_INTERRUPT] =
{
    [0 ... MAX_SPI_HPU_INTERRUPT - 1U] = { gic_default_interrupt_handler, NULL }
};

void interrupt_irq_handler(unsigned int interrupt_id);

void gic_default_interrupt_handler(void *data) {
    (void)data;
#ifdef SOCFPGA_DEFAULT_INTERRUPT_SPIN
    while (1 == 1) {
    }
#else
    return;
#endif
}

void interrupt_enable_core_redis(void)
{
    /* Get the ID of the Redistributor connected to this PE. */
    uint32_t gic_redis_id = (uint32_t)gic_get_redist_id(
            (uint32_t)gic_reg_get_cpu_affinity());

    /* Mark this core as being active. */
    if (gic_wakeup_redist(gic_redis_id) != INTERRUPT_RETURN_SUCCESS)
    {
        return;
    }

    /* Set the interrupt mask. */
    gic_reg_set_priority_mask(0xFF);

    /* Enable group 1 interrupts (group 0 are secure interrupts). */
    gic_reg_enable_group1_interrupts();
}

/*
    Initializes the GIC600 interrupt controller.
*/
void interrupt_init_gic(void)
{
    /* Enable GIC. */
    if (gic_enable_gic() != INTERRUPT_RETURN_SUCCESS)
    {
        return;
    }

    /* Enable the redistributor of the current core */
    interrupt_enable_core_redis();
}

socfpga_interrupt_err_t interrupt_ppi_enable(socfpga_hpu_interrupt_t id,
        socfpga_hpu_interrupt_type_t interrupt_type,
        uint8_t priority, uint32_t gic_redis_id) {
    uint32_t type = GICV3_CONFIG_LEVEL;
    if ((id > PPI_MAX))
    {
        return ERR_PPI_ID;
    }
    if (interrupt_type == SPI_INTERRUPT_TYPE_EDGE)
    {
        type = GICV3_CONFIG_EDGE;
    }

    if (gic_set_int_group((uint32_t)id, gic_redis_id,
            GICV3_GROUP1_NON_SECURE) != INTERRUPT_RETURN_SUCCESS)
    {
        return ERR_PPI_ID;
    }
    if (gic_set_int_type((uint32_t)id, gic_redis_id, type) != INTERRUPT_RETURN_SUCCESS)
    {
        return ERR_PPI_ID;
    }
    if (gic_set_int_priority((uint32_t)id, gic_redis_id, priority) != INTERRUPT_RETURN_SUCCESS)
    {
        return ERR_PPI_ID;
    }
    if (gic_enable_int((uint32_t)id, gic_redis_id) != INTERRUPT_RETURN_SUCCESS)
    {
        return ERR_PPI_ID;
    }
    return ERR_OK;
}

socfpga_interrupt_err_t interrupt_spi_enable(socfpga_hpu_interrupt_t id,
        socfpga_hpu_interrupt_type_t interrupt_type,
        socfpga_hpu_spi_interrupt_mode_t interrupt_mode,
        uint8_t priority)
{
    uint32_t mode = GICV3_ROUTE_MODE_ANY;
    uint32_t type = GICV3_CONFIG_LEVEL;
    uint32_t affinity = (uint32_t)gic_reg_get_cpu_affinity();
    uint32_t  gic_redis_id = (uint32_t)gic_get_redist_id(affinity);

#ifdef AGILEX27
    if (((uint32_t)id >= (uint32_t)SOCFPGA_MAX_SPI) ||
            ((uint32_t)id < (uint32_t)SOCFPGA_SPI_START))
#else
    if ((id > SOCFPGA_MAX_SPI) || (id < SOCFPGA_SPI_START))
#endif
    {
        return ERR_SPI_ID;
    }

    if (interrupt_type == SPI_INTERRUPT_TYPE_EDGE)
    {
        type = GICV3_CONFIG_EDGE;
    }
    if (interrupt_mode == SPI_INTERRUPT_MODE_TARGET)
    {
        mode = GICV3_ROUTE_MODE_COORDINATE;
    }

    if (gic_set_int_priority((uint32_t)id, gic_redis_id, priority) != INTERRUPT_RETURN_SUCCESS)
    {
        return ERR_SPI_ID;
    }
    if (gic_set_int_group((uint32_t)id, gic_redis_id, GICV3_GROUP1_NON_SECURE) != INTERRUPT_RETURN_SUCCESS)
    {
        return ERR_SPI_ID;
    }
    if (gic_set_int_route((uint32_t)id, mode, affinity) != INTERRUPT_RETURN_SUCCESS)
    {
        return ERR_SPI_ID;
    }
    if (gic_set_int_type((uint32_t)id, gic_redis_id, type) != INTERRUPT_RETURN_SUCCESS)
    {
        return ERR_SPI_ID;
    }
    if (gic_enable_int((uint32_t)id, gic_redis_id) != INTERRUPT_RETURN_SUCCESS)
    {
        return ERR_SPI_ID;
    }
    return ERR_OK;
}

socfpga_interrupt_err_t interrupt_enable(socfpga_hpu_interrupt_t id, uint8_t priority) {

    socfpga_interrupt_err_t error = ERR_OK;
    uint32_t gic_redisributor_id;
    if (id < SOCFPGA_SPI_START)
    {
        gic_redisributor_id = (uint32_t)gic_get_redist_id(
                (uint32_t)gic_reg_get_cpu_affinity());
        error = interrupt_ppi_enable(id, SPI_INTERRUPT_TYPE_LEVEL, priority, gic_redisributor_id);
    }
    else
    {
        error = interrupt_spi_enable(id, SPI_INTERRUPT_TYPE_LEVEL, SPI_INTERRUPT_MODE_TARGET,
                priority);
    }

    return error;
}

socfpga_interrupt_err_t interrupt_spi_set_pending(socfpga_hpu_interrupt_t id)
{
    if ((id > SOCFPGA_MAX_SPI) || (id < SOCFPGA_SPI_START))
    {
        return ERR_SPI_ID;
    }
    if (gic_set_spi_pending((uint32_t)id) != INTERRUPT_RETURN_SUCCESS)
    {
        return ERR_SPI_ID;
    }
    return ERR_OK;
}

socfpga_interrupt_err_t interrupt_spi_disable(socfpga_hpu_interrupt_t id) {

    uint32_t gic_redis_id = (uint32_t)gic_get_redist_id(
                (uint32_t)gic_reg_get_cpu_affinity());
    if (gic_disable_int((uint32_t)id, gic_redis_id) != INTERRUPT_RETURN_SUCCESS)
    {
        return ERR_SPI_ID;
    }
    return ERR_OK;
}

socfpga_interrupt_err_t interrupt_register_isr(socfpga_hpu_interrupt_t id,
        socfpga_interrupt_callback_t callback,
        void *user_data) {
#ifdef AGILEX27
    if ((uint32_t)id >= MAX_SPI_HPU_INTERRUPT)
#else
    if (id > MAX_HPU_SPI_INTERRUPT)
#endif
    {
        return ERR_SPI_ID;
    }
    if (callback == 0)
    {
        return ERR_INTERRUPT_CALLBACK;
    }
    interrupt_callbacks[id].callback = callback;
    interrupt_callbacks[id].data = user_data;
    return ERR_OK;
}

/*
    Function: interrupt_irq_handler

    : The IRQ interrupt handler. This function will determine the IRQ handler
    based on the interrupt ID.
*/

void interrupt_irq_handler(unsigned int interrupt_id)
{
    /* Clear pending interrupts. */
    /*This is the Max ID for PPI and SPI*/
    if (interrupt_id < MAX_SPI_HPU_INTERRUPT)
    {
        interrupt_callbacks[interrupt_id].callback(interrupt_callbacks[
                    interrupt_id].data);
    }
    else
    {
        INFO("FIQ: Panic, unexpected INTID");
    }

    gic_enable_interrupts();

    return;
}
