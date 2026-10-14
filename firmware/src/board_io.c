/**
 * @file board_io.c
 * @brief Read configuration links at boot and disconnect unused MCU inputs.
 */

#include "monitor.h"

#include <errno.h>
#include <zephyr/drivers/gpio.h>
#include <hal/nrf_gpio.h>

static uint32_t boot_links;

/**
 * @brief Return the boot link snapshot; bits 0/1 indicate fitted Link 1/2.
 * @return Cached active-link bitmask; check board_io_init() for read errors.
 */
uint32_t board_io_links(void)
{
    return boot_links;
}

/**
 * @brief Read links once with pull-ups, then disable their buffers, pulls and sensing.
 * @return 0 on success, or the first GPIO configuration error; all pins are attempted.
 */
int board_io_init(void)
{
    const struct device *const port = DEVICE_DT_GET(DT_NODELABEL(gpio0));
    const gpio_pin_t unused[] = {2, 9, 10, 23, 24, 25, 28, 29};
    const struct gpio_dt_spec links[] = {
        GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), link1_gpios),
        GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), link2_gpios),
    };
    int first_error = 0;
    boot_links = 0;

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
        if (ret == 0) {
            /* Allow the pulled-up input to settle before capturing its boot state. */
            k_busy_wait(100);
            ret = gpio_pin_get_dt(&links[i]);
            if (ret > 0) { boot_links |= BIT(i); }
            if (ret >= 0) { ret = 0; }
        }
        if (first_error == 0) { first_error = ret; }
        /* Disconnect even if configuration or reading failed. */
        ret = gpio_pin_configure(port, links[i].pin, GPIO_DISCONNECTED);
        if (ret == 0) { nrf_gpio_cfg_default(links[i].pin); }
        if (first_error == 0) { first_error = ret; }
    }
    return first_error;
}
