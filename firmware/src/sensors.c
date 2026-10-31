/**
 * @file sensors.c
 * @brief Acquire STCC4/SHT41 readings, run UART commissioning, and manage sleep and recovery.
 */

#include "sensors.h"

#include <errno.h>
#include <zephyr/device.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/kernel.h>
#include <zephyr/pm/device_runtime.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/crc.h>

static struct sensor_commission_status commissioning;
static int64_t continuous_started;
static bool conditioning_active;
static bool conditioning_resume_continuous;
static int64_t conditioning_ready_at;

/** @brief Return elapsed uninterrupted run time without declaring calibration accuracy. */
struct sensor_commission_status sensor_commission_status(void)
{
    struct sensor_commission_status state = commissioning;
    if (state.active) {
        state.elapsed_ms = (uint32_t)MIN(k_uptime_get() - continuous_started,
                                       SENSOR_COMMISSION_DURATION_MS);
    }
    return state;
}

/* The STCC4's 7-bit I2C address is defined by co2_sensor.reg in the custom board devicetree. */
static const struct device *const sensor = DEVICE_DT_GET(DT_NODELABEL(co2_sensor));
static const struct i2c_dt_spec sensor_bus = I2C_DT_SPEC_GET(DT_NODELABEL(co2_sensor));
K_MUTEX_DEFINE(sensor_lock);
#define STCC4_START_CONTINUOUS 0x218B
#define STCC4_STOP_CONTINUOUS 0x3F86
#define STCC4_READ_MEASUREMENT 0xEC05
#define STCC4_CONDITIONING 0x29BC
#define STCC4_SELF_TEST 0x278C
#define STCC4_SELF_TEST_WAIT_MS 360U
#define STCC4_FACTORY_RESET 0x3632
#define STCC4_FACTORY_RESET_WAIT_MS 90U
BUILD_ASSERT(DT_PROP(DT_NODELABEL(co2_sensor), measurement_mode) == 1,
             "Sleep sequencing requires STCC4 single-shot mode");

/** @brief Send a named sensor command and wait for its specified execution time. */
static int write_command(uint16_t command, uint32_t wait_ms)
{
    uint8_t bytes[2];
    sys_put_be16(command, bytes);
    int ret = i2c_write_dt(&sensor_bus, bytes, sizeof(bytes));
    if (ret == 0 && wait_ms != 0) { k_msleep(wait_ms); }
    return ret;
}

/** @brief Stop continuous operation before sleeping or starting single-shot mode. */
static int stop_continuous(void)
{
    if (!commissioning.active) { return 0; }
    int ret = write_command(STCC4_STOP_CONTINUOUS, 1200);
    commissioning.error = ret;
    if (ret == 0) {
        commissioning.active = false;
        commissioning.elapsed_ms = 0;
    }
    return ret;
}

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

/** @brief Start a fresh uninterrupted continuous run after conditioning has finished. */
static int begin_continuous(void)
{
    int ret = write_command(STCC4_START_CONTINUOUS, 0);
    commissioning.error = ret;
    if (ret == 0) {
        continuous_started = k_uptime_get();
        commissioning.active = true;
        commissioning.elapsed_ms = 0;
        /* Allow the first result to become available, including clock tolerance. */
        k_msleep(1150);
    }
    return ret;
}

/** @brief Condition and start a fresh uninterrupted 12-hour run; caller holds sensor_lock. */
static int start_continuous(void)
{
    wake_sensor();
    int ret = write_command(STCC4_CONDITIONING, SENSOR_CONDITIONING_WAIT_MS);
    if (ret == 0) { ret = begin_continuous(); }
    commissioning.error = ret;
    return ret;
}

/**
 * @brief Read the latest continuous-mode sample with CRC checking; never trigger a single shot.
 * The native driver fixes its mode in devicetree, so continuous reads use the wire protocol.
 */
