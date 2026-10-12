#include "monitor.h"

#include <errno.h>
#include <zephyr/sys/atomic.h>

static atomic_t interval_ms = ATOMIC_INIT(MONITOR_SAMPLE_DEFAULT_MS);

uint32_t monitor_sampling_interval_ms(void)
{
    return (uint32_t)atomic_get(&interval_ms);
}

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
