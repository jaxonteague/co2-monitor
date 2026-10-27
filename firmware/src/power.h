/**
 * @file power.h
 * @brief Declare nPM1300 configuration, battery measurements and sampling protection.
 */

#ifndef CO2_POWER_H
#define CO2_POWER_H

#include <stdbool.h>
#include <stdint.h>

/* Voltage protection is independent of the displayed percentage. */
#define BATTERY_RECOVERY_MV 3500
#define BATTERY_CRITICAL_MV 3200
#define BATTERY_USB_POLICY_INTERVAL_MS 30000U
#define POWER_USB_FALLBACK_POLL_INTERVAL_MS 1000U

#define MONITOR_POWER_EVENT_USB 1U
#define MONITOR_POWER_EVENT_CHARGER 2U
#define MONITOR_POWER_EVENT_WARNING 4U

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
 * @brief Pause sampling after confirmed critical voltage; resume on USB or voltage recovery.
 *
 * @param battery Fresh measurements and persistent policy state to update; must not be null.
 */
void power_battery_update(struct battery_status *battery);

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

#endif
