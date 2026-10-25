/**
 * @file power.c
 * @brief Configure the nPM1300 charger and wake signals, read battery and USB status, and
 * provide a rough voltage-based charge estimate.
 */

#include "monitor.h"

#include <errno.h>
#include <zephyr/device.h>
#include <zephyr/drivers/led.h>
#include <zephyr/drivers/regulator.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/drivers/sensor/npm13xx_charger.h>
#include <zephyr/drivers/mfd/npm13xx.h>
#include <zephyr/dt-bindings/gpio/nordic-npm13xx-gpio.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/util.h>

/* The PMIC's 7-bit I2C device address comes from the pmic devicetree node.
 * These constants identify register blocks and offsets inside that device.
 */
#define NPM1300_BUCK_BASE 0x04U
#define NPM1300_BUCK1_ENABLE_CLEAR 0x01U
#define NPM1300_GPIO_BASE 0x06U
#define NPM1300_GPIO0_PULL_UP 0x0AU
#define NPM1300_GPIO0_PULL_DOWN 0x0FU
#define NPM1300_LOAD_SWITCH_BASE 0x08U
#define NPM1300_LOAD_SWITCH1_CLEAR 0x01U
#define NPM1300_LOAD_SWITCH2_CLEAR 0x03U
#define NPM1300_POWER_FAIL_BASE 0x09U
#define NPM1300_POWER_FAIL_CONFIG 0x00U

/* Generic rested-cell OCV approximation, not a profile for the fitted INR14500-120.
 * Intermediate points: Analog Devices, "Characterizing a Lithium-Ion (Li+) Cell
 * for Use with an Open-Circuit-Voltage (OCV) Based Fuel Gauge", Table 1, rounded
 * to millivolts. Endpoints retain this application's 3.3V empty / 4.2V full range.
 * https://www.analog.com/en/resources/design-notes/characterizing-a-lithiumion-li-cell-for-use-with-an-opencircuitvoltage-ocv-based-fuel-gauge.html
 * Only the displayed estimate uses this table; charger/protection settings do not.
 */
static const struct battery_voltage_point {
    uint16_t voltage_mv;
    uint8_t percent;
} battery_voltage_curve[] = {
    {3300,   0},
    {3675,   5},
    {3687,  10},
    {3710,  15},
    {3741,  20},
    {3762,  25},
    {3775,  30},
    {3784,  35},
    {3793,  40},
    {3806,  45},
    {3821,  50},
    {3841,  55},
    {3884,  60},
    {3918,  65},
    {3945,  70},
    {3975,  75},
    {4008,  80},
    {4045,  85},
    {4086,  90},
    {4129,  95},
    {4200, 100},
};

static atomic_t power_events;
#if defined(CONFIG_REGULATOR_NPM13XX) && DT_NODE_HAS_STATUS(DT_NODELABEL(epaper_supply), okay)
static const struct device *const epaper_supply = DEVICE_DT_GET(DT_NODELABEL(epaper_supply));
static const struct device *const unused_buck = DEVICE_DT_GET(DT_NODELABEL(unused_buck1));
static const struct device *const unused_ldsw = DEVICE_DT_GET(DT_NODELABEL(unused_ldsw1));
static bool epaper_supply_enabled;
static bool idle_power_ready;
#endif
#if defined(CONFIG_MFD_NPM13XX) && DT_NODE_HAS_STATUS(DT_NODELABEL(pmic), okay)
static const struct device *const pmic = DEVICE_DT_GET(DT_NODELABEL(pmic));
static const struct device *const pmic_gpio = DEVICE_DT_GET(DT_NODELABEL(pmic_gpio));
static const struct gpio_dt_spec warning_pin = GPIO_DT_SPEC_GET(DT_NODELABEL(monitor_signals), plw_gpios);
static struct gpio_callback pmic_callback;
static struct gpio_callback warning_callback;
static bool warning_ready;

/**
 * @brief Record deferred nPM1300 USB or charger events and wake the main thread.
 *
 * @param dev Device supplied by the callback.
 * @param cb Callback registration supplied by the GPIO/MFD driver; unused by this handler.
 * @param pins Driver event bitmask, or host GPIO pins that triggered the callback.
 */
