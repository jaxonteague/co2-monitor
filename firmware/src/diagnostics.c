#include "monitor.h"

#include <stdarg.h>
#include <stdio.h>
#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/kernel.h>

static const struct device *const serial = DEVICE_DT_GET(DT_CHOSEN(zephyr_console));

static void usb_print(const char *format, ...)
{
    char line[192];
    bool connected;
    /* Fail closed: a failed USB-status read never enables UART output. */
    if (!device_is_ready(serial) ||
        monitor_power_usb_present(&connected) != 0 || !connected) {
        return;
    }
    va_list args;
    va_start(args, format);
    int length = vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    if (length < 0) {
        return;
    }
    size_t count = (size_t)length < sizeof(line) ? (size_t)length : sizeof(line) - 1;
    for (size_t i = 0; i < count; ++i) {
        uart_poll_out(serial, (unsigned char)line[i]);
    }
}

void monitor_diagnostics_report(const struct monitor_reading *reading,
    const struct battery_status *battery, int sensor_error, int power_error,
    int display_error)
{
    usb_print("\r\n[diag] uptime_ms=%lld usb=present sensor_rc=%d power_rc=%d display_rc=%d\r\n",
              (long long)k_uptime_get(), sensor_error, power_error, display_error);
    if (reading->valid) {
        usb_print("[sampling] interval_ms=%u reading_age_ms=%lld\r\n",
                  (unsigned int)monitor_sampling_interval_ms(),
                  (long long)(k_uptime_get() - reading->timestamp_ms));
        usb_print("[sensor] co2_ppm=%d temperature_mC=%d humidity_milli_pct=%d\r\n",
                  reading->co2_ppm, reading->temperature_millic,
                  reading->humidity_millipercent);
    } else {
        usb_print("[sensor] unavailable\r\n");
    }
    if (battery->voltage_valid) {
        usb_print("[battery] voltage_mV=%d rough_pct=%d estimate_valid=%d uncalibrated=1 usb_bias_possible=1\r\n",
                  battery->voltage_mv, battery->rough_percent, battery->rough_percent_valid);
    } else {
        usb_print("[battery] voltage unavailable\r\n");
    }
    if (battery->charger_status_valid) {
        usb_print("[pmic] charger_status=0x%02x charger_error=0x%02x charging_config=enabled charge_target_mA=500 ntc=none\r\n",
                  battery->charger_status, battery->charger_error);
    }
}
