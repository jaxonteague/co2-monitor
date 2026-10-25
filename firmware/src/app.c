/**
 * @file app.c
 * @brief Coordinate power events, battery checks, sampling, UART reports and sleep deadlines.
 */

#include "app.h"
#include "monitor.h"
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
};
static struct app_state app;

/** @brief Reset application state and initialize modules in dependency order. */
void app_init(void)
{
    app = (struct app_state){.status = {.last_sample_start = -1},
                             .last_display_refresh = -1};
    app.status.watchdog_init_error = watchdog_init();
    app.status.board_io_init_error = board_io_init();
    diagnostics_init();
    app.status.status_rgb_init_error = status_rgb_init();
    app.status.sensor_init_error = sensor_init();
    app.status.power_idle_init_error = power_idle_init();
    app.status.power_init_error = power_init();
    app.status.power_irq_error = power_interrupts_init(&app.status.power_warning_error);
    if (app.status.sensor_init_error == 0) {
        app.status.sensor_init_error = sensor_commission_start(
            app.status.board_io_init_error == 0 &&
            (board_io_links() & BOARD_LINK_COMMISSIONING) != 0);
    }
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
            app.status.critical_sleep_error = sensor_init();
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

/**
 * @brief Check battery on application wakes without USB, or at USB policy deadlines.
 * @param now Uptime captured at the start of this iteration.
 */
static void check_battery(int64_t now)
{
    if (!app.connected || now >= app.next_usb_battery_check) {
        (void)power_read(&app.battery);
        bool was_critical = app.battery.critical;
        power_battery_update(&app.battery);
        app.next_usb_battery_check = k_uptime_get() + BATTERY_USB_POLICY_INTERVAL_MS;
        if (app.battery.critical && !was_critical) {
            app.status.critical_sleep_error = sensor_init();
            app.status.recovery_pending = false;
        }
        if (was_critical && !app.battery.critical) {
            app.status.last_sample_start = -1;
        }
    }
}

/**
 * @brief Run due scheduled, manual or recovery sampling unless battery policy pauses it.
 * @param commands UART command action flags from this iteration.
 */
static void sample_if_due(uint32_t commands)
{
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
        (void)power_read(&app.battery);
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
    if (app.battery.critical) { return; }
    bool requested = (commands & MONITOR_COMMAND_DISPLAY) != 0;
    if (requested) {
        app.status.epaper_init_error = epaper_init();
        app.status.epaper_active = app.status.epaper_init_error == 0;
    }
    if (requested || sampled) { app.display_pending = true; }
    if (!app.status.epaper_active || !app.display_pending) { return; }
    /* The sensor runs independently at 1 Hz; UART/power events must not make
     * the panel refresh more often during commissioning. */
    if (sensor_commission_status().active && app.last_display_refresh >= 0 &&
        k_uptime_get() - app.last_display_refresh < MONITOR_SAMPLE_DEFAULT_MS) { return; }
    int ret = epaper_update(&app.reading, &app.battery);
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
    int64_t now = k_uptime_get();
    uint32_t power_events = power_take_events();
    if (power_events != 0) { app.status.power_events++; }
    if (handle_power_warning()) { return; }

    bool inserted = update_usb(now, power_events);
    check_battery(now);
    uint32_t commands = diagnostics_commands(app.connected, app.status.last_sample_start);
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
    if (!app.battery.critical) {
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
    if (!app.battery.critical && sensor_commission_status().active && app.status.epaper_active &&
        app.display_pending && app.last_display_refresh >= 0) {
        deadline = MIN(deadline, app.last_display_refresh + MONITOR_SAMPLE_DEFAULT_MS);
    }
    events_wait_until(deadline);
}