static void on_pmic_event(const struct device *dev, struct gpio_callback *cb, uint32_t pins)
{
    ARG_UNUSED(dev);
    ARG_UNUSED(cb);
    uint32_t events = 0;
    if (pins & (BIT(NPM13XX_EVENT_VBUS_DETECTED) | BIT(NPM13XX_EVENT_VBUS_REMOVED))) {
        events |= MONITOR_POWER_EVENT_USB;
    }
    if (pins & (BIT(NPM13XX_EVENT_CHG_COMPLETED) | BIT(NPM13XX_EVENT_CHG_ERROR))) {
        events |= MONITOR_POWER_EVENT_CHARGER;
    }
    atomic_or(&power_events, events);
    events_notify();
}

/**
 * @brief Signal a power-warning GPIO edge from interrupt context without performing I2C or UART
 * work.
 *
 * @param dev Device supplied by the callback.
 * @param cb Callback registration supplied by the GPIO/MFD driver; unused by this handler.
 * @param pins Driver event bitmask, or host GPIO pins that triggered the callback.
 */
static void on_warning(const struct device *dev, struct gpio_callback *cb, uint32_t pins)
{
    ARG_UNUSED(dev);
    ARG_UNUSED(cb);
    ARG_UNUSED(pins);
    /* No I2C or UART transactions in this imminent-power-loss ISR. */
    atomic_or(&power_events, MONITOR_POWER_EVENT_WARNING);
    events_notify();
}

/**
 * @brief Configure the PMIC power-loss output and host interrupt while preserving the VSYS
 * threshold.
 *
 * @return 0 on success, or a negative GPIO or PMIC communication error.
 */
static int setup_power_warning(void)
{
    if (!device_is_ready(pmic_gpio) || !gpio_is_ready_dt(&warning_pin)) { return -ENODEV; }
    int ret = gpio_pin_configure_dt(&warning_pin, GPIO_INPUT);
    if (ret != 0) { return ret; }
    gpio_init_callback(&warning_callback, on_warning, BIT(warning_pin.pin));
    ret = gpio_add_callback(warning_pin.port, &warning_callback);
    if (ret != 0) { return ret; }
    ret = gpio_pin_interrupt_configure_dt(&warning_pin, GPIO_INT_EDGE_BOTH);
    if (ret != 0) { return ret; }
    ret = gpio_pin_configure(pmic_gpio, 1, NPM13XX_GPIO_PWRLOSSWARN_ON);
    if (ret != 0) { return ret; }
    /* POFCONFIG: enable active-high warning; preserve the existing VSYS
     * threshold (reset default 2.8V). Raising it could reset the PMIC. */
    ret = mfd_npm13xx_reg_update(pmic, NPM1300_POWER_FAIL_BASE, NPM1300_POWER_FAIL_CONFIG,
                                BIT(0) | BIT(1), BIT(0) | BIT(1));
    warning_ready = ret == 0;
    return ret;
}
#endif

/**
 * @brief Keep unused supplies off and eliminate floating PMIC GPIO3/4 inputs.
 * @return 0 on success, or the first setup error; every shutdown operation is attempted.
 */
