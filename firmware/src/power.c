#include "monitor.h"

#include <errno.h>
#include <zephyr/device.h>
#include <zephyr/drivers/led.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/drivers/sensor/npm13xx_charger.h>
#include <zephyr/drivers/mfd/npm13xx.h>
#include <zephyr/dt-bindings/gpio/nordic-npm13xx-gpio.h>
#include <zephyr/sys/atomic.h>

static atomic_t power_events;
#if defined(CONFIG_MFD_NPM13XX) && DT_NODE_HAS_STATUS(DT_NODELABEL(pmic), okay)
static const struct device *const pmic = DEVICE_DT_GET(DT_NODELABEL(pmic));
static const struct device *const pmic_gpio = DEVICE_DT_GET(DT_NODELABEL(pmic_gpio));
static const struct gpio_dt_spec warning_pin = GPIO_DT_SPEC_GET(DT_NODELABEL(monitor_signals), plw_gpios);
static struct gpio_callback pmic_callback;
static struct gpio_callback warning_callback;
static bool warning_ready;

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
    monitor_notify_event();
}

static void on_warning(const struct device *dev, struct gpio_callback *cb, uint32_t pins)
{
    ARG_UNUSED(dev);
    ARG_UNUSED(cb);
    ARG_UNUSED(pins);
    /* No I2C or UART transactions in this imminent-power-loss ISR. */
    atomic_or(&power_events, MONITOR_POWER_EVENT_WARNING);
    monitor_notify_event();
}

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
    ret = mfd_npm13xx_reg_update(pmic, 0x09, 0x00, BIT(0) | BIT(1), BIT(0) | BIT(1));
    warning_ready = ret == 0;
    return ret;
}
#endif

int monitor_power_interrupts_init(int *warning_error)
{
    if (warning_error == NULL) { return -EINVAL; }
    *warning_error = -ENOTSUP;
#if defined(CONFIG_MFD_NPM13XX) && DT_NODE_HAS_STATUS(DT_NODELABEL(pmic), okay)
    if (!device_is_ready(pmic)) { return -ENODEV; }
    *warning_error = setup_power_warning();
    /* MFD init sets GPIO0 mode to IRQ; clear its default weak pulls. */
    int ret = mfd_npm13xx_reg_write(pmic, 0x06, 0x0a, 0);
    if (ret != 0) { return ret; }
    ret = mfd_npm13xx_reg_write(pmic, 0x06, 0x0f, 0);
    if (ret != 0) { return ret; }
    gpio_init_callback(&pmic_callback, on_pmic_event,
        BIT(NPM13XX_EVENT_VBUS_DETECTED) | BIT(NPM13XX_EVENT_VBUS_REMOVED) |
        BIT(NPM13XX_EVENT_CHG_COMPLETED) | BIT(NPM13XX_EVENT_CHG_ERROR));
    return mfd_npm13xx_add_callback(pmic, &pmic_callback);
#else
    return -ENOTSUP;
#endif
}

uint32_t monitor_power_take_events(void)
{
    return (uint32_t)atomic_set(&power_events, 0);
}

bool monitor_power_warning_active(void)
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

uint8_t monitor_battery_rough_percent(int32_t voltage_mv)
{
    /* Uncalibrated linear 3.3V..4.2V estimate, never used for charge control.
     * Load, temperature, ageing and charging affect the terminal voltage.
     */
    if (voltage_mv <= 3300) { return 0; }
    if (voltage_mv >= 4200) { return 100; }
    return (uint8_t)((voltage_mv - 3300) * 100 / 900);
}

int monitor_power_init(void)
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
    /* Cell settings are confirmed; the driver applies 4.2V / 500mA.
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

int monitor_power_usb_present(bool *present)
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

int monitor_power_read(struct battery_status *battery)
{
    if (battery == NULL) {
        return -EINVAL;
    }
    *battery = (struct battery_status){0};
    int ret = monitor_power_usb_present(&battery->usb_present);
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
    battery->rough_percent = monitor_battery_rough_percent(battery->voltage_mv);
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
