#include "monitor.h"

#include <errno.h>
#include <zephyr/drivers/gpio.h>

static const struct gpio_dt_spec channels[] = {
    GPIO_DT_SPEC_GET(DT_NODELABEL(user_rgb_red), gpios),
    GPIO_DT_SPEC_GET(DT_NODELABEL(user_rgb_green), gpios),
    GPIO_DT_SPEC_GET(DT_NODELABEL(user_rgb_blue), gpios),
};
static bool initialized;

int monitor_rgb_init(void)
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

int monitor_rgb_set(bool red, bool green, bool blue)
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
