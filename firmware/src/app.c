/**
 * @file app.c
 * @brief Coordinate power events, battery checks, sampling, UART reports and sleep deadlines.
 */

#include "app.h"
#include "board_io.h"
#include "diagnostics.h"
#include "epaper.h"
#include "events.h"
#include "power.h"
#include "sampling.h"
#include "sensors.h"
#include "watchdog.h"
#include <errno.h>
#include <zephyr/kernel.h>

/* Application-owned runtime state and deadlines; accessed only by the main thread. */
struct app_state {
    struct monitor_reading reading;
    struct battery_status battery;
    struct monitor_diagnostic_status status;
    int64_t next_report;
    int64_t next_usb_check;
    int64_t next_usb_battery_check;
    bool connected;
    bool warning_was_active;
    int64_t last_display_refresh;
    bool display_pending;
    bool battery_refreshed;
    int64_t conditioning_finish_at;
    int64_t calibration_notice_until;
};
static struct app_state app;

/** @brief Reset application state and initialize modules in dependency order. */
void app_init(void)
{
    app = (struct app_state){.status = {.last_sample_start = -1},
                             .last_display_refresh = -1};
    app.status.watchdog_init_error = watchdog_init();
    app.status.board_io_init_error = board_io_init();
    app.status.button_init_error = user_button_init();
    diagnostics_init();
    app.status.status_rgb_init_error = status_rgb_init();
    app.status.sensor_init_error = sensor_init();
    app.status.power_idle_init_error = power_idle_init();
    app.status.power_init_error = power_init();
    app.status.power_irq_error = power_interrupts_init(&app.status.power_warning_error);
}

/**
 * @brief Suspend normal work during power loss and reschedule checks after recovery.
 * @return true if the warning is active and normal work must be skipped.
 */
static bool handle_power_warning(void)
{
    app.status.power_warning_active = power_warning_active();
    if (app.status.power_warning_active) {
        if (!app.warning_was_active) { app.status.power_warning_events++; }
        app.warning_was_active = true;
        app.battery.critical = true;
        app.status.recovery_pending = false;
        app.connected = false;
        (void)diagnostics_usb(false);
        /* POF is imminent: avoid new I2C, sampling and UART work. The
         * hardware may cut VSYS before the main thread can react. */
        return true;
    }
    if (app.warning_was_active) {
        app.warning_was_active = false;
        /* Supply integrity was uncertain: do not count this gap as commissioning. */
        if (sensor_commission_status().active) {
            app.status.critical_sleep_error = sensor_sleep();
        }
        app.next_usb_check = 0;
        app.next_usb_battery_check = 0;
        app.status.last_sample_start = -1;
    }
    return false;
}

/**
 * @brief Update USB presence on PMIC events or fallback polling and handle insertion.
 * @param now Uptime captured at the start of this iteration.
 * @param power_events Pending PMIC event flags.
 * @return true if USB was newly detected this iteration.
 */
static bool update_usb(int64_t now, uint32_t power_events)
{
    bool inserted = false;
    if (now >= app.next_usb_check ||
        (power_events & (MONITOR_POWER_EVENT_USB | MONITOR_POWER_EVENT_CHARGER))) {
        bool present = false;
        int usb_error = power_usb_present(&present);
        inserted = !app.connected && usb_error == 0 && present;
        app.connected = usb_error == 0 && present;
        (void)diagnostics_usb(app.connected);
        /* Poll only as degraded fallback if IRQ setup/status access fails. */
        app.next_usb_check = (app.status.power_irq_error != 0 || usb_error != 0) ?
            k_uptime_get() + POWER_USB_FALLBACK_POLL_INTERVAL_MS : INT64_MAX;
        if (app.connected) {
            if (app.battery.critical) { app.status.last_sample_start = -1; }
            app.battery.critical = false;
            app.battery.critical_readings = 0;
        }
        if (inserted) {
            app.next_usb_battery_check = now;
            diagnostics_startup(&app.status);
        }
    }
    return inserted;
}

/** @brief Acquire at most one PMIC measurement snapshot per application iteration. */
static void refresh_battery(void)
{
    if (!app.battery_refreshed) {
        (void)power_read(&app.battery);
        app.battery_refreshed = true;
    }
}

/**
 * @brief Check battery on application wakes without USB, or at USB policy deadlines.
 * @param now Uptime captured at the start of this iteration.
 */
