/**
 * @file sampling.h
 * @brief Declare sampling deadlines, freshness checks and recovery bookkeeping.
 */

#ifndef CO2_SAMPLING_H
#define CO2_SAMPLING_H

#include "monitor.h"
#include "sensors.h"

struct monitor_diagnostic_status;

#define MONITOR_SAMPLE_DEFAULT_MS (5U * 60U * 1000U)
#define MONITOR_SAMPLE_MIN_MS 5000U
#define MONITOR_SAMPLE_MAX_MS (10U * 60U * 1000U)
#define MONITOR_SENSOR_MAX_RETRIES 2U

/**
 * @brief Return the readout interval, fixed at five minutes during commissioning.
 *
 * @return Current sampling interval in milliseconds.
 */
uint32_t sampling_interval_ms(void);

/**
 * @brief Update the normal sampling interval; commissioning locks it to five minutes.
 *
 * @param requested_ms Requested interval in milliseconds within
 * MONITOR_SAMPLE_MIN_MS..MONITOR_SAMPLE_MAX_MS.
 *
 * @return 0 on success, -EBUSY during commissioning, or -EINVAL outside the allowed range.
 * Rejected values leave the interval unchanged. Called from the application thread.
 * @note Changes are evaluated relative to the last sample start.
 */
int sampling_set_interval_ms(uint32_t requested_ms);

/**
 * @brief Apply the same reading-freshness rule to UART and epaper consumers.
 * @param reading Last-good reading; must not be null.
 * @param result Latest measurement result; sleep failures alone do not invalidate a reading.
 * @param now_ms Current application uptime in milliseconds.
 * @return True for missing data, a failed latest measurement, or age >= the sampling interval.
 */
bool sampling_reading_stale(const struct monitor_reading *reading,
                           const struct monitor_sensor_result *result, int64_t now_ms);

/**
 * @brief Take a scheduled or recovery sample and update last-good readings and recovery counters.
 * @param reading Last-good reading, replaced only after a successful measurement.
 * @param status Sampling diagnostics and recovery state to update.
 * @param retry true attempts sensor recovery first; false starts a fresh sampling cycle.
 */
void sampling_take(struct monitor_reading *reading,
                   struct monitor_diagnostic_status *status, bool retry);

#endif
