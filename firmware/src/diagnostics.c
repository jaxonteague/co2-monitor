/**
 * @file diagnostics.c
 * @brief Provide USB-gated UART reports and commands, capture reset information, and manage UART
 * power states.
 */

#include "diagnostics.h"
#include "board_io.h"
#include "events.h"
#include "sampling.h"
#include "watchdog.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/drivers/hwinfo.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/ring_buffer.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/pm/device.h>

#define FIRMWARE_VERSION "0.5.0"
/* Configured charge limit, not a live charge-current measurement. */
#define CHARGE_TARGET_MA (DT_PROP(DT_NODELABEL(charger), current_microamp) / 1000U)
static const struct device *const serial = DEVICE_DT_GET(DT_CHOSEN(zephyr_console));
RING_BUF_DECLARE(rx_buffer, 128);
static atomic_t rx_overflow;
static char command_line[48];
static size_t command_length;
static bool discard_line;
static uint32_t reset_cause;
static int reset_error;
static int uart_error;
static int uart_power_error;
static bool serial_active = true;

/**
 * @brief Format and transmit a bounded UART message only while the UART is active and USB
 * presence is confirmed.
 *
 * @param format printf-style message format.
 * @param ... Arguments consumed by the message format.
 */
static void usb_print(const char *format, ...)
{
    char line[192];
    bool connected;
    /* Failed PMIC reads suppress output; USB power need not be a computer. */
    if (!serial_active || !device_is_ready(serial) ||
        power_usb_present(&connected) != 0 || !connected) {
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

/**
 * @brief Buffer incoming UART bytes from interrupt context and notify the main thread.
 *
 * @param dev Device supplied by the callback.
 * @param unused Unused UART callback context.
 */
static void uart_rx(const struct device *dev, void *unused)
{
    ARG_UNUSED(unused);
    uint8_t bytes[16];
    while (uart_irq_update(dev) && uart_irq_rx_ready(dev)) {
        int count = uart_fifo_read(dev, bytes, sizeof(bytes));
        if (count <= 0) {
            break;
        }
        if (ring_buf_put(&rx_buffer, bytes, count) != (uint32_t)count) {
            atomic_set(&rx_overflow, 1);
        }
        events_notify();
    }
}

/**
 * @brief Capture reset flags, register UART reception, and initially suspend the UART.
 */
void diagnostics_init(void)
{
    reset_error = hwinfo_get_reset_cause(&reset_cause);
    if (reset_error == 0) {
        (void)hwinfo_clear_reset_cause();
    }
    uart_error = -ENODEV;
    if (device_is_ready(serial)) {
        uart_error = uart_irq_callback_user_data_set(serial, uart_rx, NULL);
        (void)diagnostics_usb(false);
    }
}

/**
 * @brief Resume or suspend UART for USB state changes and discard partial commands at transitions.
 *
 * @param connected Whether confirmed USB presence permits an active UART.
 *
 * @return 0 on successful transition or unchanged healthy state, or a negative UART
 * power-management error.
 */
int diagnostics_usb(bool connected)
{
    if (!device_is_ready(serial)) { return -ENODEV; }
    if (serial_active == connected) { return uart_power_error; }
    if (connected) {
        uart_power_error = pm_device_action_run(serial, PM_DEVICE_ACTION_RESUME);
        if (uart_power_error != 0) { return uart_power_error; }
        serial_active = true;
    } else {
        uart_irq_rx_disable(serial);
        uart_power_error = pm_device_action_run(serial, PM_DEVICE_ACTION_SUSPEND);
        if (uart_power_error != 0) { return uart_power_error; }
        serial_active = false;
    }
    unsigned int key = irq_lock();
    ring_buf_reset(&rx_buffer);
    atomic_set(&rx_overflow, 0);
    irq_unlock(key);
    command_length = 0;
    discard_line = false;
    if (connected && uart_error == 0) { uart_irq_rx_enable(serial); }
    return 0;
}

/**
 * @brief Print the saved boot/reset information, configuration, and command help when USB
 * permits output.
 *
 * @param status Current initialization results and diagnostic counters.
 */
void diagnostics_startup(const struct monitor_diagnostic_status *status)
{
    usb_print("\r\n[system] firmware=%s reset_flags=0x%08x reset_rc=%d uart_rc=%d\r\n",
              FIRMWARE_VERSION, reset_cause, reset_error, uart_error);
    if (reset_error == 0) {
        /* A zero flag is left unknown: nRF52832 does not identify POR reliably. */
        usb_print("[reset] pin=%d software=%d watchdog=%d lockup=%d wake=%d por=%d brownout=%d\r\n",
                  !!(reset_cause & RESET_PIN), !!(reset_cause & RESET_SOFTWARE),
                  !!(reset_cause & RESET_WATCHDOG), !!(reset_cause & RESET_CPU_LOCKUP),
                  !!(reset_cause & RESET_LOW_POWER_WAKE), !!(reset_cause & RESET_POR),
                  !!(reset_cause & RESET_BROWNOUT));
    }
    usb_print("[config] sample_interval_ms=%u report_interval_ms=%u uart=115200_8N1 sensor_init_rc=%d status_rgb_init_rc=%d\r\n",
              sampling_interval_ms(), DIAGNOSTICS_REPORT_INTERVAL_MS,
              status->sensor_init_error, status->status_rgb_init_error);
    usb_print("[config] charger=4200mV_240mA termination=10percent_24mA ntc=none fuel_gauge=disabled epaper=uart_or_button ble=deferred\r\n");
    usb_print("[io] link1=%d link2=%d links=boot_only_disconnected\r\n",
              !!(board_io_links() & BIT(0)), !!(board_io_links() & BIT(1)));
    usb_print("[io] unused_mcu=disconnected init_rc=%d pmic_idle_rc=%d buck1=off ldsw1=off epaper_supply=manual\r\n",
              status->board_io_init_error, status->power_idle_init_error);
    usb_print("[config] battery_critical_mV=%d recovery_mV=%d usb_policy_check_ms=%u battery_check=on_wake\r\n",
              BATTERY_CRITICAL_MV, BATTERY_RECOVERY_MV, BATTERY_USB_POLICY_INTERVAL_MS);
    usb_print("[watchdog] timeout_ms=%u init_rc=%d pause_in_sleep=0 pause_on_debug_halt=1\r\n",
              MONITOR_WATCHDOG_TIMEOUT_MS, status->watchdog_init_error);
    usb_print("[sleep] mode=system_on_low_power lfclk=external_32768Hz usb_wake=pmic_irq irq_rc=%d plw_rc=%d\r\n",
              status->power_irq_error, status->power_warning_error);
    usb_print("[help] commands: status | sample | selftest | factory_reset | display | interval <5..600 seconds> | help\r\n");
}

/** @brief Run an explicit diagnostic self-test and distinguish sensor faults from read errors. */
static void run_selftest(void)
{
    struct sensor_selftest_result result;
    int ret = sensor_selftest(&result);
    if (ret == -EBUSY) {
        usb_print("[selftest] busy; wait for conditioning or commissioning to finish\r\n");
        return;
    }
    if (!result.valid) {
        usb_print("[selftest] result=unavailable rc=%d crc_error=%d sleep_rc=%d\r\n",
                  ret, ret == -EBADMSG, result.sleep_error);
        return;
    }
    bool passed = result.status == 0 || result.status == SENSOR_SELFTEST_SHT_DISCONNECTED;
    usb_print("[selftest] result=%s status=0x%04x rc=%d sleep_rc=%d\r\n",
              passed ? "pass" : "fail", (unsigned int)result.status, ret, result.sleep_error);
    usb_print("[selftest] supply_error=%d sht_connected=%d memory_error=%d debug_bits=0x%x unknown_bits=0x%04x\r\n",
              !!(result.status & SENSOR_SELFTEST_SUPPLY_ERROR),
              !(result.status & SENSOR_SELFTEST_SHT_DISCONNECTED),
              !!(result.status & SENSOR_SELFTEST_MEMORY_MASK),
              (unsigned int)(result.status & SENSOR_SELFTEST_DEBUG_MASK),
              (unsigned int)(result.status & ~SENSOR_SELFTEST_KNOWN_MASK));
    if (result.status & SENSOR_SELFTEST_SHT_DISCONNECTED) {
        usb_print("[selftest] SHT41 expected on this board; check its connection/compensation even if the internal test passes\r\n");
    }
}

/**
 * @brief Decode charger status into a descriptive state while prioritizing reported errors.
 *
 * @param battery Latest battery and USB measurement snapshot.
 *
 * @return Pointer to a static charger-state string; the caller must not modify or free it.
 */
static const char *charger_state(const struct battery_status *battery)
{
    /* BCHGCHARGESTATUS bits, Nordic nPM1300 specification. */
    if (battery->charger_error != 0) { return "error"; }
    if (!battery->usb_present) { return "usb_absent"; }
    if (battery->charger_status & BIT(6)) { return "paused_die_temperature"; }
    if (battery->charger_status & BIT(2)) { return "trickle"; }
    if (battery->charger_status & BIT(3)) { return "constant_current"; }
    if (battery->charger_status & BIT(4)) { return "constant_voltage"; }
    if (battery->charger_status & BIT(1)) { return "complete"; }
    if (battery->charger_status & BIT(5)) { return "recharge_needed"; }
    return "idle";
}

/**
 * @brief Print current readings, sampling health, battery policy, wake events, and watchdog status.
 *
 * @param reading Last valid sensor reading to report or display.
 * @param battery Latest battery and USB measurement snapshot.
 * @param status Current initialization results and diagnostic counters.
 */
void diagnostics_report(const struct monitor_reading *reading,
    const struct battery_status *battery, const struct monitor_diagnostic_status *status)
{
    int64_t now = k_uptime_get();
    uint32_t interval = status->recovery_pending ? MONITOR_SAMPLE_MIN_MS : sampling_interval_ms();
    int64_t next = status->last_sample_start < 0 ? 0 :
        MAX(0LL, (int64_t)interval - (now - status->last_sample_start));
    usb_print("\r\n[diag] uptime_ms=%lld measurement_rc=%d sleep_rc=%d power_rc=%d power_init_rc=%d\r\n",
              (long long)now, status->sensor.measurement_error,
              status->sensor.sleep_error, battery->read_error, status->power_init_error);
    usb_print("[sampling] interval_ms=%u next_ms=%lld attempts=%u samples_ok=%u samples_failed=%u\r\n",
              sampling_interval_ms(), (long long)next, status->attempts,
              status->samples_ok, status->samples_failed);
    struct sensor_commission_status commissioning = sensor_commission_status();
    usb_print("[commissioning] requested=%d active=%d run_complete=%d elapsed_s=%u remaining_s=%u restarts=%u rc=%d fresh_air_required=%d\r\n",
              commissioning.requested, commissioning.active, commissioning.complete,
              commissioning.elapsed_ms / 1000U,
              commissioning.requested ?
                  (SENSOR_COMMISSION_DURATION_MS - commissioning.elapsed_ms) / 1000U : 0U,
              commissioning.restarts, commissioning.error, commissioning.complete);
    if (status->factory_reset_attempted) {
        usb_print("[factory_reset] verified=%d rc=%d\r\n",
                  commissioning.reset_verified, status->factory_reset_error);
    }
    usb_print("[health] consecutive_measurement_failures=%u sleep_failures=%u power_read_failures=%u\r\n",
              status->consecutive_failures, status->sleep_failures, battery->read_failures);
    usb_print("[conditioning] active=%d cycles=%u rc=%d button_init_rc=%d hold_ms=%u\r\n",
              status->conditioning_active, status->conditioning_cycles,
              status->conditioning_error, status->button_init_error, USER_BUTTON_HOLD_MS);
    usb_print("[recovery] pending=%d retries=%u/%u attempts=%u successes=%u exhausted=%u bus_rc=%d sync_rc=%d\r\n",
              status->recovery_pending, status->retries_used, MONITOR_SENSOR_MAX_RETRIES,
              status->recovery_attempts, status->recoveries_ok, status->recoveries_exhausted,
              status->recovery_bus_error, status->recovery_sync_error);
    usb_print("[policy] sampling_paused=%d critical_confirmations=%u critical_sleep_rc=%d\r\n",
              battery->critical,
              battery->critical_readings, status->critical_sleep_error);
    usb_print("[watchdog] init_rc=%d feed_rc=%d timeout_ms=%u uart_pm_rc=%d\r\n",
              status->watchdog_init_error, status->watchdog_feed_error,
              MONITOR_WATCHDOG_TIMEOUT_MS, uart_power_error);
    usb_print("[epaper] active=%d init_rc=%d update_rc=%d refreshes=%u mode=full\r\n",
              status->epaper_active, status->epaper_init_error, status->epaper_update_error,
              status->epaper_refreshes);
    usb_print("[wake] pmic_events=%u power_warning_events=%u power_warning_active=%d irq_rc=%d plw_rc=%d\r\n",
              status->power_events, status->power_warning_events, status->power_warning_active,
              status->power_irq_error, status->power_warning_error);
    usb_print("[sensor] measurement_ms=%u sleep_attempted=%d sleep_command=%s\r\n",
              status->sensor.duration_ms, status->sensor.sleep_attempted,
              !status->sensor.sleep_attempted ? "not_attempted" :
              status->sensor.sleep_error == 0 ? "ok" : "failed");
    if (reading->valid) {
        int64_t age = now - reading->timestamp_ms;
        usb_print("[sensor] co2_ppm=%d temperature_mC=%d humidity_milli_pct=%d age_ms=%lld stale=%d\r\n",
                  reading->co2_ppm, reading->temperature_millic,
                  reading->humidity_millipercent, (long long)age,
                  sampling_reading_stale(reading, &status->sensor, now));
    } else {
        usb_print("[sensor] no_valid_reading\r\n");
    }
    if (battery->voltage_valid) {
        usb_print("[battery] voltage_mV=%d rough_pct=%d estimate_valid=%d uncalibrated=1 usb_bias_possible=1\r\n",
                  battery->voltage_mv, battery->rough_percent, battery->rough_percent_valid);
    } else {
        usb_print("[battery] voltage unavailable\r\n");
    }
    if (battery->charger_status_valid) {
        usb_print("[pmic] state=%s status=0x%02x error=0x%02x supplement=%d charge_target_mA=%u\r\n",
                  charger_state(battery), battery->charger_status, battery->charger_error,
                  !!(battery->charger_status & BIT(7)), (unsigned int)CHARGE_TARGET_MA);
        if (battery->charger_error != 0) {
            usb_print("[fault] ntc_sensor=%d voltage_sensor=%d vbat_low=%d trickle_voltage=%d\r\n",
                      !!(battery->charger_error & BIT(0)), !!(battery->charger_error & BIT(1)),
                      !!(battery->charger_error & BIT(2)), !!(battery->charger_error & BIT(3)));
            usb_print("[fault] measurement_timeout=%d charge_timeout=%d trickle_timeout=%d unknown=0x%02x\r\n",
                      !!(battery->charger_error & BIT(4)), !!(battery->charger_error & BIT(5)),
                      !!(battery->charger_error & BIT(6)), battery->charger_error & BIT(7));
        }
    } else {
        usb_print("[pmic] status unavailable\r\n");
    }
}

/**
 * @brief Parse a completed UART command, validate its arguments, and return requested scheduler
 * actions.
 *
 * @param last_sample_start Uptime in milliseconds at the last measurement start, or -1 before
 * the first sample.
 *
 * @return Bitmask of MONITOR_COMMAND_* actions, or 0 for help, rejected commands, or absent USB.
 */
static uint32_t execute_command(int64_t last_sample_start)
{
    bool present = false;
    if (power_usb_present(&present) != 0 || !present) {
        return 0;
    }
    char *command = command_line;
    while (isspace((unsigned char)*command)) { command++; }
    size_t length = strlen(command);
    while (length && isspace((unsigned char)command[length - 1])) { command[--length] = '\0'; }
    if (!length) { return 0; }
    if (strcmp(command, "status") == 0) {
        return MONITOR_COMMAND_STATUS;
    }
    if (strcmp(command, "selftest") == 0) {
        run_selftest();
        return MONITOR_COMMAND_STATUS;
    }
    if (strcmp(command, "factory_reset") == 0) {
        usb_print("[command] factory_reset requested; clears ASC/FRC history, then starts 12h continuous run; allow 25 seconds\r\n");
        return MONITOR_COMMAND_FACTORY_RESET;
    }
    if (strcmp(command, "display") == 0) {
        usb_print("[command] display requested; minimum refresh interval_s=%u\r\n",
                  sensor_commission_status().active ? 300U : 30U);
        return MONITOR_COMMAND_DISPLAY;
    }
    if (strcmp(command, "sample") == 0) {
        if (sensor_commission_status().active) {
            usb_print("[command] sample rejected; commissioning readout remains every 5 minutes\r\n");
            return 0;
        }
        if (last_sample_start >= 0 && k_uptime_get() - last_sample_start < MONITOR_SAMPLE_MIN_MS) {
            usb_print("[command] sample rejected; allow at least 5 seconds between samples\r\n");
            return 0;
        }
        usb_print("[command] sample requested\r\n");
        return MONITOR_COMMAND_SAMPLE;
    }
    if (strcmp(command, "help") == 0) {
        usb_print("[help] status | sample | selftest | factory_reset | display | interval <5..600 seconds> | help; interval is not saved across reset\r\n");
        return 0;
    }
    if (strncmp(command, "interval ", 9) == 0) {
        char *argument = command + 9;
        while (*argument == ' ') { argument++; }
        char *end;
        unsigned long seconds = strtoul(argument, &end, 10);
        if (!isdigit((unsigned char)*argument) || *end != '\0' || seconds < 5 || seconds > 600) {
            usb_print("[command] invalid interval; use integer seconds 5..600\r\n");
            return 0;
        }
        int ret = sampling_set_interval_ms((uint32_t)seconds * 1000U);
        usb_print("[command] interval_ms=%u rc=%d persistent=0\r\n", sampling_interval_ms(), ret);
        return MONITOR_COMMAND_STATUS;
    }
    usb_print("[command] unknown command; type help\r\n");
    return 0;
}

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
uint32_t diagnostics_commands(bool usb_connected, int64_t last_sample_start)
{
    uint32_t actions = 0;
    uint8_t byte;
    unsigned int processed = 0;
    /* Drain but never execute commands while USB is absent or status is unknown. */
    while (processed++ < 128) {
        /* Flush the entire queue on loss, so a truncated suffix cannot become
         * a valid command. Protect reset against the RX interrupt producer. */
        unsigned int key = irq_lock();
        bool overflow = atomic_set(&rx_overflow, 0) != 0;
        if (overflow) {
            ring_buf_reset(&rx_buffer);
            discard_line = true;
            command_length = 0;
        }
        uint32_t count = ring_buf_get(&rx_buffer, &byte, 1);
        irq_unlock(key);
        if (overflow && usb_connected) {
            usb_print("[command] RX overflow; queue discarded; send newline then retry\r\n");
        }
        if (count != 1) { break; }
        if (!usb_connected) { continue; }
        if (byte == '\r' || byte == '\n') {
            if (!discard_line) {
                command_line[command_length] = '\0';
                actions |= execute_command(last_sample_start);
            } else {
                usb_print("[command] invalid/overlong line discarded\r\n");
            }
            command_length = 0;
            discard_line = false;
        } else if (byte == '\b' || byte == 127) {
            if (command_length) { command_length--; }
        } else if (!discard_line) {
            if ((byte < 32 && byte != '\t') || byte > 126 || command_length >= sizeof(command_line) - 1) {
                discard_line = true;
            } else {
                command_line[command_length++] = (char)byte;
            }
        }
    }
    if (!usb_connected) {
        command_length = 0;
        discard_line = false;
    }
    return actions;
}
