/*
 * SPDX-FileCopyrightText: Copyright (C) 2025 Altera Corporation
 *
 * SPDX-License-Identifier: MIT-0
 *
 * Sample application for SoC FPGA timer
 */

/*
    File: Timer Sample

    Sample Application for Timer
*/

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include "osal.h"
#include "osal_log.h"
#include <task.h>
#include "socfpga_timer.h"
#include "socfpga_clk_mngr.h"
#include "socfpga_interrupt.h"
#include "socfpga_interrupt_priority.h"
#include "arm_gic.h"
#include "arm_gic_registers.h"

/**
 * @defgroup timer_sample Timer
 * @ingroup samples
 *
 * Sample Application for Timer
 * @details
 * @section tim_desc Description
 * This sample application demonstrates the usage of the timer driver
 * in single shot mode. It configures a timer to trigger an interrupt
 * after a specified period and invokes a callback function when the
 * timer expires. The callback function stops the timer and posts a semaphore
 * to indicate that the timer callback has been executed.
 *
 * The timer interrupt is also used to check the GIC:
 * - GIC configuration done by the timer driver (priority, trigger type,
 *   group, routing, enable), verified by reading back the GIC registers.
 * - Arrival of the interrupt at its configured running priority, and
 *   completion of the interrupt (not left active or pending).
 * - Repeated arrival with the timer in periodic mode.
 * - Masking of the interrupt inside a FreeRTOS critical section.
 * - Disabling of the interrupt by timer_close().
 *
 * The timer clock is also used to check the clock manager. The timer
 * driver uses clk_mngr_get_clk(), which is the only clock-manager
 * function the drivers call:
 * - clk_mngr_get_clk() returns a non-zero rate for the timer clock.
 * - clk_mngr_get_clk() rejects an invalid clock block.
 * - The periodic timer expires at the requested time, so the rate
 *   returned by clk_mngr_get_clk() matches the timer hardware.
 *
 * @section tim_param Configurable Parameters
 * - The timer period can be configured in @c TIMER_PERIOD_US macro.
 * - The timer instance can be changed in @c TIMER_INSTANCE macro.
 *
 * @section tim_how_to How to Run
 * 1. Follow the common README instructions to build and flash the application.
 * 2. Run the application on the board.
 * 3. Monitor the UART terminal for the output.
 *
 * @section tim_result Expected Results
 * - The timer starts and waits for the configured period.
 * - Once the timer expires, the callback is executed.
 * - The application prints a message indicating that the timer expired and the callback ran successfully.
 * - Every GIC and clock check is printed with a PASS/FAIL status.
 * - The GIC checks and the clock checks each end with their own summary.
 */

#define TIMER_INSTANCE     0
#define TIMER_PERIOD_US    (5 * 1000 * 1000)

#define TIMER_PERIODIC_US        (100 * 1000)
#define TIMER_PERIODIC_COUNT     10U
#define TIMER_MASK_TIMEOUT_US    (1000 * 1000)
#define TIMER_MASK_MAX_POLLS     50000000U
#define TIMER_SETTLE_MS          50U
/* Console output is only sent to the UART while this task is blocked */
#define TIMER_LOG_FLUSH_MS       100U

#define GIC_SPI_BASE             32U
#define GICD_CTLR_GRP1_EN        (1U << 1U)
#define GICD_CTLR_ARE            (1U << 4U)
#define GICD_CTLR_DS             (1U << 6U)

static const socfpga_hpu_interrupt_t timer_intid[TIMER_N_INSTANCE] =
{
    TIMER_OSC10IRQ, TIMER_OSC11IRQ, TIMER_L4SP0IRQ, TIMER_L4SP1IRQ
};

/* Same clocks as timer_open() uses for each instance */
static const clock_block_t timer_clock[TIMER_N_INSTANCE] =
{
    CLOCK_OSC1TIMER, CLOCK_OSC1TIMER, CLOCK_SP_TIMER, CLOCK_SP_TIMER
};

static struct gic_v3_dist_if *const gicd =
        (struct gic_v3_dist_if *)REGISTER_SOCFPGA_DIST_BASE_ADDR;

osal_semaphore_def_t sem_mem;
osal_semaphore_t sem;

static volatile uint32_t cb_count;
static volatile uint32_t cb_target;
static volatile uint64_t cb_running_prio;

static uint32_t gic_pass_count;
static uint32_t gic_fail_count;
static uint32_t clk_pass_count;
static uint32_t clk_fail_count;

