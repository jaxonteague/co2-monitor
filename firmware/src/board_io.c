/**
 * @file board_io.c
 * @brief Manage board GPIOs: boot links, low-power pin states, D7 RGB, user button and debug TP.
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
    /* Button and debug TP remain disconnected until their templates are enabled. */
    const gpio_pin_t unused[] = {2, 9, 10, 20, 22, 23, 24, 25, 28, 29};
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

static const struct gpio_dt_spec button =
    GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), user_button_gpios);
static bool button_enabled;

/**
 * @brief Enable the button input without an internal pull-up or interrupt.
 * @return 0 on success, or a negative GPIO error.
 */
int user_button_init(void)
{
    if (!gpio_is_ready_dt(&button)) { return -ENODEV; }
    int ret = gpio_pin_configure_dt(&button, GPIO_INPUT);
    if (ret == 0) { button_enabled = true; }
    return ret;
}

/**
 * @brief Read the active-low input as a logical pressed state without debounce.
 * @return 1 when pressed, 0 when released, or a negative GPIO/readiness error.
 */
int user_button_read(void)
{
    if (!button_enabled) { return -EACCES; }
    return gpio_pin_get_dt(&button);
}

/**
 * @brief Return the button to its disconnected boot state.
 * @return 0 on success, or a negative GPIO error.
 */
int user_button_disable(void)
{
    if (!gpio_is_ready_dt(&button)) { return -ENODEV; }
    int ret = gpio_pin_configure(button.port, button.pin, GPIO_DISCONNECTED);
    if (ret == 0) { button_enabled = false; }
    return ret;
}

static const struct gpio_dt_spec testpoint =
    GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), debug_testpoint_gpios);
static bool testpoint_enabled;

/**
 * @brief Enable the test point output at LOW without assigning any automatic activity.
 * @return 0 on success, or a negative GPIO error.
 */
int debug_testpoint_init(void)
{
    if (!gpio_is_ready_dt(&testpoint)) { return -ENODEV; }
    int ret = gpio_pin_configure_dt(&testpoint, GPIO_OUTPUT_INACTIVE);
    if (ret == 0) { testpoint_enabled = true; }
    return ret;
}

/**
 * @brief Set the enabled test point output level.
 * @param high true drives HIGH, false drives LOW.
 * @return 0 on success, or a negative GPIO/readiness error.
 */
int debug_testpoint_set(bool high)
{
    if (!testpoint_enabled) { return -EACCES; }
    return gpio_pin_set_dt(&testpoint, high);
}

/**
 * @brief Disconnect the test point output, input buffer, pulls and sensing.
 * @return 0 on success, or a negative GPIO error.
 */
int debug_testpoint_disable(void)
{
    if (!gpio_is_ready_dt(&testpoint)) { return -ENODEV; }
    int ret = gpio_pin_configure(testpoint.port, testpoint.pin, GPIO_DISCONNECTED);
    if (ret == 0) { testpoint_enabled = false; }
    return ret;
}

static const struct gpio_dt_spec red_led = GPIO_DT_SPEC_GET(DT_NODELABEL(status_rgb_red), gpios);
static const struct gpio_dt_spec green_led = GPIO_DT_SPEC_GET(DT_NODELABEL(status_rgb_green), gpios);
static const struct gpio_dt_spec blue_led = GPIO_DT_SPEC_GET(DT_NODELABEL(status_rgb_blue), gpios);
static bool rgb_initialized;

/**
 * @brief Configure D7 status RGB GPIOs as inactive outputs and mark the module ready.
 *
 * @return 0 after all channels are configured off, or a negative GPIO/readiness error.
 */
int status_rgb_init(void)
{
    rgb_initialized = false;
    if (!gpio_is_ready_dt(&red_led) || !gpio_is_ready_dt(&green_led) ||
        !gpio_is_ready_dt(&blue_led)) { return -ENODEV; }

    int ret = gpio_pin_configure_dt(&red_led, GPIO_OUTPUT_INACTIVE);
    if (ret == 0) { ret = gpio_pin_configure_dt(&green_led, GPIO_OUTPUT_INACTIVE); }
    if (ret == 0) { ret = gpio_pin_configure_dt(&blue_led, GPIO_OUTPUT_INACTIVE); }
    rgb_initialized = ret == 0;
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
    if (!rgb_initialized) { return -ENODEV; }

    int ret = gpio_pin_set_dt(&red_led, red);
    if (ret != 0) { return ret; }
    ret = gpio_pin_set_dt(&green_led, green);
    if (ret != 0) { return ret; }
    return gpio_pin_set_dt(&blue_led, blue);
}
