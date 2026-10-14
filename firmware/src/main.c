/**
 * @file main.c
 * @brief Initialize firmware modules and coordinate sampling, recovery, battery policy,
 * diagnostics, and sleep deadlines.
 */

#include <errno.h>
#include <zephyr/kernel.h>
#include "monitor.h"

#define DIAGNOSTIC_INTERVAL_MS 5000
#define USB_POLL_INTERVAL_MS 1000

/**
 * @brief Refresh battery and charger measurements and count failed power reads.
 *
 * @param battery Output battery snapshot with per-field validity flags.
 * @param status Diagnostic state and counters to update.
 */
static void refresh_power(struct battery_status *battery,
                          struct monitor_diagnostic_status *status)
{
    status->power_error = monitor_power_read(battery);
    if (status->power_error != 0) { status->power_failures++; }
}

/**
 * @brief Perform a scheduled or recovery measurement and update reading validity and recovery
 * counters.
 *
 * @param reading Last-good reading, replaced only when the measurement succeeds.
 * @param status Diagnostic state and counters to update.
 * @param retry true prepares sensor recovery before measurement; false starts a new sampling cycle.
 */
static void take_sample(struct monitor_reading *reading,
                        struct monitor_diagnostic_status *status, bool retry)
{
    if (retry) {
        status->retries_used++;
        status->recovery_attempts++;
        status->recovery_sync_error = monitor_sensor_recover(&status->recovery_bus_error);
    } else {
        status->retries_used = 0;
    }
    status->last_sample_start = k_uptime_get();
    struct monitor_reading candidate;
    (void)monitor_sensor_read(&candidate, &status->sensor);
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

/**
 * @brief Initialize modules and run the event-driven monitoring loop.
 *
 * @return Does not return during normal operation.
 */
int main(void)
{
    struct monitor_reading reading = {0};
    struct battery_status battery = {0};
    struct monitor_battery_policy policy = {0};
    struct monitor_diagnostic_status status = {.last_sample_start = -1};
    status.watchdog_init_error = monitor_watchdog_init();
    status.board_io_init_error = monitor_board_io_init();
    monitor_diagnostics_init();
    status.status_rgb_init_error = monitor_status_rgb_init();
    status.sensor_init_error = monitor_sensor_init();
    status.power_idle_init_error = monitor_power_idle_init();
    status.power_error = monitor_power_init();
    status.power_irq_error = monitor_power_interrupts_init(&status.power_warning_error);
    int64_t next_report = 0;
    int64_t next_usb_check = 0;
    int64_t next_battery_check = 0;
    bool connected = false;
    bool warning_was_active = false;

    while (1) {
        int64_t now = k_uptime_get();
        uint32_t power_events = monitor_power_take_events();
        if (power_events != 0) { status.power_events++; }
        status.power_warning_active = monitor_power_warning_active();
        if (status.power_warning_active) {
            if (!warning_was_active) { status.power_warning_events++; }
            warning_was_active = true;
            policy.level = MONITOR_BATTERY_CRITICAL;
            status.recovery_pending = false;
            connected = false;
            (void)monitor_diagnostics_usb(false);
            /* POF is imminent: avoid new I2C, sampling and UART work. The
             * hardware may cut VSYS before the main thread can react. */
            status.watchdog_feed_error = monitor_watchdog_feed();
            monitor_wait_until(k_uptime_get() + MONITOR_SAMPLE_MAX_MS);
            continue;
        }
        if (warning_was_active) {
            warning_was_active = false;
            next_usb_check = 0;
            next_battery_check = 0;
            status.last_sample_start = -1;
        }
        bool inserted = false;
        if (now >= next_usb_check ||
            (power_events & (MONITOR_POWER_EVENT_USB | MONITOR_POWER_EVENT_CHARGER))) {
            bool present = false;
            int usb_error = monitor_power_usb_present(&present);
            inserted = !connected && usb_error == 0 && present;
            connected = usb_error == 0 && present;
            (void)monitor_diagnostics_usb(connected);
            /* Poll only as degraded fallback if IRQ setup/status access fails. */
            next_usb_check = (status.power_irq_error != 0 || usb_error != 0) ?
                k_uptime_get() + USB_POLL_INTERVAL_MS : INT64_MAX;
            if (connected) {
                if (policy.level == MONITOR_BATTERY_CRITICAL) { status.last_sample_start = -1; }
                policy.level = MONITOR_BATTERY_NORMAL;
                policy.critical_readings = 0;
            }
            if (inserted) {
                next_battery_check = now;
                monitor_diagnostics_startup(&status);
            }
        }
        if (now >= next_battery_check) {
            refresh_power(&battery, &status);
            enum monitor_battery_level previous = policy.level;
            monitor_battery_policy_update(&policy, &battery);
            uint32_t check_interval = policy.level == MONITOR_BATTERY_NORMAL && !connected ?
                monitor_sampling_interval_ms() : MONITOR_BATTERY_CHECK_MS;
            next_battery_check = k_uptime_get() + check_interval;
            if (policy.level == MONITOR_BATTERY_CRITICAL && previous != policy.level) {
                status.critical_sleep_error = monitor_sensor_init();
                status.recovery_pending = false;
            }
            if (previous == MONITOR_BATTERY_CRITICAL && policy.level != previous) {
                status.last_sample_start = -1;
            }
        }
        uint32_t commands = monitor_diagnostics_commands(connected, status.last_sample_start);
        bool forced = (commands & MONITOR_COMMAND_SAMPLE) != 0;
        now = k_uptime_get();
        bool retry_due = status.recovery_pending &&
                         now - status.last_sample_start >= MONITOR_SAMPLE_MIN_MS;
        bool sample_due = status.last_sample_start < 0 || forced ||
                          now - status.last_sample_start >= monitor_sampling_interval_ms();
        if (policy.level != MONITOR_BATTERY_CRITICAL && (retry_due || sample_due)) {
            take_sample(&reading, &status, retry_due);
        }
        now = k_uptime_get();
        if (connected && (inserted || commands != 0 || power_events != 0 || now >= next_report)) {
            refresh_power(&battery, &status);
            monitor_diagnostics_report(&reading, &battery, &status, &policy);
            next_report = k_uptime_get() + DIAGNOSTIC_INTERVAL_MS;
        }
        status.watchdog_feed_error = monitor_watchdog_feed();
        /* No polling tick: the RTC wakes us at the next deadline. PMIC and
         * UART callbacks release the semaphore immediately between deadlines. */
        int64_t deadline = MIN(next_battery_check, next_usb_check);
        if (policy.level != MONITOR_BATTERY_CRITICAL) {
            uint32_t interval = status.recovery_pending ? MONITOR_SAMPLE_MIN_MS :
                                monitor_sampling_interval_ms();
            deadline = MIN(deadline, status.last_sample_start + interval);
        }
        if (connected) { deadline = MIN(deadline, next_report); }
        monitor_wait_until(deadline);
    }
    return 0;
}