static void report_count(bool ok, const char *test, uint32_t *pass,
        uint32_t *fail)
{
    if (ok)
    {
        (*pass)++;
        PRINT("  [PASS] %s", test);
    }
    else
    {
        (*fail)++;
        ERROR("  [FAIL] %s", test);
    }
}

static void report(bool ok, const char *test)
{
    report_count(ok, test, &gic_pass_count, &gic_fail_count);
}

static void clk_report(bool ok, const char *test)
{
    report_count(ok, test, &clk_pass_count, &clk_fail_count);
}

static void print_summary(const char *name, uint32_t pass, uint32_t fail)
{
    PRINT("%s test summary: %u passed, %u failed", name, (unsigned)pass,
            (unsigned)fail);
    if (fail == 0U)
    {
        PRINT("%s test completed: PASS", name);
    }
    else
    {
        ERROR("%s test completed: FAIL", name);
    }
}

static void flush_log(void)
{
    osal_task_delay(TIMER_LOG_FLUSH_MS);
}

static uint64_t read_running_prio(void)
{
    uint64_t rpr;

    __asm__ volatile ("mrs %0, S3_0_C12_C11_3" : "=r" (rpr));
    return rpr & 0xFFULL;
}

/* EL1 reads of the physical counter can be trapped; the port uses CNTVCT too */
static uint64_t read_counter(void)
{
    uint64_t cnt;

    __asm__ volatile ("isb\n\tmrs %0, CNTVCT_EL0" : "=r" (cnt) :: "memory");
    return cnt;
}

static uint64_t read_counter_freq(void)
{
    uint64_t frq;

    __asm__ volatile ("mrs %0, CNTFRQ_EL0" : "=r" (frq));
    return frq;
}

/* Same packing as GICD_IROUTER: Aff3 in bits [39:32] */
static uint64_t this_core_route(void)
{
    uint64_t mpidr;

    __asm__ volatile ("mrs %0, MPIDR_EL1" : "=r" (mpidr));
    return (mpidr & 0x00FFFFFFULL) | (mpidr & 0xFF00000000ULL);
}

/* Driver structs index distributor SPI registers from INTID 32 */
static uint32_t spi_bank(uint32_t id)
{
    return (id - GIC_SPI_BASE) / 32U;
}

static uint32_t spi_bit(uint32_t id)
{
    return 1U << ((id - GIC_SPI_BASE) % 32U);
}

static bool spi_is_enabled(uint32_t id)
{
    return (gicd->GICD_ISENABLER[spi_bank(id)] & spi_bit(id)) != 0U;
}

static bool spi_is_pending(uint32_t id)
{
    return (gicd->GICD_ISPENDR[spi_bank(id)] & spi_bit(id)) != 0U;
}

static bool spi_is_active(uint32_t id)
{
    return (gicd->GICD_ISACTIVER[spi_bank(id)] & spi_bit(id)) != 0U;
}

static uint8_t spi_priority(uint32_t id)
{
    return ((volatile uint8_t *)gicd->GICD_IPRIORITYR)[id - GIC_SPI_BASE];
}

void timer_callback_sample(void *arg)
{
    timer_handle_t timer_handle = (timer_handle_t)arg;

    cb_running_prio = read_running_prio();
    cb_count++;
    /* for single shot usage stop the timer after fist interrupt */
    if (cb_count >= cb_target)
    {
        timer_stop(timer_handle);
        osal_semaphore_post(sem);
    }
}

static void clk_check_get(void)
{
    uint32_t rate = 0U;
    int32_t ret;
    clock_block_t block = timer_clock[TIMER_INSTANCE];

    PRINT("Clock: reading the timer clock with clk_mngr_get_clk()");
    ret = clk_mngr_get_clk(block, &rate);
    PRINT("Clock: block %u, rate %u Hz, ret %d", (unsigned)block,
            (unsigned)rate, (int)ret);
    clk_report((ret == 0) && (rate != 0U),
            "clk_mngr_get_clk() returns the timer clock");

    rate = 1U;
    ret = clk_mngr_get_clk(CLOCK_INVALID, &rate);
    clk_report((ret != 0) && (rate == 0U),
            "clk_mngr_get_clk() rejects an invalid clock");
}

