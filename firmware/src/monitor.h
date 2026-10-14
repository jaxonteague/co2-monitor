/**
 * @file monitor.h
 * @brief Declare shared firmware data, configurable thresholds, event flags, and module interfaces.
 */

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

/**
 * @brief Read the current runtime sampling interval atomically.
 *
 * @return Current sampling interval in milliseconds.
 */
uint32_t monitor_sampling_interval_ms(void);

/**
 * @brief Validate and update the sampling interval, then wake the scheduler to recompute its
 * deadline.
 *
 * @param requested_ms Requested interval in milliseconds within
 * MONITOR_SAMPLE_MIN_MS..MONITOR_SAMPLE_MAX_MS.
 *
 * @return 0 on success, or -EINVAL outside the allowed range; rejected values leave the interval
 * unchanged.
 * @note Changes are evaluated relative to the last sample start.
 */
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

/**
 * @brief Check STCC4 readiness and place it in sleep mode without resetting calibration.
 *
 * @return 0 on successful sleep setup, or a negative readiness, I2C, or unsupported error.
 */
int monitor_sensor_init(void);

/**
 * @brief Configure D7 status RGB GPIOs as inactive outputs and mark the module ready.
 *
 * @return 0 after all channels are configured off, or a negative GPIO/readiness error.
 */
int monitor_status_rgb_init(void);

/**
 * @brief Set D7 red, green, and blue channels independently without PWM or a blinking policy.
 *
 * @param red true turns the red channel on; false turns it off.
 * @param green true turns the green channel on; false turns it off.
 * @param blue true turns the blue channel on; false turns it off.
 *
 * @return 0 on success, or a negative error; earlier channels may already be changed if a later
 * write fails.
 */
int monitor_status_rgb_set(bool red, bool green, bool blue);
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
    int status_rgb_init_error;
    int board_io_init_error;
    int power_idle_init_error;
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

/**
 * @brief Update voltage warning and critical state with confirmation and recovery hysteresis.
 *
 * @param policy Battery policy state to update; must not be null.
 * @param battery Latest battery and USB measurement snapshot.
 */
void monitor_battery_policy_update(struct monitor_battery_policy *policy,
                                   const struct battery_status *battery);

/**
 * @brief Attempt I2C bus recovery and re-synchronize STCC4 wake/sleep without a shared-bus reset.
 *
 * @param bus_error Output for the I2C bus-recovery result, independent of wake/sleep
 * synchronization.
 *
 * @return 0 if wake/sleep synchronization succeeds, or a negative setup or I2C error. See
 * bus_error separately.
 */
int monitor_sensor_recover(int *bus_error);

/**
 * @brief Install and start the hardware watchdog, running through sleep and pausing on debugger
 * halt.
 *
 * @return 0 on successful setup, or a negative device or watchdog-driver error.
 */
int monitor_watchdog_init(void);

/**
 * @brief Feed the configured watchdog from the main loop so other threads cannot hide a
 * main-loop stall.
 *
 * @return 0 on success, or a negative error if setup failed or feeding fails.
 */
int monitor_watchdog_feed(void);

/**
 * @brief Resume or suspend UART for USB state changes and discard partial commands at transitions.
 *
 * @param connected Whether confirmed USB presence permits an active UART.
 *
 * @return 0 on successful transition or unchanged healthy state, or a negative UART
 * power-management error.
 */
int monitor_diagnostics_usb(bool connected);
#define MONITOR_POWER_EVENT_USB 1U
#define MONITOR_POWER_EVENT_CHARGER 2U
#define MONITOR_POWER_EVENT_WARNING 4U
/**
 * @brief Configure the power-warning signal and register USB/charger interrupt callbacks.
 *
 * @param warning_error Output for power-loss-warning setup, independent of IRQ registration.
 *
 * @return 0 if IRQ registration succeeds, or a negative error. Warning setup has its own output
 * status.
 */
int monitor_power_interrupts_init(int *warning_error);

/**
 * @brief Atomically retrieve and clear accumulated power-event flags.
 *
 * @return Bitmask of MONITOR_POWER_EVENT_* flags received since the previous call.
 */
uint32_t monitor_power_take_events(void);

/**
 * @brief Read the live power-loss-warning GPIO when warning setup succeeded.
 *
 * @return true only when warning setup succeeded and the GPIO is currently active.
 */
bool monitor_power_warning_active(void);

/**
 * @brief Signal the main-loop semaphore from thread or interrupt context without losing a
 * pending wake-up.
 */
