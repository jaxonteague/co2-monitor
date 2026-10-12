#include "monitor.h"

#include <errno.h>
#include <zephyr/device.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/kernel.h>
#include <zephyr/pm/device_runtime.h>

#if defined(CONFIG_STCC4) && DT_NODE_HAS_STATUS(DT_NODELABEL(co2_sensor), okay)
static const struct device *const sensor = DEVICE_DT_GET(DT_NODELABEL(co2_sensor));
static const struct i2c_dt_spec sensor_bus = I2C_DT_SPEC_GET(DT_NODELABEL(co2_sensor));
K_MUTEX_DEFINE(sensor_lock);
BUILD_ASSERT(DT_PROP(DT_NODELABEL(co2_sensor), measurement_mode) == 1,
             "Sleep sequencing requires STCC4 single-shot mode");

static int enter_sleep(void)
{
    /* Datasheet section 3.4.7. Sleep retains compensation and ASC state. */
    const uint8_t command[] = {0x36, 0x50};
    int ret = i2c_write_dt(&sensor_bus, command, sizeof(command));
    k_msleep(1);
    return ret;
}

static void wake_sensor(void)
{
    const uint8_t wake = 0x00;
    /* Datasheet section 3.4.8: wake payload is deliberately NOT ACKed.
     * The subsequent measurement command verifies successful communication.
     */
    (void)i2c_write_dt(&sensor_bus, &wake, sizeof(wake));
    k_msleep(5);
}

static int32_t to_milliunits(const struct sensor_value *value)
{
    return value->val1 * 1000 + value->val2 / 1000;
}
#endif

int monitor_sensor_init(void)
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

int monitor_sensor_read(struct monitor_reading *reading,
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

int monitor_sensor_recover(int *bus_error)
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
