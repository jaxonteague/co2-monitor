#include "monitor.h"

#include <errno.h>
#include <zephyr/device.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/kernel.h>

#if defined(CONFIG_STCC4) && DT_NODE_HAS_STATUS(DT_NODELABEL(co2_sensor), okay)
static const struct device *const sensor = DEVICE_DT_GET(DT_NODELABEL(co2_sensor));

static int32_t to_milliunits(const struct sensor_value *value)
{
    return value->val1 * 1000 + value->val2 / 1000;
}
#endif

int monitor_sensor_init(void)
{
#if defined(CONFIG_STCC4) && DT_NODE_HAS_STATUS(DT_NODELABEL(co2_sensor), okay)
    return device_is_ready(sensor) ? 0 : -ENODEV;
#else
    return -ENOTSUP;
#endif
}

int monitor_sensor_read(struct monitor_reading *reading)
{
    if (reading == NULL) {
        return -EINVAL;
    }
    *reading = (struct monitor_reading){0};
#if defined(CONFIG_STCC4) && DT_NODE_HAS_STATUS(DT_NODELABEL(co2_sensor), okay)
    struct sensor_value co2, temperature, humidity;
    int ret = monitor_sensor_init();

    if (ret != 0) {
        return ret;
    }
    /* Single-shot conversion blocks this application thread for about 500 ms.
     * STCC4 obtains temperature/humidity from its attached SHT41.
     */
    ret = sensor_sample_fetch(sensor);
    if (ret != 0) {
        return ret;
    }
    ret = sensor_channel_get(sensor, SENSOR_CHAN_CO2, &co2);
    if (ret != 0) {
        return ret;
    }
    ret = sensor_channel_get(sensor, SENSOR_CHAN_AMBIENT_TEMP, &temperature);
    if (ret != 0) {
        return ret;
    }
    ret = sensor_channel_get(sensor, SENSOR_CHAN_HUMIDITY, &humidity);
    if (ret != 0) {
        return ret;
    }
    reading->co2_ppm = co2.val1;
    reading->temperature_millic = to_milliunits(&temperature);
    reading->humidity_millipercent = to_milliunits(&humidity);
    reading->timestamp_ms = k_uptime_get();
    reading->valid = true;
    return 0;
#else
    return -ENOTSUP;
#endif
}