static void gic_check_distributor(void)
{
    uint32_t ctlr = gicd->GICD_CTLR;

    PRINT("GIC: GICD_CTLR=0x%08x (security %s)", (unsigned)ctlr,
            ((ctlr & GICD_CTLR_DS) != 0U) ? "disabled" : "enabled");
    report((ctlr & (GICD_CTLR_ARE | GICD_CTLR_GRP1_EN)) ==
            (GICD_CTLR_ARE | GICD_CTLR_GRP1_EN),
            "GIC distributor enabled with affinity routing");
}

static void gic_check_config(uint32_t id)
{
    uint32_t n = id - GIC_SPI_BASE;
    uint8_t prio = spi_priority(id);
    uint8_t prio_exp = (uint8_t)((GIC_INTERRUPT_PRIORITY_TIMER <<
            portPRIORITY_SHIFT) & 0xFFU);
    uint32_t cfg = (gicd->GICD_ICFGR[n / 16U] >> ((n % 16U) * 2U)) & 0x3U;
    bool groups_visible = (gicd->GICD_CTLR & GICD_CTLR_DS) != 0U;
    bool group1 = (gicd->GICD_IGROUPR[spi_bank(id)] & spi_bit(id)) != 0U;
    uint64_t route = gicd->GICD_IROUTER[n];
    uint64_t route_exp = this_core_route();

    PRINT("GIC: INTID %u priority 0x%02x (exp 0x%02x), cfg %u (exp 0, level), "
            "group1 %u%s, enabled %u", (unsigned)id, (unsigned)prio,
            (unsigned)prio_exp, (unsigned)cfg, (unsigned)group1,
            groups_visible ? "" : " (not readable, security enabled)",
            (unsigned)spi_is_enabled(id));
    PRINT("GIC: INTID %u route 0x%08x%08x (exp 0x%08x%08x)", (unsigned)id,
            (unsigned)(route >> 32U), (unsigned)route,
            (unsigned)(route_exp >> 32U), (unsigned)route_exp);

    report(prio == prio_exp, "timer interrupt priority set in GIC");
    report(cfg == 0U, "timer interrupt is level triggered");
    report(!groups_visible || group1, "timer interrupt is in group 1");
    report(route == route_exp, "timer interrupt routed to this core");
    report(spi_is_enabled(id), "timer interrupt enabled in GIC");
    report(!spi_is_pending(id) && !spi_is_active(id),
            "timer interrupt idle before the timer starts");
}

static void gic_check_arrival(uint32_t id)
{
    uint8_t prio = spi_priority(id);
    /* With security enabled, RPR may return the Secure view: (prio >> 1) | 0x80 */
    uint8_t prio_secure = (uint8_t)((prio >> 1U) | 0x80U);
    bool security = (gicd->GICD_CTLR & GICD_CTLR_DS) == 0U;

    if (security)
    {
        PRINT("GIC: running priority in callback 0x%02x (exp 0x%02x, or "
                "0x%02x as Secure view)", (unsigned)cb_running_prio,
                (unsigned)prio, (unsigned)prio_secure);
    }
    else
    {
        PRINT("GIC: running priority in callback 0x%02x (exp 0x%02x)",
                (unsigned)cb_running_prio, (unsigned)prio);
    }
    report((cb_running_prio == prio) ||
            (security && (cb_running_prio == prio_secure)),
            "callback runs at the timer interrupt priority");

    osal_task_delay(TIMER_SETTLE_MS);
    report((cb_count == cb_target) && !spi_is_pending(id) &&
            !spi_is_active(id),
            "interrupt completed (not active, pending or repeated)");
}

static void gic_check_periodic(timer_handle_t timer_handle, uint32_t id)
{
    TickType_t start;
    TickType_t elapsed;
    uint32_t elapsed_ms;
    uint32_t expected_ms;
    bool done;
    bool rate_ok;

    PRINT("GIC: periodic arrival, %u interrupts every %u us",
            (unsigned)TIMER_PERIODIC_COUNT, (unsigned)TIMER_PERIODIC_US);
    cb_count = 0U;
    cb_target = TIMER_PERIODIC_COUNT;
    timer_set_period_us(timer_handle, TIMER_PERIODIC_US);
    start = xTaskGetTickCount();
    timer_start(timer_handle);
    done = osal_semaphore_wait(sem,
            ((TIMER_PERIODIC_COUNT + 1U) * TIMER_PERIODIC_US) / 1000U);
    elapsed = xTaskGetTickCount() - start;
    osal_task_delay(TIMER_SETTLE_MS);

    elapsed_ms = (uint32_t)(elapsed * portTICK_PERIOD_MS);
    expected_ms = (TIMER_PERIODIC_COUNT * TIMER_PERIODIC_US) / 1000U;
    PRINT("GIC: %u callbacks in %u ms (exp %u in about %u ms)",
            (unsigned)cb_count, (unsigned)elapsed_ms,
            (unsigned)TIMER_PERIODIC_COUNT, (unsigned)expected_ms);
    report(done && (cb_count == TIMER_PERIODIC_COUNT) &&
            !spi_is_active(id),
            "every periodic timer interrupt arrived once");

    /* The driver turns the requested time into ticks using clk_mngr_get_clk() */
    rate_ok = (elapsed_ms * 4U >= expected_ms * 3U) &&
            (elapsed_ms * 4U <= expected_ms * 5U);
    PRINT("Clock: timer took %u ms, expected about %u ms",
            (unsigned)elapsed_ms, (unsigned)expected_ms);
    clk_report(rate_ok, "timer period matches the clock from clk_mngr_get_clk()");
}

