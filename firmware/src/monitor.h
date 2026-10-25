/**
 * @file monitor.h
 * @brief Declare shared firmware data, configurable thresholds, event flags, and module interfaces.
 */

#ifndef CO2_MONITOR_H
#define CO2_MONITOR_H

#include <stdbool.h>
#include <stdint.h>

/* Periodic UART reporting while USB is connected. */
#define DIAGNOSTICS_REPORT_INTERVAL_MS 5000U
/* USB polling is used only when PMIC interrupts/status are unavailable. */
#define POWER_USB_FALLBACK_POLL_INTERVAL_MS 1000U

#define MONITOR_SAMPLE_DEFAULT_MS (5U * 60U * 1000U)
#define MONITOR_SAMPLE_MIN_MS 5000U
#define MONITOR_SAMPLE_MAX_MS (10U * 60U * 1000U)
#define SENSOR_COMMISSION_DURATION_MS (12U * 60U * 60U * 1000U)
/* JP4 connects LINK2 / P0.26 to ground; links are sampled only at boot. */
#define BOARD_LINK_COMMISSIONING (1U << 1)

struct sensor_commission_status {
    bool requested;
    bool active;
    bool complete; /* Timed run finished; fresh-air exposure is still required. */
    uint32_t elapsed_ms;
    uint32_t restarts;
    int error;
};

/** @brief Return commissioning progress; called from the application thread. */
struct sensor_commission_status sensor_commission_status(void);

/**
 * @brief Select JP4 commissioning at boot and start conditioning/continuous operation.
 * @param enabled True only when the boot link read succeeded and JP4 was fitted.
 * @return Zero on success, or a negative sensor/I2C error.
 */
int sensor_commission_start(bool enabled);
/* Voltage-based sampling protection is independent of the displayed percentage. */
#define BATTERY_RECOVERY_MV 3500
#define BATTERY_CRITICAL_MV 3200
/* USB-powered policy checks only; battery operation checks on existing wakes. */
#define BATTERY_USB_POLICY_INTERVAL_MS 30000U
#define MONITOR_SENSOR_MAX_RETRIES 2U
/* Keep the hardware watchdog running through the longest permitted idle. */
#define MONITOR_WATCHDOG_TIMEOUT_MS (MONITOR_SAMPLE_MAX_MS + 30000U)

/**
 * @brief Read the current runtime sampling interval atomically.
 *
 * @return Current sampling interval in milliseconds.
 */
uint32_t sampling_interval_ms(void);

/**
 * @brief Update the normal sampling interval; commissioning locks it to five minutes.
 *
 * @param requested_ms Requested interval in milliseconds within
 * MONITOR_SAMPLE_MIN_MS..MONITOR_SAMPLE_MAX_MS.
 *
 * @return 0 on success, -EBUSY during commissioning, or -EINVAL outside the allowed range.
 * Rejected values leave the interval unchanged. Called from the application thread.
 * @note Changes are evaluated relative to the last sample start.
 */
int sampling_set_interval_ms(uint32_t requested_ms);

/* Shared data for the display and any future transport. No radio dependencies. */
struct monitor_reading {
    int64_t timestamp_ms;
    int32_t co2_ppm;
    int32_t temperature_millic;
    int32_t humidity_millipercent;
    bool valid;
};

/* Fresh measurements and persistent policy state share one battery interface. */
struct battery_status {
    int32_t voltage_mv;
    bool voltage_valid;
    bool usb_present;
    bool usb_valid;
    uint8_t charger_status;
    uint8_t charger_error;
    bool charger_status_valid;
    uint8_t rough_percent;
    bool rough_percent_valid;
    /* Preserved by power_read(); updated only at battery-policy checkpoints. */
    bool critical;
    uint8_t critical_readings;
    int read_error;
    uint32_t read_failures;
};

