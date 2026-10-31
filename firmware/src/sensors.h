/**
 * @file sensors.h
 * @brief Declare STCC4 acquisition, sleep, recovery and UART commissioning.
 */

#ifndef CO2_SENSORS_H
#define CO2_SENSORS_H

#include "monitor.h"

#define SENSOR_COMMISSION_DURATION_MS (12U * 60U * 60U * 1000U)
#define SENSOR_CONDITIONING_WAIT_MS 24000U /* 22 seconds execution + 2 seconds settling. */

struct sensor_commission_status {
    bool requested;
    bool active;
    bool complete; /* Timed run finished; fresh-air exposure is still required. */
    bool reset_verified; /* Factory reset returned zero with a valid CRC. */
    uint32_t elapsed_ms;
    uint32_t restarts;
    int error;
};

struct monitor_sensor_result {
    int measurement_error;
    int sleep_error;
    bool sleep_attempted;
    uint32_t duration_ms;
};

#define SENSOR_SELFTEST_SUPPLY_ERROR (1U << 0)
#define SENSOR_SELFTEST_DEBUG_MASK 0x000EU
#define SENSOR_SELFTEST_SHT_DISCONNECTED (1U << 4)
#define SENSOR_SELFTEST_MEMORY_MASK 0x0060U
#define SENSOR_SELFTEST_KNOWN_MASK 0x007FU

struct sensor_selftest_result {
    uint16_t status;
    bool valid; /* A CRC-checked result was received; does not imply the test passed. */
    int sleep_error;
};

/**
 * @brief Run the 360 ms sensor self-test and return it to sleep without changing ASC history.
 * @param result CRC-checked status word and separate sleep error; must not be null.
 * @return Zero on successful communication/sleep, -EBUSY during commissioning/conditioning,
 * -EBADMSG on CRC mismatch, or another negative I2C/readiness error. Inspect status for faults.
 */
int sensor_selftest(struct sensor_selftest_result *result);

/**
 * @brief Initialize the sensor's low-power state at boot after native driver initialization.
 *
 * @return 0 on successful sleep setup, or a negative readiness, I2C, or unsupported error.
 */
int sensor_init(void);

/**
 * @brief Stop continuous operation and put STCC4 to sleep without clearing ASC history.
 * An unfinished UART-requested run restarts on the next allowed reading without a factory reset.
 * @return Zero on successful sleep, or a negative readiness/I2C error.
 */
int sensor_sleep(void);

/**
 * @brief Start conditioning without blocking the application for its execution time.
 * @return Zero on accepted command, -EBUSY if already conditioning, or an I2C/readiness error.
 */
int sensor_condition_begin(void);

/**
 * @brief Finish conditioning after the execution/settling deadline and restore the sensor mode.
 * @param resume_commissioning False keeps the sensor asleep during critical battery handling.
 * @return Zero on success, -EAGAIN before the deadline, or a negative I2C/readiness error.
 */
int sensor_condition_finish(bool resume_commissioning);

/**
 * @brief Verify a factory reset, condition the sensor and start a 12-hour continuous run.
 * Clears ASC/FRC history. Blocks for about 25 seconds during reset/conditioning/startup.
 * @return Zero on success, -EBUSY during conditioning/commissioning, -EBADMSG on bad CRC,
 * or a negative sensor/I2C error. A failed reset never starts continuous operation.
 */
int sensor_factory_reset(void);

/** @brief Return commissioning progress; called from the application thread. */
struct sensor_commission_status sensor_commission_status(void);

/**
 * @brief Read commissioning data, or acquire a normal single shot followed by sleep.
 *
 * @param reading Output candidate sensor reading, cleared before acquisition; must not be null.
 * @param result Output for measurement timing and separate measurement/sleep errors; must not be
 * null.
 *
 * @return 0 on success; otherwise the measurement error, or the sleep error if measurement
 * succeeded.
 */
int sensor_read(struct monitor_reading *reading,
                        struct monitor_sensor_result *result);

/**
 * @brief Attempt I2C bus recovery and re-synchronize STCC4 wake/sleep without a shared-bus reset.
 *
 * @param bus_error Output for the I2C bus-recovery result, independent of wake/sleep
 * synchronization.
 *
 * @return 0 if wake/sleep synchronization succeeds, or a negative setup or I2C error. See
 * bus_error separately.
 */
int sensor_recover(int *bus_error);

#endif
