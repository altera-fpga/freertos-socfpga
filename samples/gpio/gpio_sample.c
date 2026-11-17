/*
 * SPDX-FileCopyrightText: Copyright (C) 2025 Altera Corporation
 *
 * SPDX-License-Identifier: MIT-0
 *
 * Sample application for gpio
 */

/*
    File: GPIO Sample

    Sample Application for GPIO
*/

#include "FreeRTOS.h"
#include "FreeRTOSConfig.h"
#include "task.h"
#include "osal_log.h"
#include "socfpga_gpio.h"
#include "socfpga_gpio_reg.h"
#include "socfpga_defines.h"

/**
 * @defgroup gpio_sample GPIO
 * @ingroup samples
 *
 * Sample application for GPIO driver
 *
 * @details
 * @section gpio_desc Description
 * This sample application demonstrates the functionality of the GPIO driver
 * with human interaction. It configures a GPIO pin as an input connected to
 * a push button and another GPIO pin as an output connected to an LED.
 * When the user presses and holds the push button, the application detects
 * the input signal and turns on the LED. Releasing the button turns the LED off.
 * Before that loop, the sample drives the looped pins and checks each
 * configurable interrupt: rising, falling, level high, level low, and none.
 *
 * @section gpio_pre Prerequisites
 * - The GPIO pins used as input and output shall be set in respective macros
 * - The Arm Trusted Firmware (ATF) must configure the pinmux registers such that
 * the pins connected to the LED and push button are configured as GPIO.
 *
 * @section gpio_param Configurable Parameters
 * - The led pin can be configured in @c LED_PIN macro.
 * - The push button pin can be configured in @c PB_PIN macro.
 *
 * @section gpio_how_to How to Run
 * 1. Follow the common README instructions to build and flash the application.
 * 2. Run the application on the board.
 * 3. Output can be observed in the UART terminal.
 * 4. Press and hold the push button.
 * 5. Release the push button and repeat the step 4.
 *
 * @section gpio_result Expected Results
 * - Each interrupt mode prints pass, then the LED follows the button.
 */

#define GPIO_IRQ_WAIT_MS    50U

static volatile uint32_t gpio_irq_count;
static volatile uint8_t gpio_irq_state;

static void gpio_irq_callback(uint8_t state, void *param)
{
    gpio_int_t none = GPIO_INT_NONE;

    gpio_irq_state = state;
    gpio_irq_count++;
    /*
     * Level interrupts stay pending while the pin holds the level.
     * Stop this one so the task can continue to the next mode.
     */
    if (param != NULL)
    {
        (void)gpio_ioctl((gpio_handle_t)param, SET_GPIO_INT, &none);
    }
}

static bool gpio_wait_irq(uint32_t baseline)
{
    uint32_t waited = 0U;

    while ((gpio_irq_count == baseline) && (waited < GPIO_IRQ_WAIT_MS))
    {
        osal_task_delay(1);
        waited++;
    }
    return (gpio_irq_count != baseline);
}

static const char *gpio_int_name(gpio_int_t type)
{
    switch (type)
    {
        case GPIO_INT_RISING:
            return "rising";
        case GPIO_INT_FALLING:
            return "falling";
        case GPIO_INT_HIGH:
            return "level high";
        case GPIO_INT_LOW:
            return "level low";
        case GPIO_INT_NONE:
            return "none";
        default:
            return "unknown";
    }
}

/*
 * Drive the output from idle to active and expect one interrupt of this type.
 * GPIO_INT_NONE expects the toggle to produce no interrupt.
 */
static int gpio_check_interrupt(gpio_handle_t input, gpio_handle_t output,
        gpio_int_t type, uint8_t idle, uint8_t active)
{
    gpio_int_t configured = type;
    gpio_int_t readback = GPIO_INT_NONE;
    uint32_t baseline;
    int ret;

    ret = gpio_write_sync(output, idle);
    if (ret != 0)
    {
        ERROR("Failed to drive the GPIO output");
        return ret;
    }
    osal_task_delay(1);

    gpio_irq_count = 0U;
    ret = gpio_ioctl(input, SET_GPIO_INT, &configured);
    if (ret != 0)
    {
        ERROR("Failed to set %s interrupt", gpio_int_name(type));
        return ret;
    }
    ret = gpio_ioctl(input, GET_GPIO_INT, &readback);
    if ((ret != 0) || (readback != type))
    {
        ERROR("%s interrupt readback mismatch", gpio_int_name(type));
        return -1;
    }

    osal_task_delay(2);
    if ((type != GPIO_INT_NONE) && (gpio_irq_count != 0U))
    {
        ERROR("%s interrupt fired before the pin changed", gpio_int_name(type));
        configured = GPIO_INT_NONE;
        (void)gpio_ioctl(input, SET_GPIO_INT, &configured);
        return -1;
    }

    baseline = gpio_irq_count;
    ret = gpio_write_sync(output, active);
    if (ret != 0)
    {
        ERROR("Failed to drive the GPIO output");
        return ret;
    }

    if (type == GPIO_INT_NONE)
    {
        osal_task_delay(GPIO_IRQ_WAIT_MS);
        if (gpio_irq_count != baseline)
        {
            ERROR("Interrupt fired while interrupts are disabled");
            return -1;
        }
        PRINT("none: no interrupt, pass");
        return 0;
    }

    if (gpio_wait_irq(baseline) == false)
    {
        ERROR("No %s interrupt", gpio_int_name(type));
        configured = GPIO_INT_NONE;
        (void)gpio_ioctl(input, SET_GPIO_INT, &configured);
        return -1;
    }

    PRINT("%s interrupt fired, pin state %u, pass", gpio_int_name(type),
            (unsigned)gpio_irq_state);
    return 0;
}

