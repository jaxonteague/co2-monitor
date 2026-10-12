#ifndef CO2_MONITOR_H
#define CO2_MONITOR_H

#include <stdbool.h>
#include <stdint.h>

#define MONITOR_SAMPLE_DEFAULT_MS (5U * 60U * 1000U)
#define MONITOR_SAMPLE_MIN_MS 5000U
#define MONITOR_SAMPLE_MAX_MS (10U * 60U * 1000U)
#define MONITOR_BATTERY_WARN_MV 3400
#define MONITOR_BATTERY_CRITICAL_MV 3200
#define MONITOR_BATTERY_RECOVER_MV 3500
#define MONITOR_BATTERY_CHECK_MS 30000U
#define MONITOR_SENSOR_MAX_RETRIES 2U
/* Keep the hardware watchdog running through the longest permitted idle. */
#define MONITOR_WATCHDOG_TIMEOUT_MS (MONITOR_SAMPLE_MAX_MS + 30000U)

uint32_t monitor_sampling_interval_ms(void);
/* Takes effect on the next scheduler check, relative to the last sample start. */
int monitor_sampling_set_interval_ms(uint32_t requested_ms);

/* Shared data for the display and any future transport. No radio dependencies. */
struct monitor_reading {
    int64_t timestamp_ms;
    int32_t co2_ppm;
    int32_t temperature_millic;
    int32_t humidity_millipercent;
    bool valid;
};

struct battery_status {
    int32_t voltage_mv;
    bool voltage_valid;
    bool charging;
    bool charging_valid;
    bool usb_present;
    bool usb_valid;
    uint8_t charger_status;
    uint8_t charger_error;
    bool charger_status_valid;
    uint8_t rough_percent;
    bool rough_percent_valid;
};

int monitor_sensor_init(void);
/* D7 on/off channels; no PWM, blinking policy or BLE dependencies yet. */
int monitor_rgb_init(void);
int monitor_rgb_set(bool red, bool green, bool blue);
struct monitor_sensor_result {
    int measurement_error;
    int sleep_error;
    bool sleep_attempted;
    uint32_t duration_ms;
};

struct monitor_diagnostic_status {
    int64_t last_sample_start;
    uint32_t attempts;
    uint32_t samples_ok;
    uint32_t samples_failed;
    uint32_t consecutive_failures;
    uint32_t sleep_failures;
    uint32_t power_failures;
    int sensor_init_error;
    int rgb_init_error;
    int power_error;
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

enum monitor_battery_level {
    MONITOR_BATTERY_NORMAL,
    MONITOR_BATTERY_LOW,
    MONITOR_BATTERY_CRITICAL,
};
struct monitor_battery_policy {
    enum monitor_battery_level level;
    uint8_t critical_readings;
    bool measurement_valid;
};
void monitor_battery_policy_update(struct monitor_battery_policy *policy,
                                   const struct battery_status *battery);
int monitor_sensor_recover(int *bus_error);
int monitor_watchdog_init(void);
int monitor_watchdog_feed(void);
int monitor_diagnostics_usb(bool connected);
#define MONITOR_POWER_EVENT_USB 1U
#define MONITOR_POWER_EVENT_CHARGER 2U
#define MONITOR_POWER_EVENT_WARNING 4U
int monitor_power_interrupts_init(int *warning_error);
uint32_t monitor_power_take_events(void);
bool monitor_power_warning_active(void);
void monitor_notify_event(void);
void monitor_wait_until(int64_t deadline_ms);

int monitor_sensor_read(struct monitor_reading *reading,
                        struct monitor_sensor_result *result);
int monitor_display_init(void);
int monitor_display_update(const struct monitor_reading *reading,
                           const struct battery_status *battery);
int monitor_power_init(void);
int monitor_power_read(struct battery_status *battery);
int monitor_power_usb_present(bool *present);
uint8_t monitor_battery_rough_percent(int32_t voltage_mv);
void monitor_diagnostics_report(const struct monitor_reading *reading,
    const struct battery_status *battery, const struct monitor_diagnostic_status *status,
    const struct monitor_battery_policy *policy);
#define MONITOR_COMMAND_STATUS 1U
#define MONITOR_COMMAND_SAMPLE 2U
void monitor_diagnostics_init(void);
void monitor_diagnostics_startup(const struct monitor_diagnostic_status *status);
uint32_t monitor_diagnostics_commands(bool usb_connected, int64_t last_sample_start);

#endif