int power_idle_init(void)
{
#if defined(CONFIG_REGULATOR_NPM13XX) && DT_NODE_HAS_STATUS(DT_NODELABEL(epaper_supply), okay)
    if (!device_is_ready(pmic) || !device_is_ready(pmic_gpio) ||
        !device_is_ready(unused_buck) || !device_is_ready(unused_ldsw) ||
        !device_is_ready(epaper_supply)) { return -ENODEV; }
    int first_error = 0;
    for (gpio_pin_t pin = 3; pin <= 4; pin++) {
        /* Unconnected pins: fixed low, no pulls, no debounce or event-input mode. */
        int ret = gpio_pin_configure(pmic_gpio, pin, GPIO_OUTPUT_INACTIVE);
        if (first_error == 0) { first_error = ret; }
    }
    /* DT boot-off initializes regulator reference counts and clears GPIO control
     * routing. Issue OFF tasks as well, including after MCU-only resets, rather
     * than depending on PMIC reset defaults or regulator reference counts.
     * BUCK1ENCLR = 0x0401; LDSW1ENCLR = 0x0801; LDSW2ENCLR = 0x0803.
     * Never disable BUCK2.
     */
    int ret = mfd_npm13xx_reg_write(pmic, NPM1300_BUCK_BASE, NPM1300_BUCK1_ENABLE_CLEAR, 1);
    if (first_error == 0) { first_error = ret; }
    ret = mfd_npm13xx_reg_write(pmic, NPM1300_LOAD_SWITCH_BASE, NPM1300_LOAD_SWITCH1_CLEAR, 1);
    if (first_error == 0) { first_error = ret; }
    ret = mfd_npm13xx_reg_write(pmic, NPM1300_LOAD_SWITCH_BASE, NPM1300_LOAD_SWITCH2_CLEAR, 1);
    if (first_error == 0) { first_error = ret; }
    epaper_supply_enabled = false;
    idle_power_ready = first_error == 0;
    return first_error;
#else
    return -ENOTSUP;
#endif
}

/**
 * @brief Enable or disable the epaper load switch without accumulating regulator references.
 * @param enabled Requested EINK_3V supply state; repeated requests are harmless.
 * @return 0 on success, or a negative readiness/driver error.
 */
int epaper_power_set(bool enabled)
{
#if defined(CONFIG_REGULATOR_NPM13XX) && DT_NODE_HAS_STATUS(DT_NODELABEL(epaper_supply), okay)
    if (!idle_power_ready) { return -ENODEV; }
    if (enabled == epaper_supply_enabled) { return 0; }
    int ret = enabled ? regulator_enable(epaper_supply) : regulator_disable(epaper_supply);
    if (ret == 0) { epaper_supply_enabled = enabled; }
    return ret;
#else
    ARG_UNUSED(enabled);
    return -ENOTSUP;
#endif
}

/**
 * @brief Configure the power-warning signal and register USB/charger interrupt callbacks.
 *
 * @param warning_error Output for power-loss-warning setup, independent of IRQ registration.
 *
 * @return 0 if IRQ registration succeeds, or a negative error. Warning setup has its own output
 * status.
 */
int power_interrupts_init(int *warning_error)
{
    if (warning_error == NULL) { return -EINVAL; }
    *warning_error = -ENOTSUP;
#if defined(CONFIG_MFD_NPM13XX) && DT_NODE_HAS_STATUS(DT_NODELABEL(pmic), okay)
    if (!device_is_ready(pmic)) { return -ENODEV; }
    *warning_error = setup_power_warning();
    /* MFD init sets GPIO0 mode to IRQ; clear its default weak pulls. */
    int ret = mfd_npm13xx_reg_write(pmic, NPM1300_GPIO_BASE, NPM1300_GPIO0_PULL_UP, 0);
    if (ret != 0) { return ret; }
    ret = mfd_npm13xx_reg_write(pmic, NPM1300_GPIO_BASE, NPM1300_GPIO0_PULL_DOWN, 0);
    if (ret != 0) { return ret; }
    gpio_init_callback(&pmic_callback, on_pmic_event,
        BIT(NPM13XX_EVENT_VBUS_DETECTED) | BIT(NPM13XX_EVENT_VBUS_REMOVED) |
        BIT(NPM13XX_EVENT_CHG_COMPLETED) | BIT(NPM13XX_EVENT_CHG_ERROR));
    return mfd_npm13xx_add_callback(pmic, &pmic_callback);
#else
    return -ENOTSUP;
#endif
}

/**
 * @brief Atomically retrieve and clear accumulated power-event flags.
 *
 * @return Bitmask of MONITOR_POWER_EVENT_* flags received since the previous call.
 */
uint32_t power_take_events(void)
{
    return (uint32_t)atomic_set(&power_events, 0);
}