static int gpio_test_interrupts(gpio_handle_t input, gpio_handle_t output)
{
    int failed = 0;

    PRINT("Testing configurable GPIO interrupts");
    gpio_set_callback(input, gpio_irq_callback, input);

    if (gpio_check_interrupt(input, output, GPIO_INT_RISING, 0U, 1U) != 0)
    {
        failed++;
    }
    if (gpio_check_interrupt(input, output, GPIO_INT_FALLING, 1U, 0U) != 0)
    {
        failed++;
    }
    if (gpio_check_interrupt(input, output, GPIO_INT_HIGH, 0U, 1U) != 0)
    {
        failed++;
    }
    if (gpio_check_interrupt(input, output, GPIO_INT_LOW, 1U, 0U) != 0)
    {
        failed++;
    }
    if (gpio_check_interrupt(input, output, GPIO_INT_NONE, 0U, 1U) != 0)
    {
        failed++;
    }

    if (failed == 0)
    {
        PRINT("GPIO interrupt test passed");
    }
    else
    {
        ERROR("GPIO interrupt test failed %d mode(s)", failed);
    }

    return failed;
}

/* Test configurations */

/*PIN5 & PIN6 connected together via loopback mechanism in simics model */
#define PB_PIN         GPIO1_PIN6
#define LED_PIN        GPIO1_PIN5
#define PINMUX_GPIO    (0x08U)
#define PINMUX_MASK    (0x0FU)

/*
    Function: is_pin_gpio

    Check if the pin is configured as gpio in pinmux
*/

static bool is_pin_gpio(uint8_t pin)
{
    uint32_t val;
    val = RD_REG32(PINMUX_REG(pin));
    val &= PINMUX_MASK;
    return (val == PINMUX_GPIO);
}

/*
    Function: config_pinmux

    Configure the pin as gpio in pinmux
*/

static void config_pinmux(uint8_t pin)
{
    uint32_t reg_val;
    if (is_pin_gpio(pin) == false)
    {
        PRINT("Configuring pinmux reg for pin %u", (unsigned)pin);
        /* Change pin functionality to gpio */
        reg_val = RD_REG32(PINMUX_REG(pin));
        reg_val = (reg_val & ~PINMUX_MASK) | PINMUX_GPIO;
        WR_REG32(PINMUX_REG(pin), reg_val);
    }
}

/*
    Function: gpio_task

    Open GPIO pins and configure them. Write back the received push button
    state to the led.
*/
void gpio_task(void)
{
    uint8_t val;
    gpio_handle_t led;
    gpio_handle_t pushbtn;
    int led_config;
    int btn_config;
    int ret;
    uint8_t is_button_pressed = 0;

    PRINT("GPIO sample application");

    /* open the GPIO pins for push button and LED */

    PRINT("Opening and configuring the GPIO pins ...");

    config_pinmux(LED_PIN);
    led = gpio_open(LED_PIN);

    config_pinmux(PB_PIN);
    pushbtn = gpio_open(PB_PIN);

    if ((led == NULL) || (pushbtn == NULL))
    {
        ERROR("Unable to open the gpio pins");
        return;
    }

    /* Configure the LED pin as output */
    led_config = GPIO_DIR_OUT;
    ret = gpio_ioctl(led, SET_GPIO_DIR, &led_config);

    if ((ret != 0))
    {
        ERROR("Configuring the gpio pin failed");
        gpio_close(led);
        return;
    }

    /* Configure the Push button pin as output */
    btn_config = GPIO_DIR_IN;
    ret = gpio_ioctl(pushbtn, SET_GPIO_DIR, &btn_config);
    if ((ret != 0))
    {
        ERROR("Configuring the gpio pin failed");
        gpio_close(pushbtn);
        return;
    }

    PRINT("Done.");

    (void)gpio_test_interrupts(pushbtn, led);
    (void)gpio_write_sync(led, 0U);

    PRINT("Hold / release the push button. Verify the push button state"
            " is reflected on the LED");

    /* Continuously read the push button and write the state to the LED pin */
    while (true)
    {
        gpio_read_sync(pushbtn, &val);
        if (val == 0U)
        {
            is_button_pressed = 1;
            PRINT("Button Pressed");
            gpio_write_sync(led, 1);
        }
        else
        {
            if (is_button_pressed == 1)
            {
                PRINT("Button Released");
                is_button_pressed = 0;
            }
            gpio_write_sync(led, 0);
        }
        osal_task_delay(10);
    }
}