/**
 * @brief Stop any commissioning run and put STCC4 to sleep without resetting ASC history.
 * An unfinished JP4 run restarts on the next allowed reading.
 *
 * @return 0 on successful sleep setup, or a negative readiness, I2C, or unsupported error.
 */
int sensor_init(void);

/**
 * @brief Configure D7 status RGB GPIOs as inactive outputs and mark the module ready.
 *
 * @return 0 after all channels are configured off, or a negative GPIO/readiness error.
 */
int status_rgb_init(void);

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
int status_rgb_set(bool red, bool green, bool blue);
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
    int sensor_init_error;
    int status_rgb_init_error;
    int board_io_init_error;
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
 * @brief Pause sampling after confirmed critical voltage; resume on USB or voltage recovery.
 *
 * @param battery Fresh measurements and persistent policy state to update; must not be null.
 */
void power_battery_update(struct battery_status *battery);

/**
 * @brief Take a scheduled or recovery sample and update last-good readings and recovery counters.
 * @param reading Last-good reading, replaced only after a successful measurement.
 * @param status Sampling diagnostics and recovery state to update.
 * @param retry true attempts sensor recovery first; false starts a fresh sampling cycle.
 */
void sampling_take(struct monitor_reading *reading,
                   struct monitor_diagnostic_status *status, bool retry);

/**
 * @brief Attempt I2C bus recovery and re-synchronize STCC4 wake/sleep without a shared-bus reset.
 *
 * @param bus_error Output for the I2C bus-recovery result, independent of wake/sleep
 * synchronization.
 *
 * @return 0 if wake/sleep synchronization succeeds, or a negative setup or I2C error. See
 * bus_error separately.
 */
int sensor_recover(int *bus_error);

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

/**
 * @brief Resume or suspend UART for USB state changes and discard partial commands at transitions.
 *
 * @param connected Whether confirmed USB presence permits an active UART.
 *
 * @return 0 on successful transition or unchanged healthy state, or a negative UART
 * power-management error.
 */
int diagnostics_usb(bool connected);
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
int power_interrupts_init(int *warning_error);

/**
 * @brief Atomically retrieve and clear accumulated power-event flags.
 *
 * @return Bitmask of MONITOR_POWER_EVENT_* flags received since the previous call.
 */
uint32_t power_take_events(void);

/**
 * @brief Read the live power-loss-warning GPIO when warning setup succeeded.
 *
 * @return true only when warning setup succeeded and the GPIO is currently active.
 */
bool power_warning_active(void);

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

/**
 * @brief Read commissioning data, or acquire a normal single shot followed by sleep.
 *
 * @param reading Output candidate sensor reading, cleared before acquisition; must not be null.
 * @param result Output for measurement timing and separate measurement/sleep errors; must not be
 * null.
 *
 * @return 0 on success; otherwise the measurement error, or the sleep error if measurement
 * succeeded.
 */
int sensor_read(struct monitor_reading *reading,
                        struct monitor_sensor_result *result);

/**
 * @brief Power and initialize the panel, SPI/DBI drivers and CFB on explicit activation.
 *
 * @return 0 if ready, or a negative power, driver or framebuffer error.
 */
int epaper_init(void);

/**
 * @brief Compose live values and a procedural frame, then perform one full refresh.
 *
 * @param reading Last valid sensor reading to report or display.
 * @param battery Latest battery and USB measurement snapshot.
 *
 * @return 0 on success, -EACCES before activation, -EAGAIN inside the minimum refresh
 * interval, or a negative drawing/driver error. Commissioning may schedule a pending refresh.
 */
int epaper_update(const struct monitor_reading *reading,
                           const struct battery_status *battery);

/**
 * @brief Apply confirmed charger enable settings and keep the PMIC-driven blue LED off.
 *
 * @return 0 on successful setup, or a negative device, charger, or LED-driver error.
 */
int power_init(void);

/**
 * @brief Disable unused PMIC outputs and put unconnected GPIO3/4 into fixed low states.
 * @return 0 on success, or the first PMIC/device error.
 */