static void check_battery(int64_t now)
{
    if (!app.connected || now >= app.next_usb_battery_check) {
        refresh_battery();
        bool was_critical = app.battery.critical;
        power_battery_update(&app.battery);
        app.next_usb_battery_check = k_uptime_get() + BATTERY_USB_POLICY_INTERVAL_MS;
        if (app.battery.critical && !was_critical) {
            app.status.critical_sleep_error = sensor_sleep();
            app.status.recovery_pending = false;
        }
        if (was_critical && !app.battery.critical) {
            app.status.last_sample_start = -1;
        }
    }
}

/** @brief Start/finish a button-requested conditioning cycle and time its display notice. */
static void process_conditioning(void)
{
    bool requested = user_button_take_conditioning_request();
    if (requested && !app.status.conditioning_active && app.calibration_notice_until == 0) {
        app.status.conditioning_error = app.battery.critical ? -EACCES : sensor_condition_begin();
        if (app.status.conditioning_error == 0) {
            app.status.conditioning_active = true;
            app.status.conditioning_cycles++;
            app.status.recovery_pending = false;
            app.conditioning_finish_at = k_uptime_get() + SENSOR_CONDITIONING_WAIT_MS;
            app.status.epaper_init_error = epaper_init();
            app.status.epaper_active = app.status.epaper_init_error == 0;
            if (app.status.epaper_active) {
                app.status.epaper_update_error = epaper_show_calibrating();
                if (app.status.epaper_update_error == 0) { app.status.epaper_refreshes++; }
            }
            /* Count 30 seconds from the completed notice refresh, not from button press. */
            app.calibration_notice_until = k_uptime_get() + EPAPER_CALIBRATION_NOTICE_MS;
        }
    }
    if (app.status.conditioning_active && k_uptime_get() >= app.conditioning_finish_at) {
        int ret = sensor_condition_finish(!app.battery.critical);
        if (ret != -EAGAIN) {
            app.status.conditioning_error = ret;
            app.status.conditioning_active = false;
            app.status.last_sample_start = -1; /* Obtain a fresh post-conditioning reading. */
        }
    }
    if (app.calibration_notice_until != 0 && k_uptime_get() >= app.calibration_notice_until) {
        app.calibration_notice_until = 0;
        app.display_pending = true;
        app.last_display_refresh = -1; /* Restore the normal screen without a five-minute wait. */
    }
}

/** @brief Execute the explicit UART reset request without tying calibration to boot links. */
static void process_factory_reset(uint32_t commands)
{
    if (!(commands & MONITOR_COMMAND_FACTORY_RESET)) { return; }
    app.status.factory_reset_attempted = true;
    app.status.factory_reset_error = app.battery.critical ? -EACCES : sensor_factory_reset();
    if (app.status.factory_reset_error != -EBUSY && app.status.factory_reset_error != -EACCES) {
        /* The reset may have executed even when its reply was lost or corrupt. */
        app.reading.valid = false;
        app.status.last_sample_start = -1;
        app.status.recovery_pending = false;
    }
}

/**
 * @brief Run due scheduled, manual or recovery sampling unless battery policy pauses it.
 * @param commands UART command action flags from this iteration.
 */
static void sample_if_due(uint32_t commands)
{
    if (app.status.conditioning_active) { return; }
    bool forced = (commands & MONITOR_COMMAND_SAMPLE) != 0 &&
                  !sensor_commission_status().active;
    int64_t now = k_uptime_get();
    bool retry_due = app.status.recovery_pending &&
                     now - app.status.last_sample_start >= MONITOR_SAMPLE_MIN_MS;
    bool sample_due = app.status.last_sample_start < 0 || forced ||
                      now - app.status.last_sample_start >= sampling_interval_ms();
    if (!app.battery.critical && (retry_due || sample_due)) {
        sampling_take(&app.reading, &app.status, retry_due);
    }
}

/**
 * @brief Report on UART deadlines, commands or USB events, without charger-event flooding.
 * @param inserted true if USB was newly detected this iteration.
 * @param commands UART command action flags from this iteration.
 * @param power_events Pending PMIC event flags from this iteration.
 */
