/**
 * @file sampling.c
 * @brief Manage sampling intervals, measurement results and bounded sensor recovery.
 */

#include "sampling.h"
#include "diagnostics.h"
#include "events.h"

#include <errno.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>

static atomic_t interval_ms = ATOMIC_INIT(MONITOR_SAMPLE_DEFAULT_MS);

/**
 * @brief Return the readout interval, fixed at five minutes during commissioning.
 *
 * @return Current sampling interval in milliseconds.
 */
uint32_t sampling_interval_ms(void)
{
    if (sensor_commission_status().active) { return MONITOR_SAMPLE_DEFAULT_MS; }
    return (uint32_t)atomic_get(&interval_ms);
}

/**
 * @brief Validate and update the sampling interval, then wake the scheduler to recompute its
 * deadline.
 *
 * @param requested_ms Requested interval in milliseconds within
 * MONITOR_SAMPLE_MIN_MS..MONITOR_SAMPLE_MAX_MS.
 *
 * @return 0 on success, or -EINVAL outside the allowed range; rejected values leave the interval
 * unchanged.
 */
int sampling_set_interval_ms(uint32_t requested_ms)
{
    if (sensor_commission_status().active) { return -EBUSY; }
    /* Sensirion recommends 5..600 seconds for single-shot ASC operation.
     * Adaptive idle policy can call this API later, without radio dependencies.
     */
    if (requested_ms < MONITOR_SAMPLE_MIN_MS || requested_ms > MONITOR_SAMPLE_MAX_MS) {
        return -EINVAL;
    }
    atomic_set(&interval_ms, (atomic_val_t)requested_ms);
    events_notify();
    return 0;
}

/** @brief Classify the last-good reading using the shared age and measurement-error rule. */
bool sampling_reading_stale(const struct monitor_reading *reading,
                           const struct monitor_sensor_result *result, int64_t now_ms)
{
    return !reading->valid || result->measurement_error != 0 ||
           now_ms - reading->timestamp_ms >= sampling_interval_ms();
}

/**
 * @brief Perform a scheduled or recovery measurement and update reading validity and recovery
 * counters.
 *
 * @param reading Last-good reading, replaced only when the measurement succeeds.
 * @param status Diagnostic state and counters to update.
 * @param retry true prepares sensor recovery before measurement; false starts a new sampling cycle.
 */
void sampling_take(struct monitor_reading *reading,
                        struct monitor_diagnostic_status *status, bool retry)
{
    if (retry) {
        status->retries_used++;
        status->recovery_attempts++;
        status->recovery_sync_error = sensor_recover(&status->recovery_bus_error);
    } else {
        status->retries_used = 0;
    }
    status->last_sample_start = k_uptime_get();
    struct monitor_reading candidate;
    (void)sensor_read(&candidate, &status->sensor);
    status->attempts++;
    if (candidate.valid) {
        *reading = candidate;
        status->samples_ok++;
        status->consecutive_failures = 0;
    } else {
        status->samples_failed++;
        status->consecutive_failures++;
    }
    if (status->sensor.sleep_attempted && status->sensor.sleep_error != 0) {
        status->sleep_failures++;
    }
    bool failed = status->sensor.measurement_error != 0 || status->sensor.sleep_error != 0;
    bool recoverable = status->sensor.measurement_error != -ENOTSUP &&
                       status->sensor.measurement_error != -ENODEV;
    status->recovery_pending = failed && recoverable &&
                              status->retries_used < MONITOR_SENSOR_MAX_RETRIES;
    if (failed && recoverable && !status->recovery_pending) {
        status->recoveries_exhausted++;
    }
    if (retry && !failed) { status->recoveries_ok++; }
}
