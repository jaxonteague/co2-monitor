/**
 * @file diagnostics.h
 * @brief Declare UART diagnostics, commands and application health counters.
 */

#ifndef CO2_DIAGNOSTICS_H
#define CO2_DIAGNOSTICS_H

#include "monitor.h"
#include "power.h"
#include "sensors.h"

#define DIAGNOSTICS_REPORT_INTERVAL_MS 5000U

#define MONITOR_COMMAND_STATUS 1U
#define MONITOR_COMMAND_SAMPLE 2U
#define MONITOR_COMMAND_DISPLAY 4U
#define MONITOR_COMMAND_FACTORY_RESET 8U

struct monitor_diagnostic_status {
    int64_t last_sample_start;
    uint32_t attempts;
    uint32_t samples_ok;
    uint32_t samples_failed;
    uint32_t consecutive_failures;
    uint32_t sleep_failures;
    int sensor_init_error;
    int status_rgb_init_error;
    int board_io_init_error;
    int button_init_error;
    bool conditioning_active;
    uint32_t conditioning_cycles;
    int conditioning_error;
    bool factory_reset_attempted;
    int factory_reset_error;
    int power_idle_init_error;
    int power_init_error;
    bool epaper_active;
    int epaper_init_error;
    int epaper_update_error;
    uint32_t epaper_refreshes;
    uint32_t recovery_attempts;
    uint32_t recoveries_ok;
    uint32_t recoveries_exhausted;
    uint8_t retries_used;
    bool recovery_pending;
    int recovery_bus_error;
    int recovery_sync_error;
    int watchdog_init_error;
    int watchdog_feed_error;
    int critical_sleep_error;
    int power_irq_error;
    int power_warning_error;
    uint32_t power_events;
    uint32_t power_warning_events;
    bool power_warning_active;
    struct monitor_sensor_result sensor;
};

/**
 * @brief Capture reset flags, register UART reception, and initially suspend the UART.
 */
void diagnostics_init(void);

/**
 * @brief Resume or suspend UART for USB state changes and discard partial commands at transitions.
 *
 * @param connected Whether confirmed USB presence permits an active UART.
 *
 * @return 0 on successful transition or unchanged healthy state, or a negative UART
 * power-management error.
 */
int diagnostics_usb(bool connected);

/**
 * @brief Print the saved boot/reset information, configuration, and command help when USB
 * permits output.
 *
 * @param status Current initialization results and diagnostic counters.
 */
void diagnostics_startup(const struct monitor_diagnostic_status *status);

/**
 * @brief Print current readings, sampling health, battery policy, wake events, and watchdog status.
 *
 * @param reading Last valid sensor reading to report or display.
 * @param battery Latest battery and USB measurement snapshot.
 * @param status Current initialization results and diagnostic counters.
 */
void diagnostics_report(const struct monitor_reading *reading,
    const struct battery_status *battery, const struct monitor_diagnostic_status *status);

/**
 * @brief Process a bounded batch of UART input and discard malformed, overflowing, or
 * disconnected commands.
 *
 * @param usb_connected Whether commands may be processed under the current USB connection state.
 * @param last_sample_start Uptime in milliseconds at the last measurement start, or -1 before
 * the first sample.
 *
 * @return Combined MONITOR_COMMAND_* action flags for the processed input batch.
 */
uint32_t diagnostics_commands(bool usb_connected, int64_t last_sample_start);

#endif
