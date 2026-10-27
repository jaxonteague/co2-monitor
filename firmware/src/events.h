/**
 * @file events.h
 * @brief Declare interrupt-safe notifications and deadline-based application waiting.
 */

#ifndef CO2_EVENTS_H
#define CO2_EVENTS_H

#include <stdint.h>

/**
 * @brief Signal the main-loop semaphore from thread or interrupt context without losing a
 * pending wake-up.
 */
void events_notify(void);

/**
 * @brief Wait for an event or an absolute uptime deadline; return immediately if the deadline
 * has passed.
 *
 * @param deadline_ms Absolute Zephyr uptime deadline in milliseconds.
 */
void events_wait_until(int64_t deadline_ms);

#endif