static void gic_check_masking(timer_handle_t timer_handle, uint32_t id)
{
    uint64_t timeout = (read_counter_freq() * TIMER_MASK_TIMEOUT_US) /
            1000000ULL;
    uint64_t start;
    uint32_t i;
    bool pending = false;
    bool masked;
    bool arrived;

    PRINT("GIC: masking in a critical section (masks priority >= %u, "
            "timer priority %u)", (unsigned)configMAX_API_CALL_INTERRUPT_PRIORITY,
            (unsigned)GIC_INTERRUPT_PRIORITY_TIMER);
    flush_log();
    cb_count = 0U;
    cb_target = 1U;
    timer_set_period_us(timer_handle, TIMER_PERIODIC_US);
    timer_start(timer_handle);

    taskENTER_CRITICAL();
    start = read_counter();
    for (i = 0U; !pending && (i < TIMER_MASK_MAX_POLLS) &&
            ((read_counter() - start) < timeout); i++)
    {
        pending = spi_is_pending(id);
    }
    masked = (cb_count == 0U);
    taskEXIT_CRITICAL();

    arrived = osal_semaphore_wait(sem, TIMER_SETTLE_MS);
    PRINT("GIC: pending while masked %u, callbacks while masked %u, "
            "arrived after exit %u", (unsigned)pending,
            (unsigned)(masked ? 0U : cb_count), (unsigned)arrived);
    report(pending && masked,
            "timer interrupt pends but is not taken in critical section");
    report(arrived && (cb_count == 1U),
            "timer interrupt taken after leaving critical section");
}

/*
    Function: timer_task
*/
void timer_task(void)
{
    timer_handle_t timer_handle;
    BaseType_t l_ret_val;
    uint32_t id = (uint32_t)timer_intid[TIMER_INSTANCE];

    sem = osal_semaphore_create(&sem_mem);
    gic_pass_count = 0U;
    gic_fail_count = 0U;
    clk_pass_count = 0U;
    clk_fail_count = 0U;
    cb_count = 0U;
    cb_target = 1U;

    PRINT("Timer single shot usage example");
    flush_log();
    gic_check_distributor();

    timer_handle = timer_open(TIMER_INSTANCE);
    if (timer_handle == NULL)
    {
        ERROR("Failed to open timer");
        return;
    }
    timer_set_callback(timer_handle, timer_callback_sample, timer_handle);
    clk_check_get();
    flush_log();
    gic_check_config(id);
    flush_log();

    PRINT("Configuring the timer for 5 seconds");
    timer_set_period_us(timer_handle, TIMER_PERIOD_US);
    timer_start(timer_handle);

    PRINT("Waiting for timer callback ...");
    /*
     * Wait for the timer callback to be invoked.
     * Keep a 20 msec margin to receive the callback
     */
    l_ret_val = osal_semaphore_wait(sem, 5 * 1000 + 20);
    if (l_ret_val == pdTRUE)
    {
        PRINT("Timer callback received");
    }
    else
    {
        ERROR("Failed to get timer callback");
    }
    report(l_ret_val == pdTRUE, "timer interrupt arrived at the callback");
    gic_check_arrival(id);
    flush_log();

    gic_check_periodic(timer_handle, id);
    flush_log();

    gic_check_masking(timer_handle, id);
    flush_log();

    timer_close(timer_handle);
    report(!spi_is_enabled(id), "timer_close() disables the interrupt in GIC");
    PRINT("Timer example completed");

    print_summary("GIC", gic_pass_count, gic_fail_count);
    print_summary("Clock", clk_pass_count, clk_fail_count);
}