/**
 * @brief Read the live power-loss-warning GPIO when warning setup succeeded.
 *
 * @return true only when warning setup succeeded and the GPIO is currently active.
 */
bool power_warning_active(void)
{
#if defined(CONFIG_MFD_NPM13XX) && DT_NODE_HAS_STATUS(DT_NODELABEL(pmic), okay)
    return warning_ready && gpio_pin_get_dt(&warning_pin) > 0;
#else
    return false;
#endif
}

#if defined(CONFIG_NPM13XX_CHARGER) && DT_NODE_HAS_STATUS(DT_NODELABEL(charger), okay)
static const struct device *const charger = DEVICE_DT_GET(DT_NODELABEL(charger));
static int power_setup_error = -ENODEV;
#endif

/**
 * @brief Estimate charge using a generic voltage lookup curve with integer interpolation.
 *
 * @param voltage_mv Battery terminal voltage in millivolts.
 *
 * @return Approximate percentage clamped to 0..100; not a calibrated fuel-gauge result.
 */
uint8_t power_battery_rough_percent(int32_t voltage_mv)
{
    const size_t last = ARRAY_SIZE(battery_voltage_curve) - 1;
    if (voltage_mv <= battery_voltage_curve[0].voltage_mv) { return 0; }
    if (voltage_mv >= battery_voltage_curve[last].voltage_mv) { return 100; }
    for (size_t i = 1; i <= last; i++) {
        const struct battery_voltage_point *lower = &battery_voltage_curve[i - 1];
        const struct battery_voltage_point *upper = &battery_voltage_curve[i];
        if (voltage_mv <= upper->voltage_mv) {
            int32_t rise = (voltage_mv - lower->voltage_mv) *
                           (upper->percent - lower->percent);
            return lower->percent + rise / (upper->voltage_mv - lower->voltage_mv);
        }
    }
    return 100;
}

/**
 * @brief Apply confirmed charger enable settings and keep the PMIC-driven blue LED off.
 *
 * @return 0 on successful setup, or a negative device, charger, or LED-driver error.
 */
int power_init(void)
{
#if defined(CONFIG_NPM13XX_CHARGER) && DT_NODE_HAS_STATUS(DT_NODELABEL(charger), okay)
    if (!device_is_ready(charger)) { return -ENODEV; }
#if defined(CONFIG_LED_NPM13XX) && DT_NODE_HAS_STATUS(DT_NODELABEL(pmic_leds), okay)
    const struct device *const leds = DEVICE_DT_GET(DT_NODELABEL(pmic_leds));
    if (!device_is_ready(leds)) { return -ENODEV; }
    /* Clear blue even after an MCU-only reset; green/red stay PMIC-controlled. */
    power_setup_error = led_off(leds, 0);
    if (power_setup_error != 0) { return power_setup_error; }
#endif
    /* User-selected cell settings: 4.2V / 240mA, terminating at 10% (24mA).
     * USB input starts at 100mA until source capability is checked below.
     */
    const struct sensor_value enabled = {.val1 = 1};
    power_setup_error = sensor_attr_set(charger, SENSOR_CHAN_GAUGE_DESIRED_CHARGING_CURRENT,
                                        SENSOR_ATTR_CONFIGURATION, &enabled);
    return power_setup_error;
#else
    return -ENOTSUP;
#endif
}

/**
 * @brief Query USB power presence through the nPM1300, defaulting the output to false on failure.
 *
 * @param present Output for whether USB power is present; must not be null.
 *
 * @return 0 if USB status was read, or a negative error; present remains false on failure.
 */
int power_usb_present(bool *present)
{
    if (present == NULL) { return -EINVAL; }
    *present = false;
#if defined(CONFIG_NPM13XX_CHARGER) && DT_NODE_HAS_STATUS(DT_NODELABEL(charger), okay)
    struct sensor_value value;
    if (!device_is_ready(charger)) { return -ENODEV; }
    int ret = sensor_attr_get(charger,
        (enum sensor_channel)SENSOR_CHAN_NPM13XX_CHARGER_VBUS_STATUS,
        (enum sensor_attribute)SENSOR_ATTR_NPM13XX_CHARGER_VBUS_PRESENT, &value);
    if (ret == 0) { *present = value.val1 != 0; }
    return ret;
#else
    return -ENOTSUP;
#endif
}