static void report_if_due(bool inserted, uint32_t commands, uint32_t power_events)
{
    int64_t now = k_uptime_get();
    /* Charger events are still processed, but do not bypass the report interval.
     * In particular, no battery can cause repeated charge-completed events.
     */
    bool usb_event = (power_events & MONITOR_POWER_EVENT_USB) != 0;
    if (app.connected && (inserted || commands != 0 || usb_event || now >= app.next_report)) {
        refresh_battery();
        diagnostics_report(&app.reading, &app.battery, &app.status);
        app.next_report = k_uptime_get() + DIAGNOSTICS_REPORT_INTERVAL_MS;
    }
}

/**
 * @brief Activate the panel on request, then refresh on samples and manual display requests.
 * @param commands UART actions; display enables the panel and requests a full refresh.
 * @param sampled Whether a sample was attempted this iteration.
 */
static void update_display(uint32_t commands, bool sampled)
{
    if (app.battery.critical || app.calibration_notice_until != 0) { return; }
    bool requested = (commands & MONITOR_COMMAND_DISPLAY) != 0;
    if (requested) {
        app.status.epaper_init_error = epaper_init();
        app.status.epaper_active = app.status.epaper_init_error == 0;
    }
    if (requested || sampled) { app.display_pending = true; }
    if (!app.status.epaper_active || !app.display_pending) { return; }
    /* Fast test sampling must not speed up automatic panel refreshes.
     * Explicit display commands retain the driver's 30-second limit outside commissioning. */
    if ((!requested || sensor_commission_status().active) && app.last_display_refresh >= 0 &&
        k_uptime_get() - app.last_display_refresh < EPAPER_REFRESH_INTERVAL_MS) { return; }
    bool stale = sampling_reading_stale(&app.reading, &app.status.sensor, k_uptime_get());
    int ret = epaper_update(&app.reading, &app.battery, stale);
    app.status.epaper_update_error = ret;
    app.display_pending = false;
    if (ret == 0) {
        app.status.epaper_refreshes++;
        app.last_display_refresh = k_uptime_get();
    }
    /* EAGAIN is refresh throttling, not a sensor error or a reason to wake again. */
}

/** @brief Process one iteration in power, battery, sampling and reporting order. */
void app_process(void)
{
    app.battery_refreshed = false;
    int64_t now = k_uptime_get();
    uint32_t power_events = power_take_events();
    if (power_events != 0) { app.status.power_events++; }
    if (handle_power_warning()) { return; }

    bool inserted = update_usb(now, power_events);
    check_battery(now);
    process_conditioning();
    uint32_t commands = diagnostics_commands(app.connected, app.status.last_sample_start);
    process_factory_reset(commands);
    uint32_t previous_attempts = app.status.attempts;
    sample_if_due(commands);
    update_display(commands, previous_attempts != app.status.attempts);
    report_if_due(inserted, commands, power_events);
}

/** @brief Feed the watchdog and wait for the next deadline or external event. */
void app_wait(void)
{
    /* During imminent power loss, avoid I2C, sampling and UART work. */
    if (app.status.power_warning_active) {
        app.status.watchdog_feed_error = watchdog_feed();
        events_wait_until(k_uptime_get() + MONITOR_SAMPLE_MAX_MS);
        return;
    }
    app.status.watchdog_feed_error = watchdog_feed();
    /* No polling tick: the RTC wakes us at the next deadline. PMIC and
     * UART callbacks release the semaphore immediately between deadlines. */
    int64_t deadline = app.next_usb_check;
    if (app.status.conditioning_active) {
        deadline = MIN(deadline, app.conditioning_finish_at);
    } else if (!app.battery.critical) {
        uint32_t interval = app.status.recovery_pending ? MONITOR_SAMPLE_MIN_MS :
                            sampling_interval_ms();
        deadline = MIN(deadline, app.status.last_sample_start + interval);
    } else {
        /* Sampling is paused: bound sleep to feed the running watchdog.
         * Battery recovery is checked on this wake, without a battery timer.
         */
        deadline = MIN(deadline, k_uptime_get() + MONITOR_SAMPLE_MAX_MS);
    }
    if (app.connected) {
        deadline = MIN(deadline, app.next_report);
        deadline = MIN(deadline, app.next_usb_battery_check);
    }
    if (app.calibration_notice_until != 0) {
        deadline = MIN(deadline, app.calibration_notice_until);
    }
    if (!app.battery.critical && app.calibration_notice_until == 0 && app.status.epaper_active &&
        app.display_pending && app.last_display_refresh >= 0) {
        deadline = MIN(deadline, app.last_display_refresh + EPAPER_REFRESH_INTERVAL_MS);
    }
    events_wait_until(deadline);
}
