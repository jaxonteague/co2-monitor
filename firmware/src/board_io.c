/**
 * @file board_io.c
 * @brief Manage board GPIOs: boot links, low-power pin states, D7 RGB, user button and debug TP.
 */

#include "board_io.h"
#include "events.h"

#include <errno.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>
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
    /* Button is enabled separately; debug TP stays disconnected until explicitly enabled. */
    const gpio_pin_t unused[] = {2, 9, 10, 20, 23, 24, 25, 28, 29};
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
static struct gpio_callback button_callback;
static atomic_t conditioning_request;
/* Work handlers run serially on the system workqueue; the ISR only schedules debounce. */
static bool button_pressed;
static bool button_hold_fired;
#define USER_BUTTON_DEBOUNCE_MS 30U

/** @brief Check a debounced press at its hold deadline and notify the application once. */
static void button_hold(struct k_work *work)
{
    ARG_UNUSED(work);
    if (button_pressed && !button_hold_fired && gpio_pin_get_dt(&button) == 1) {
        button_hold_fired = true;
        atomic_set(&conditioning_request, 1);
        events_notify();
    }
}
K_WORK_DELAYABLE_DEFINE(button_hold_work, button_hold);

/** @brief Debounce an edge, starting or cancelling the one-shot hold timer. */
static void button_debounce(struct k_work *work)
{
    ARG_UNUSED(work);
    int pressed = gpio_pin_get_dt(&button);
    if (pressed < 0) {
        button_pressed = false;
        (void)k_work_cancel_delayable(&button_hold_work);
        return;
    }
    if (pressed == 1 && !button_pressed) {
        button_pressed = true;
        button_hold_fired = false;
        (void)k_work_reschedule(&button_hold_work, K_MSEC(USER_BUTTON_HOLD_MS));
    } else if (pressed == 0) {
        button_pressed = false;
        button_hold_fired = false;
        (void)k_work_cancel_delayable(&button_hold_work);
    }
}
K_WORK_DELAYABLE_DEFINE(button_debounce_work, button_debounce);

/** @brief Defer both button edges to debounce work; no GPIO polling loop is used. */
static void button_edge(const struct device *dev, struct gpio_callback *cb, uint32_t pins)
{
    ARG_UNUSED(dev);
    ARG_UNUSED(cb);
    ARG_UNUSED(pins);
    (void)k_work_reschedule(&button_debounce_work, K_MSEC(USER_BUTTON_DEBOUNCE_MS));
}

/**
 * @brief Enable the button input and PORT/SENSE wake interrupt without an internal pull-up.
 * @return 0 on success, or a negative GPIO error.
 */
int user_button_init(void)
{
    if (button_enabled) { return 0; }
    if (!gpio_is_ready_dt(&button)) { return -ENODEV; }
    int ret = gpio_pin_configure_dt(&button, GPIO_INPUT);
    if (ret != 0) { return ret; }
    gpio_init_callback(&button_callback, button_edge, BIT(button.pin));
    ret = gpio_add_callback(button.port, &button_callback);
    if (ret != 0) { return ret; }
    ret = gpio_pin_interrupt_configure_dt(&button, GPIO_INT_EDGE_BOTH);
    if (ret != 0) {
        (void)gpio_remove_callback(button.port, &button_callback);
        return ret;
    }
    button_enabled = true;
    /* Handle a button already held at boot using the same debounce path. */
    (void)k_work_reschedule(&button_debounce_work, K_MSEC(USER_BUTTON_DEBOUNCE_MS));
    return ret;
}

/** @brief Atomically consume the long-hold event produced by the workqueue. */
bool user_button_take_conditioning_request(void)
{
    return atomic_set(&conditioning_request, 0) != 0;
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
    if (!button_enabled) { return 0; }
    int ret = gpio_pin_interrupt_configure_dt(&button, GPIO_INT_DISABLE);
    if (ret != 0) { return ret; }
    (void)gpio_remove_callback(button.port, &button_callback);
    struct k_work_sync debounce_sync, hold_sync;
    (void)k_work_cancel_delayable_sync(&button_debounce_work, &debounce_sync);
    (void)k_work_cancel_delayable_sync(&button_hold_work, &hold_sync);
    button_pressed = false;
    button_hold_fired = false;
    atomic_clear(&conditioning_request);
    ret = gpio_pin_configure(button.port, button.pin, GPIO_DISCONNECTED);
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
