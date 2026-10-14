/**
 * @file events.c
 * @brief Wake the main thread from interrupts or configuration changes and wait for RTC
 * deadlines without polling.
 */

#include "monitor.h"

#include <zephyr/kernel.h>

/* Binary semaphore retains an event arriving just before the thread waits. */
K_SEM_DEFINE(monitor_events, 0, 1);

/**
 * @brief Signal the main-loop semaphore from thread or interrupt context without losing a
 * pending wake-up.
 */
void monitor_notify_event(void)
{
    k_sem_give(&monitor_events);
}

/**
 * @brief Wait for an event or an absolute uptime deadline; return immediately if the deadline
 * has passed.
 *
 * @param deadline_ms Absolute Zephyr uptime deadline in milliseconds.
 */
void monitor_wait_until(int64_t deadline_ms)
{
    int64_t delay = deadline_ms - k_uptime_get();
    if (delay > 0) {
        (void)k_sem_take(&monitor_events, K_MSEC(delay));
    }
}
