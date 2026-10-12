#include "monitor.h"

#include <errno.h>
#include <zephyr/device.h>
#include <zephyr/drivers/led.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/drivers/sensor/npm13xx_charger.h>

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
