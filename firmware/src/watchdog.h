/**
 * @file watchdog.h
 * @brief Declare the sleep-compatible hardware watchdog and its maximum interval.
 */

#ifndef CO2_WATCHDOG_H
#define CO2_WATCHDOG_H

#include "sampling.h"

/* Keep running through the longest permitted application sleep. */
#define MONITOR_WATCHDOG_TIMEOUT_MS (MONITOR_SAMPLE_MAX_MS + 30000U)

/**
 * @brief Install and start the hardware watchdog, running through sleep and pausing on debugger
 * halt.
 *
 * @return 0 on successful setup, or a negative device or watchdog-driver error.
 */
int watchdog_init(void);

/**
 * @brief Feed the configured watchdog from the main loop so other threads cannot hide a
 * main-loop stall.
 *
 * @return 0 on success, or a negative error if setup failed or feeding fails.
 */
int watchdog_feed(void);

#endif
