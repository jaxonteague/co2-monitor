#include <zephyr/kernel.h>
#include "monitor.h"

#define DIAGNOSTIC_INTERVAL_MS 5000
#define USB_POLL_INTERVAL_MS 1000

static void refresh_power(struct battery_status *battery,
                          struct monitor_diagnostic_status *status)
{
    status->power_error = monitor_power_read(battery);
    if (status->power_error != 0) {
        status->power_failures++;
    }
}

int main(void)
{
    struct monitor_reading reading = {0};
    struct battery_status battery = {0};
    struct monitor_diagnostic_status status = {.last_sample_start = -1};
    status.rgb_init_error = monitor_rgb_init();
    status.sensor_init_error = monitor_sensor_init();
    status.power_error = monitor_power_init();
    monitor_diagnostics_init();
    int64_t next_report = 0;
    int64_t next_usb_poll = 0;
    bool connected = false;

    /* E-paper bring-up is deferred; no display initialization or updates. */
    while (1) {
        int64_t now = k_uptime_get();
        bool inserted = false;
        if (now >= next_usb_poll) {
            bool present = false;
            int usb_error = monitor_power_usb_present(&present);
            inserted = !connected && usb_error == 0 && present;
            connected = usb_error == 0 && present;
            next_usb_poll = now + USB_POLL_INTERVAL_MS;
            if (inserted) {
                monitor_diagnostics_startup(&status);
            }
        }
        uint32_t commands = monitor_diagnostics_commands(connected, status.last_sample_start);
        bool forced = (commands & MONITOR_COMMAND_SAMPLE) != 0;
        if (status.last_sample_start < 0 || forced ||
            now - status.last_sample_start >= monitor_sampling_interval_ms()) {
            /* Manual sampling also starts a new interval. */
            status.last_sample_start = k_uptime_get();
            struct monitor_reading candidate;
            (void)monitor_sensor_read(&candidate, &status.sensor);
            status.attempts++;
            if (candidate.valid) {
                reading = candidate;
                status.samples_ok++;
                status.consecutive_failures = 0;
            } else {
                status.samples_failed++;
                status.consecutive_failures++;
            }
            if (status.sensor.sleep_attempted && status.sensor.sleep_error != 0) {
                status.sleep_failures++;
            }
            refresh_power(&battery, &status);
        }
        now = k_uptime_get();
        if (connected && (inserted || commands != 0 || now >= next_report)) {
            refresh_power(&battery, &status);
            monitor_diagnostics_report(&reading, &battery, &status);
            next_report = now + DIAGNOSTIC_INTERVAL_MS;
        }
        /* RX interrupt buffers commands during the blocking sensor conversion. */
        k_sleep(K_MSEC(connected ? 20 : USB_POLL_INTERVAL_MS));
    }
    return 0;
}