void monitor_notify_event(void);

/**
 * @brief Wait for an event or an absolute uptime deadline; return immediately if the deadline
 * has passed.
 *
 * @param deadline_ms Absolute Zephyr uptime deadline in milliseconds.
 */
void monitor_wait_until(int64_t deadline_ms);

/**
 * @brief Wake STCC4, acquire CO2/temperature/humidity, and attempt sleep even after a
 * measurement failure.
 *
 * @param reading Output candidate sensor reading, cleared before acquisition; must not be null.
 * @param result Output for measurement timing and separate measurement/sleep errors; must not be
 * null.
 *
 * @return 0 on success; otherwise the measurement error, or the sleep error if measurement
 * succeeded.
 */
int monitor_sensor_read(struct monitor_reading *reading,
                        struct monitor_sensor_result *result);

/**
 * @brief Check display readiness if the deferred display driver is enabled.
 *
 * @return 0 if the display is ready, -ENODEV if not ready, or -ENOTSUP while display support is
 * disabled.
 */
int monitor_display_init(void);

/**
 * @brief Validate display inputs and reserve the future drawing/refresh interface.
 *
 * @param reading Last valid sensor reading to report or display.
 * @param battery Latest battery and USB measurement snapshot.
 *
 * @return -EINVAL for null inputs, otherwise -ENOTSUP until display drawing is implemented.
 */
int monitor_display_update(const struct monitor_reading *reading,
                           const struct battery_status *battery);

/**
 * @brief Apply confirmed charger enable settings and keep the PMIC-driven blue LED off.
 *
 * @return 0 on successful setup, or a negative device, charger, or LED-driver error.
 */
int monitor_power_init(void);

/**
 * @brief Disable unused PMIC outputs and put unconnected GPIO3/4 into fixed low states.
 * @return 0 on success, or the first PMIC/device error; -ENOTSUP without peripherals.
 */
int monitor_power_idle_init(void);

/**
 * @brief Switch the future e-paper LSOUT2 supply, initially off; call from the main thread.
 * @param enabled true powers EINK_3V; false switches it off.
 * @return 0 on success, a driver error, or -ENOTSUP without peripherals.
 */
int eink_power_set(bool enabled);

/**
 * @brief Disconnect unused MCU pins and enable internal pull-ups on Link 1/2.
 * @return 0 on success, or the first GPIO/device error.
 */
int monitor_board_io_init(void);

/**
 * @brief Read USB, battery voltage, charger status, and rough charge percentage with explicit
 * validity flags.
 *
 * @param battery Output battery snapshot with per-field validity flags.
 *
 * @return 0 if all requested reads succeed, or a negative error; inspect validity flags for any
 * acquired fields.
 */
int monitor_power_read(struct battery_status *battery);

/**
 * @brief Query USB power presence through the nPM1300, defaulting the output to false on failure.
 *
 * @param present Output for whether USB power is present; must not be null.
 *
 * @return 0 if USB status was read, or a negative error; present remains false on failure.
 */
int monitor_power_usb_present(bool *present);

/**
 * @brief Estimate uncalibrated charge percentage linearly from battery voltage, clamped to 0..100.
 *
 * @param voltage_mv Battery terminal voltage in millivolts.
 *
 * @return Approximate percentage clamped to 0..100; not a calibrated fuel-gauge result.
 */
uint8_t monitor_battery_rough_percent(int32_t voltage_mv);

/**
 * @brief Print current readings, sampling health, battery policy, wake events, and watchdog status.
 *
 * @param reading Last valid sensor reading to report or display.
 * @param battery Latest battery and USB measurement snapshot.
 * @param status Current initialization results and diagnostic counters.
 * @param policy Current battery policy state.
 */
void monitor_diagnostics_report(const struct monitor_reading *reading,
    const struct battery_status *battery, const struct monitor_diagnostic_status *status,
    const struct monitor_battery_policy *policy);
#define MONITOR_COMMAND_STATUS 1U
#define MONITOR_COMMAND_SAMPLE 2U
/**
 * @brief Capture reset flags, register UART reception, and initially suspend the UART.
 */
void monitor_diagnostics_init(void);

/**
 * @brief Print the saved boot/reset information, configuration, and command help when USB
 * permits output.
 *
 * @param status Current initialization results and diagnostic counters.
 */
void monitor_diagnostics_startup(const struct monitor_diagnostic_status *status);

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
uint32_t monitor_diagnostics_commands(bool usb_connected, int64_t last_sample_start);

#endif