/**
 * @brief Read USB, battery voltage, charger status, and rough charge percentage with explicit
 * validity flags.
 *
 * @param battery Output battery snapshot with per-field validity flags.
 *
 * @return 0 if all requested reads succeed, or a negative error; inspect validity flags for any
 * acquired fields.
 */
static int read_measurements(struct battery_status *battery)
{
    int ret = power_usb_present(&battery->usb_present);
    battery->usb_valid = ret == 0;
    if (ret != 0) { return ret; }
#if defined(CONFIG_NPM13XX_CHARGER) && DT_NODE_HAS_STATUS(DT_NODELABEL(charger), okay)
    if (power_setup_error != 0) { return power_setup_error; }
    struct sensor_value value;
    /* Respect the PMIC's USB-C CC detection: default sources get 500mA;
     * sources advertising >=1.5A get a 1A input budget for charging + load.
     * The PMIC reduces charging when the available input power is insufficient.
     */
    ret = sensor_attr_get(charger, SENSOR_CHAN_CURRENT, SENSOR_ATTR_UPPER_THRESH, &value);
    if (ret != 0) { return ret; }
    int32_t source_ua = value.val1 * 1000000 + value.val2;
    struct sensor_value input_limit = {.val1 = 0, .val2 = 100000};
    if (battery->usb_present && source_ua >= 1500000) {
        input_limit.val1 = 1;
        input_limit.val2 = 0;
    } else if (battery->usb_present && source_ua >= 500000) {
        input_limit.val2 = 500000;
    }
    ret = sensor_attr_set(charger, SENSOR_CHAN_CURRENT, SENSOR_ATTR_CONFIGURATION, &input_limit);
    if (ret != 0) { return ret; }
    ret = sensor_sample_fetch(charger);
    if (ret != 0) { return ret; }
    ret = sensor_channel_get(charger, SENSOR_CHAN_GAUGE_VOLTAGE, &value);
    if (ret != 0) { return ret; }
    battery->voltage_mv = value.val1 * 1000 + value.val2 / 1000;
    battery->voltage_valid = true;
    battery->rough_percent = power_battery_rough_percent(battery->voltage_mv);
    battery->rough_percent_valid = battery->voltage_mv >= 2500 && battery->voltage_mv <= 4450;
    ret = sensor_channel_get(charger,
        (enum sensor_channel)SENSOR_CHAN_NPM13XX_CHARGER_STATUS, &value);
    if (ret != 0) { return ret; }
    battery->charger_status = (uint8_t)value.val1;
    ret = sensor_channel_get(charger,
        (enum sensor_channel)SENSOR_CHAN_NPM13XX_CHARGER_ERROR, &value);
    if (ret != 0) { return ret; }
    battery->charger_error = (uint8_t)value.val1;
    battery->charger_status_valid = true;
    /* Expose raw status rather than guessing hardware bit fields. */
    return 0;
#else
    return -ENOTSUP;
#endif
}

/**
 * @brief Refresh PMIC measurements and record read errors without clearing persistent battery state.
 * @param battery Battery measurements, policy state and cumulative read failures to update.
 * @return 0 on success, -EINVAL for a null output, or the PMIC read error.
 */
int power_read(struct battery_status *battery)
{
    if (battery == NULL) { return -EINVAL; }
    /* Clear fresh readings/validity, preserving policy checkpoints and lifetime
     * read failures. A failed read never silently leaves an old voltage valid.
     */
    *battery = (struct battery_status){
        .level = battery->level,
        .critical_readings = battery->critical_readings,
        .policy_voltage_valid = battery->policy_voltage_valid,
        .read_failures = battery->read_failures,
    };
    battery->read_error = read_measurements(battery);
    if (battery->read_error != 0) { battery->read_failures++; }
    return battery->read_error;
}
