/**
 * @file main.c
 * @brief Initialize firmware modules and coordinate sampling, recovery, battery policy,
 * diagnostics, and sleep deadlines.
 */

#include <zephyr/kernel.h>
#include "monitor.h"

/**
 * @brief Initialize modules and run the event-driven monitoring loop.
 *
 * @return Does not return during normal operation.
 */
int main(void)
{
    struct monitor_reading reading = {0};
    struct battery_status battery = {0};
    struct monitor_diagnostic_status status = {.last_sample_start = -1};
    status.watchdog_init_error = watchdog_init();
    status.board_io_init_error = board_io_init();
    diagnostics_init();
    status.status_rgb_init_error = status_rgb_init();
    status.sensor_init_error = sensor_init();
    status.power_idle_init_error = power_idle_init();
    status.power_init_error = power_init();
    status.power_irq_error = power_interrupts_init(&status.power_warning_error);
    int64_t next_report = 0;
    int64_t next_usb_check = 0;
    int64_t next_battery_check = 0;
    bool connected = false;
    bool warning_was_active = false;

    while (1) {
        int64_t now = k_uptime_get();
        uint32_t power_events = power_take_events();
        if (power_events != 0) { status.power_events++; }
        status.power_warning_active = power_warning_active();
        if (status.power_warning_active) {
            if (!warning_was_active) { status.power_warning_events++; }
            warning_was_active = true;
            battery.level = BATTERY_CRITICAL;
            status.recovery_pending = false;
            connected = false;
            (void)diagnostics_usb(false);
            /* POF is imminent: avoid new I2C, sampling and UART work. The
             * hardware may cut VSYS before the main thread can react. */
            status.watchdog_feed_error = watchdog_feed();
            events_wait_until(k_uptime_get() + MONITOR_SAMPLE_MAX_MS);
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
            int usb_error = power_usb_present(&present);
            inserted = !connected && usb_error == 0 && present;
            connected = usb_error == 0 && present;
            (void)diagnostics_usb(connected);
            /* Poll only as degraded fallback if IRQ setup/status access fails. */
            next_usb_check = (status.power_irq_error != 0 || usb_error != 0) ?
                k_uptime_get() + POWER_USB_FALLBACK_POLL_INTERVAL_MS : INT64_MAX;
            if (connected) {
                if (battery.level == BATTERY_CRITICAL) { status.last_sample_start = -1; }
                battery.level = BATTERY_NORMAL;
                battery.critical_readings = 0;
            }
            if (inserted) {
                next_battery_check = now;
                diagnostics_startup(&status);
            }
        }
        if (now >= next_battery_check) {
            (void)power_read(&battery);
            enum battery_level previous = battery.level;
            battery_policy_update(&battery);
            uint32_t check_interval = battery.level == BATTERY_NORMAL && !connected ?
                sampling_interval_ms() : BATTERY_CHECK_INTERVAL_MS;
            next_battery_check = k_uptime_get() + check_interval;
            if (battery.level == BATTERY_CRITICAL && previous != battery.level) {
                status.critical_sleep_error = sensor_init();
                status.recovery_pending = false;
            }
            if (previous == BATTERY_CRITICAL && battery.level != previous) {
                status.last_sample_start = -1;
            }
        }
        uint32_t commands = diagnostics_commands(connected, status.last_sample_start);
        bool forced = (commands & MONITOR_COMMAND_SAMPLE) != 0;
        now = k_uptime_get();
        bool retry_due = status.recovery_pending &&
                         now - status.last_sample_start >= MONITOR_SAMPLE_MIN_MS;
        bool sample_due = status.last_sample_start < 0 || forced ||
                          now - status.last_sample_start >= sampling_interval_ms();
        if (battery.level != BATTERY_CRITICAL && (retry_due || sample_due)) {
            sampling_take(&reading, &status, retry_due);
        }
        now = k_uptime_get();
        if (connected && (inserted || commands != 0 || power_events != 0 || now >= next_report)) {
            (void)power_read(&battery);
            diagnostics_report(&reading, &battery, &status);
            next_report = k_uptime_get() + DIAGNOSTICS_REPORT_INTERVAL_MS;
        }
        status.watchdog_feed_error = watchdog_feed();
        /* No polling tick: the RTC wakes us at the next deadline. PMIC and
         * UART callbacks release the semaphore immediately between deadlines. */
        int64_t deadline = MIN(next_battery_check, next_usb_check);
        if (battery.level != BATTERY_CRITICAL) {
            uint32_t interval = status.recovery_pending ? MONITOR_SAMPLE_MIN_MS :
                                sampling_interval_ms();
            deadline = MIN(deadline, status.last_sample_start + interval);
        }
        if (connected) { deadline = MIN(deadline, next_report); }
        events_wait_until(deadline);
    }
    return 0;
}
