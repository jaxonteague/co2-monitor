/**
 * @file status_rgb.c
 * @brief Control the MCU-driven D7 status RGB LED with boolean channels; initialize it off for
 * future status or BLE use.
 */

#include "monitor.h"

#include <errno.h>
#include <zephyr/drivers/gpio.h>

static const struct gpio_dt_spec channels[] = {
    GPIO_DT_SPEC_GET(DT_NODELABEL(status_rgb_red), gpios),
    GPIO_DT_SPEC_GET(DT_NODELABEL(status_rgb_green), gpios),
    GPIO_DT_SPEC_GET(DT_NODELABEL(status_rgb_blue), gpios),
};
static bool initialized;

/**
 * @brief Configure D7 status RGB GPIOs as inactive outputs and mark the module ready.
 *
 * @return 0 after all channels are configured off, or a negative GPIO/readiness error.
 */
int monitor_status_rgb_init(void)
{
    initialized = false;
    for (size_t i = 0; i < ARRAY_SIZE(channels); ++i) {
        if (!gpio_is_ready_dt(&channels[i])) {
            return -ENODEV;
        }
        int ret = gpio_pin_configure_dt(&channels[i], GPIO_OUTPUT_INACTIVE);
        if (ret != 0) {
            return ret;
        }
    }
    initialized = true;
    return 0;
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
int monitor_status_rgb_set(bool red, bool green, bool blue)
{
    if (!initialized) {
        return -ENODEV;
    }
    const bool enabled[] = {red, green, blue};
    for (size_t i = 0; i < ARRAY_SIZE(channels); ++i) {
        int ret = gpio_pin_set_dt(&channels[i], enabled[i]);
        if (ret != 0) {
            return ret;
        }
    }
    return 0;
}
