#include "monitor.h"

#include <zephyr/kernel.h>

/* Binary semaphore retains an event arriving just before the thread waits. */
K_SEM_DEFINE(monitor_events, 0, 1);

void monitor_notify_event(void)
{
    k_sem_give(&monitor_events);
}

void monitor_wait_until(int64_t deadline_ms)
{
    int64_t delay = deadline_ms - k_uptime_get();
    if (delay > 0) {
        (void)k_sem_take(&monitor_events, K_MSEC(delay));
    }
}
