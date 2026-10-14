/**
 * @file sensors.c
 * @brief Acquire STCC4 CO2 and attached SHT41 readings, manage sensor sleep, and perform bounded
 * recovery preparation.
 */

#include "monitor.h"

#include <errno.h>
#include <zephyr/device.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/kernel.h>
#include <zephyr/pm/device_runtime.h>

#if defined(CONFIG_STCC4) && DT_NODE_HAS_STATUS(DT_NODELABEL(co2_sensor), okay)
/* The STCC4's 7-bit I2C address is defined by co2_sensor.reg in the custom board devicetree. */
static const struct device *const sensor = DEVICE_DT_GET(DT_NODELABEL(co2_sensor));
static const struct i2c_dt_spec sensor_bus = I2C_DT_SPEC_GET(DT_NODELABEL(co2_sensor));
K_MUTEX_DEFINE(sensor_lock);
BUILD_ASSERT(DT_PROP(DT_NODELABEL(co2_sensor), measurement_mode) == 1,
             "Sleep sequencing requires STCC4 single-shot mode");

/**
 * @brief Send the STCC4 sleep command and allow its specified settling time.
 *
 * @return 0 on successful command transmission, or a negative I2C error.
 */
static int enter_sleep(void)
{
    /* Datasheet section 3.4.7. Sleep retains compensation and ASC state. */
    const uint8_t command[] = {0x36, 0x50};
    int ret = i2c_write_dt(&sensor_bus, command, sizeof(command));
    k_msleep(1);
    return ret;
}

/**
 * @brief Wake STCC4 and wait for command readiness; its expected wake NACK is ignored.
 */
static void wake_sensor(void)
{
    const uint8_t wake = 0x00;
    /* Datasheet section 3.4.8: wake payload is deliberately NOT ACKed.
     * The subsequent measurement command verifies successful communication.
     */
    (void)i2c_write_dt(&sensor_bus, &wake, sizeof(wake));
    k_msleep(5);
}

/**
 * @brief Convert a Zephyr sensor value to signed milliunits.
 *
 * @param value Zephyr sensor value to convert.
 *
 * @return Signed value scaled by 1000, truncating sub-milliunit precision.
 */
static int32_t to_milliunits(const struct sensor_value *value)
{
    return value->val1 * 1000 + value->val2 / 1000;
}
#endif

/**
 * @brief Check STCC4 readiness and place it in sleep mode without resetting calibration.
 *
 * @return 0 on successful sleep setup, or a negative readiness, I2C, or unsupported error.
 */
int sensor_init(void)
{
#if defined(CONFIG_STCC4) && DT_NODE_HAS_STATUS(DT_NODELABEL(co2_sensor), okay)
    if (!device_is_ready(sensor) || !i2c_is_ready_dt(&sensor_bus)) {
        return -ENODEV;
    }
    k_mutex_lock(&sensor_lock, K_FOREVER);
    wake_sensor();
    int ret = enter_sleep();
    k_mutex_unlock(&sensor_lock);
    return ret;
#else
    return -ENOTSUP;
#endif
}

/**
 * @brief Wake STCC4, acquire CO2/temperature/humidity, and attempt sleep even after a
 * measurement failure.
 *
 * @param reading Output candidate sensor reading, cleared before acquisition; must not be null.
 * @param result Output for measurement timing and separate measurement/sleep errors; must not be
 * null.
 *
 * @return 0 on success; otherwise the measurement error, or the sleep error if measurement
 * succeeded.
 */
int sensor_read(struct monitor_reading *reading,
                        struct monitor_sensor_result *result)
{
    if (reading == NULL || result == NULL) {
        return -EINVAL;
    }
    *reading = (struct monitor_reading){0};
    *result = (struct monitor_sensor_result){.measurement_error = -ENOTSUP};
#if defined(CONFIG_STCC4) && DT_NODE_HAS_STATUS(DT_NODELABEL(co2_sensor), okay)
    struct sensor_value co2, temperature, humidity;
    if (!device_is_ready(sensor) || !i2c_is_ready_dt(&sensor_bus)) {
        result->measurement_error = -ENODEV;
        return -ENODEV;
    }
    k_mutex_lock(&sensor_lock, K_FOREVER);
    int64_t started = k_uptime_get();
    wake_sensor();
    /* Single-shot conversion blocks this application thread for about 500 ms.
     * STCC4 obtains temperature/humidity from its attached SHT41.
     */
    int ret = sensor_sample_fetch(sensor);
    if (ret != 0) {
        goto sleep;
    }
    ret = sensor_channel_get(sensor, SENSOR_CHAN_CO2, &co2);
    if (ret != 0) {
        goto sleep;
    }
    ret = sensor_channel_get(sensor, SENSOR_CHAN_AMBIENT_TEMP, &temperature);
    if (ret != 0) {
        goto sleep;
    }
    ret = sensor_channel_get(sensor, SENSOR_CHAN_HUMIDITY, &humidity);
    if (ret != 0) {
        goto sleep;
    }
    reading->co2_ppm = co2.val1;
    reading->temperature_millic = to_milliunits(&temperature);
    reading->humidity_millipercent = to_milliunits(&humidity);
    reading->timestamp_ms = k_uptime_get();
    reading->valid = true;
sleep:
    /* Attempt sleep even after a failed fetch. Preserve the fetch error,
     * but report sleep failure if the measurement itself succeeded.
     */
    {
        result->measurement_error = ret;
        result->duration_ms = (uint32_t)(k_uptime_get() - started);
        result->sleep_attempted = true;
        int sleep_ret = enter_sleep();
        result->sleep_error = sleep_ret;
        if (ret == 0) {
            ret = sleep_ret;
        }
    }
    k_mutex_unlock(&sensor_lock);
    return ret;
#else
    return -ENOTSUP;
#endif
}

/**
 * @brief Attempt I2C bus recovery and re-synchronize STCC4 wake/sleep without a shared-bus reset.
 *
 * @param bus_error Output for the I2C bus-recovery result, independent of wake/sleep
 * synchronization.
 *
 * @return 0 if wake/sleep synchronization succeeds, or a negative setup or I2C error. See
 * bus_error separately.
 */
int sensor_recover(int *bus_error)
{
    if (bus_error == NULL) { return -EINVAL; }
    *bus_error = -ENOTSUP;
#if defined(CONFIG_STCC4) && DT_NODE_HAS_STATUS(DT_NODELABEL(co2_sensor), okay)
    if (!device_is_ready(sensor) || !i2c_is_ready_dt(&sensor_bus)) {
        return -ENODEV;
    }
    k_mutex_lock(&sensor_lock, K_FOREVER);
    int pm_ret = pm_device_runtime_get(sensor_bus.bus);
    if (pm_ret != 0) {
        *bus_error = pm_ret;
        k_mutex_unlock(&sensor_lock);
        return pm_ret;
    }
    *bus_error = i2c_recover_bus(sensor_bus.bus);
    /* Do not send a general-call reset on the shared PMIC/EEPROM bus.
     * Re-synchronize wake/sleep without discarding STCC4 calibration state.
     * A driver without bus recovery can still attempt this sequence. */
    wake_sensor();
    int ret = enter_sleep();
    (void)pm_device_runtime_put(sensor_bus.bus);
    k_mutex_unlock(&sensor_lock);
    return ret;
#else
    return -ENOTSUP;
#endif
}
