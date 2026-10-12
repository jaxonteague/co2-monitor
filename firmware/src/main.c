#include <zephyr/kernel.h>
#include "monitor.h"

#define DIAGNOSTIC_INTERVAL_MS 5000
#define USB_POLL_INTERVAL_MS 1000

int main(void)
{
    /* Reserve D7 for future status indications; leave all channels off. */
    (void)monitor_rgb_init();
    struct monitor_reading reading = {0};
    struct battery_status battery = {0};
    int sensor_error = monitor_sensor_init();
    int power_error = monitor_power_init();
    int display_error = monitor_display_init();
    int64_t last_sample_start = -1;
    int64_t next_report = 0;
    bool was_connected = false;

    while (1) {
        int64_t now = k_uptime_get();
        if (last_sample_start < 0 ||
            now - last_sample_start >= monitor_sampling_interval_ms()) {
            last_sample_start = now;
            sensor_error = monitor_sensor_read(&reading);
            power_error = monitor_power_read(&battery);
            (void)monitor_display_update(&reading, &battery);
        }
        bool connected = false;
        int usb_error = monitor_power_usb_present(&connected);
        connected = usb_error == 0 && connected;
        now = k_uptime_get();
        if (connected && (!was_connected || now >= next_report)) {
            power_error = monitor_power_read(&battery);
            monitor_diagnostics_report(&reading, &battery, sensor_error,
                                        power_error, display_error);
            next_report = now + DIAGNOSTIC_INTERVAL_MS;
        }
        was_connected = connected;
        k_sleep(K_MSEC(USB_POLL_INTERVAL_MS));
    }
    return 0;
}
