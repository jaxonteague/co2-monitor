/**
 * @file sampling.c
 * @brief Store and validate the runtime sampling interval and notify the scheduler when it changes.
 */

#include "monitor.h"

#include <errno.h>
#include <zephyr/sys/atomic.h>

static atomic_t interval_ms = ATOMIC_INIT(MONITOR_SAMPLE_DEFAULT_MS);

/**
 * @brief Read the current runtime sampling interval atomically.
 *
 * @return Current sampling interval in milliseconds.
 */
uint32_t monitor_sampling_interval_ms(void)
{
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
int monitor_sampling_set_interval_ms(uint32_t requested_ms)
{
    /* Sensirion recommends 5..600 seconds for single-shot ASC operation.
     * Adaptive idle policy can call this API later, without radio dependencies.
     */
    if (requested_ms < MONITOR_SAMPLE_MIN_MS || requested_ms > MONITOR_SAMPLE_MAX_MS) {
        return -EINVAL;
    }
    atomic_set(&interval_ms, (atomic_val_t)requested_ms);
    monitor_notify_event();
    return 0;
}