int power_idle_init(void);

/**
 * @brief Switch the epaper LSOUT2 supply, initially off; call from the main thread.
 * @param enabled true powers EINK_3V; false switches it off.
 * @return 0 on success or a negative driver/readiness error.
 */
int epaper_power_set(bool enabled);

/**
 * @brief Read Link 1/2 at boot, then disconnect them and unused MCU pins.
 * @return 0 on success, or the first GPIO/device error.
 */
int board_io_init(void);

/**
 * @brief Return the cached boot link states, valid when board_io_init() succeeded.
 * @return Bit 0 indicates fitted Link 1; bit 1 indicates fitted Link 2.
 */
uint32_t board_io_links(void);

/**
 * @brief Enable P0.22 as an active-low input using only the external PCB pull-up.
 * @return 0 on success, or a negative GPIO error.
 */
int user_button_init(void);

/**
 * @brief Read the raw button state; debounce must be added before assigning actions.
 * @return 1 when pressed, 0 when released, or a negative error if disabled/read failed.
 */
int user_button_read(void);

/**
 * @brief Disconnect the input buffer and disable pulls and sensing until enabled again.
 * @return 0 on success, or a negative GPIO error.
 */
int user_button_disable(void);

/**
 * @brief Enable TP3/P0.20 as an initially LOW output for scope or logic-analyser use.
 * @return 0 on success, or a negative GPIO error.
 */
int debug_testpoint_init(void);

/**
 * @brief Drive TP3 after enabling the output; no automatic pulses are generated.
 * @param high true drives HIGH, false drives LOW.
 * @return 0 on success, or a negative GPIO/readiness error.
 */
int debug_testpoint_set(bool high);

/**
 * @brief Release TP3 to a disconnected, high-impedance state.
 * @return 0 on success, or a negative GPIO error.
 */
int debug_testpoint_disable(void);

/**
 * @brief Read USB, battery voltage, charger status, and rough charge percentage with explicit
 * validity flags.
 *
 * @param battery Battery snapshot to refresh, including read error and cumulative failure count;
 * policy fields are preserved. Initialize the struct to zero before its first use.
 *
 * @return 0 if all requested reads succeed, or a negative error; inspect validity flags for any
 * acquired fields.
 */
int power_read(struct battery_status *battery);

/**
 * @brief Query USB power presence through the nPM1300, defaulting the output to false on failure.
 *
 * @param present Output for whether USB power is present; must not be null.
 *
 * @return 0 if USB status was read, or a negative error; present remains false on failure.
 */
int power_usb_present(bool *present);

/**
 * @brief Estimate charge using a generic voltage lookup curve with integer interpolation.
 *
 * @param voltage_mv Battery terminal voltage in millivolts.
 *
 * @return Approximate percentage clamped to 0..100; not a calibrated fuel-gauge result.
 */
uint8_t power_battery_rough_percent(int32_t voltage_mv);

/**
 * @brief Print current readings, sampling health, battery policy, wake events, and watchdog status.
 *
 * @param reading Last valid sensor reading to report or display.
 * @param battery Latest battery and USB measurement snapshot.
 * @param status Current initialization results and diagnostic counters.
 */
void diagnostics_report(const struct monitor_reading *reading,
    const struct battery_status *battery, const struct monitor_diagnostic_status *status);
#define MONITOR_COMMAND_STATUS 1U
#define MONITOR_COMMAND_SAMPLE 2U
#define MONITOR_COMMAND_DISPLAY 4U
/**
 * @brief Capture reset flags, register UART reception, and initially suspend the UART.
 */
void diagnostics_init(void);

/**
 * @brief Print the saved boot/reset information, configuration, and command help when USB
 * permits output.
 *
 * @param status Current initialization results and diagnostic counters.
 */
void diagnostics_startup(const struct monitor_diagnostic_status *status);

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
