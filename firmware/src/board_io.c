/**
 * @file board_io.c
 * @brief Disconnect unused MCU pins and configure the grounded link inputs with pull-ups.
 */

#include "monitor.h"

#include <errno.h>
#include <zephyr/drivers/gpio.h>
#include <hal/nrf_gpio.h>

/**
 * @brief Disable unused pin buffers, outputs, pulls and sensing, then enable link input pull-ups.
 * @return 0 on success, or the first GPIO configuration error; all pins are attempted.
 */
int monitor_board_io_init(void)
{
    const struct device *const port = DEVICE_DT_GET(DT_NODELABEL(gpio0));
    const gpio_pin_t unused[] = {2, 9, 10, 23, 24, 25, 28, 29};
    const struct gpio_dt_spec links[] = {
        GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), link1_gpios),
        GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), link2_gpios),
    };
    int first_error = 0;

    if (!device_is_ready(port)) { return -ENODEV; }
    for (size_t i = 0; i < ARRAY_SIZE(unused); i++) {
        /* Release any driver ownership, then explicitly program PIN_CNF.
         * nrfx uninit skips pins it has never owned, so do not rely on it
         * alone to restore an unused pin's hardware state.
         */
        int ret = gpio_pin_configure(port, unused[i], GPIO_DISCONNECTED);
        if (ret == 0) { nrf_gpio_cfg_default(unused[i]); }
        if (first_error == 0) { first_error = ret; }
    }
    for (size_t i = 0; i < ARRAY_SIZE(links); i++) {
        int ret = gpio_pin_configure_dt(&links[i], GPIO_INPUT);
        if (first_error == 0) { first_error = ret; }
    }
    return first_error;
}
