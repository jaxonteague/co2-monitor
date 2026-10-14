/**
 * @file status_rgb.c
 * @brief Control the MCU-driven D7 status RGB LED with boolean channels; initialize it off for
 * future status or BLE use.
 */

#include "monitor.h"

#include <errno.h>
#include <zephyr/drivers/gpio.h>

static const struct gpio_dt_spec red_led = GPIO_DT_SPEC_GET(DT_NODELABEL(status_rgb_red), gpios);
static const struct gpio_dt_spec green_led = GPIO_DT_SPEC_GET(DT_NODELABEL(status_rgb_green), gpios);
static const struct gpio_dt_spec blue_led = GPIO_DT_SPEC_GET(DT_NODELABEL(status_rgb_blue), gpios);
static bool initialized;

/**
 * @brief Configure D7 status RGB GPIOs as inactive outputs and mark the module ready.
 *
 * @return 0 after all channels are configured off, or a negative GPIO/readiness error.
 */
int status_rgb_init(void)
{
    initialized = false;
    if (!gpio_is_ready_dt(&red_led) || !gpio_is_ready_dt(&green_led) ||
        !gpio_is_ready_dt(&blue_led)) { return -ENODEV; }

    int ret = gpio_pin_configure_dt(&red_led, GPIO_OUTPUT_INACTIVE);
    if (ret == 0) { ret = gpio_pin_configure_dt(&green_led, GPIO_OUTPUT_INACTIVE); }
    if (ret == 0) { ret = gpio_pin_configure_dt(&blue_led, GPIO_OUTPUT_INACTIVE); }
    initialized = ret == 0;
    return ret;
}

/**
 * @brief Set D7 red, green, and blue channels independently without PWM or a blinking policy.
 *
 * @param red true turns the red channel on; false turns it off.
 * @param green true turns the green channel on; false turns it off.
 * @param blue true turns the blue channel on; false turns it off.
 *
 * @return 0 on success, or a negative error; earlier channels may already be changed if a later
 * write fails.
 */
int status_rgb_set(bool red, bool green, bool blue)
{
    if (!initialized) { return -ENODEV; }

    int ret = gpio_pin_set_dt(&red_led, red);
    if (ret != 0) { return ret; }
    ret = gpio_pin_set_dt(&green_led, green);
    if (ret != 0) { return ret; }
    return gpio_pin_set_dt(&blue_led, blue);
}