static int read_continuous(struct monitor_reading *reading)
{
    uint8_t bytes[12];
    int ret = write_command(STCC4_READ_MEASUREMENT, 1);
    if (ret == 0) { ret = i2c_read_dt(&sensor_bus, bytes, sizeof(bytes)); }
    if (ret != 0) { return ret; }
    for (size_t offset = 0; offset < sizeof(bytes); offset += 3) {
        if (crc8(&bytes[offset], 2, 0x31, 0xFF, false) != bytes[offset + 2]) {
            return -EIO;
        }
    }
    reading->co2_ppm = (int16_t)sys_get_be16(bytes);
    reading->temperature_millic = -45000 +
        (int32_t)((int64_t)175000 * sys_get_be16(&bytes[3]) / 65535);
    reading->humidity_millipercent = -6000 +
        (int32_t)((int64_t)125000 * sys_get_be16(&bytes[6]) / 65535);
    reading->timestamp_ms = k_uptime_get();
    reading->valid = true;
    return 0;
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

/** @brief Verify the explicit reset command before conditioning and starting commissioning. */
int sensor_factory_reset(void)
{
    if (conditioning_active || commissioning.active) { return -EBUSY; }
    if (!device_is_ready(sensor) || !i2c_is_ready_dt(&sensor_bus)) { return -ENODEV; }
    k_mutex_lock(&sensor_lock, K_FOREVER);
    commissioning = (struct sensor_commission_status){0};
    wake_sensor();
    uint8_t bytes[3];
    int ret = write_command(STCC4_FACTORY_RESET, STCC4_FACTORY_RESET_WAIT_MS);
    if (ret == 0) { ret = i2c_read_dt(&sensor_bus, bytes, sizeof(bytes)); }
    if (ret == 0 && crc8(bytes, 2, 0x31, 0xFF, false) != bytes[2]) { ret = -EBADMSG; }
    if (ret == 0 && sys_get_be16(bytes) != 0) { ret = -EIO; }
    if (ret == 0) {
        commissioning.reset_verified = true;
        ret = start_continuous();
        commissioning.requested = ret == 0;
    }
    if (ret != 0) { (void)enter_sleep(); }
    commissioning.error = ret;
    k_mutex_unlock(&sensor_lock);
    return ret;
}

/**
 * @brief Initialize the sensor's low-power state at boot after native driver initialization.
 *
 * @return 0 on successful sleep setup, or a negative readiness, I2C, or unsupported error.
 */
int sensor_init(void)
{
    return sensor_sleep();
}

/** @brief Stop commissioning if active and put the sensor to sleep, preserving ASC history. */
int sensor_sleep(void)
{
    if (conditioning_active) { return -EBUSY; }
    if (!device_is_ready(sensor) || !i2c_is_ready_dt(&sensor_bus)) {
        return -ENODEV;
    }
    k_mutex_lock(&sensor_lock, K_FOREVER);
    if (!commissioning.active) { wake_sensor(); }
    if (commissioning.active) { commissioning.restarts++; }
    int ret = stop_continuous();
    if (ret == 0) { ret = enter_sleep(); }
    k_mutex_unlock(&sensor_lock);
    return ret;
}

/** @brief Read a CRC-checked self-test status in idle mode, then attempt sleep on every path. */
int sensor_selftest(struct sensor_selftest_result *result)
{
    if (result == NULL) { return -EINVAL; }
    *result = (struct sensor_selftest_result){0};
    if (conditioning_active || commissioning.active) { return -EBUSY; }
    if (!device_is_ready(sensor) || !i2c_is_ready_dt(&sensor_bus)) { return -ENODEV; }
    k_mutex_lock(&sensor_lock, K_FOREVER);
    wake_sensor();
    uint8_t bytes[3];
    int ret = write_command(STCC4_SELF_TEST, STCC4_SELF_TEST_WAIT_MS);
    if (ret == 0) { ret = i2c_read_dt(&sensor_bus, bytes, sizeof(bytes)); }
    if (ret == 0 && crc8(bytes, 2, 0x31, 0xFF, false) != bytes[2]) { ret = -EBADMSG; }
    if (ret == 0) {
        result->status = sys_get_be16(bytes);
        result->valid = true;
    }
    result->sleep_error = enter_sleep();
    k_mutex_unlock(&sensor_lock);
    return ret != 0 ? ret : result->sleep_error;
}

/** @brief Send conditioning in idle mode and release I2C while the sensor executes it. */
int sensor_condition_begin(void)
{
    if (conditioning_active) { return -EBUSY; }
    if (!device_is_ready(sensor) || !i2c_is_ready_dt(&sensor_bus)) { return -ENODEV; }
    k_mutex_lock(&sensor_lock, K_FOREVER);
    bool was_continuous = commissioning.active;
    int ret = stop_continuous();
    if (ret == 0) {
        if (was_continuous) { commissioning.restarts++; }
        wake_sensor();
        ret = write_command(STCC4_CONDITIONING, 0);
    }
    if (ret == 0) {
        conditioning_active = true;
        conditioning_resume_continuous = commissioning.requested && !commissioning.complete;
        conditioning_ready_at = k_uptime_get() + SENSOR_CONDITIONING_WAIT_MS;
    }
    k_mutex_unlock(&sensor_lock);
    return ret;
}

/** @brief Restore continuous commissioning or sleep after the conditioning deadline. */
int sensor_condition_finish(bool resume_commissioning)
{
    if (!conditioning_active) { return -EINVAL; }
    if (k_uptime_get() < conditioning_ready_at) { return -EAGAIN; }
    k_mutex_lock(&sensor_lock, K_FOREVER);
    int ret = conditioning_resume_continuous && resume_commissioning ?
              begin_continuous() : enter_sleep();
    conditioning_active = false;
    k_mutex_unlock(&sensor_lock);
    return ret;
}

/**
 * @brief Read continuous commissioning data or wake, measure and sleep in normal operation.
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
    *result = (struct monitor_sensor_result){0};
    if (conditioning_active) {
        result->measurement_error = -EBUSY;
        return -EBUSY;
    }
    struct sensor_value co2, temperature, humidity;
    if (!device_is_ready(sensor) || !i2c_is_ready_dt(&sensor_bus)) {
        result->measurement_error = -ENODEV;
        return -ENODEV;
    }
    k_mutex_lock(&sensor_lock, K_FOREVER);
    int64_t started = k_uptime_get();
    int ret = 0;
    if (commissioning.active &&
        started - continuous_started >= SENSOR_COMMISSION_DURATION_MS) {
        ret = stop_continuous();
        if (ret == 0) {
            commissioning.complete = true;
            commissioning.elapsed_ms = SENSOR_COMMISSION_DURATION_MS;
        }
    }
    if (ret == 0 && commissioning.requested && !commissioning.complete &&
        !commissioning.active) {
        ret = start_continuous();
    }
    if (commissioning.active || ret != 0) {
        if (ret == 0) { ret = read_continuous(reading); }
        commissioning.error = ret;
        result->measurement_error = ret;
        result->duration_ms = (uint32_t)(k_uptime_get() - started);
        /* Leave continuous measurements running even if one read fails. */
        k_mutex_unlock(&sensor_lock);
        return ret;
    }
    wake_sensor();
    /* Single-shot conversion blocks this application thread for about 500 ms.
     * STCC4 obtains temperature/humidity from its attached SHT41.
     */
    ret = sensor_sample_fetch(sensor);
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
    if (conditioning_active) { return -EBUSY; }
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
    /* Do not send a general-call reset on the shared bus.
     * Re-synchronize the sensor mode without discarding STCC4 calibration state.
     * A driver without bus recovery can still attempt this sequence. */
    if (!commissioning.active) { wake_sensor(); }
    bool restart = commissioning.active;
    int ret = stop_continuous();
    if (ret == 0 && restart) {
        commissioning.restarts++;
        ret = start_continuous();
    } else if (ret == 0) {
        ret = enter_sleep();
    }
    (void)pm_device_runtime_put(sensor_bus.bus);
    k_mutex_unlock(&sensor_lock);
    return ret;
}
