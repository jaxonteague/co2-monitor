/**
 * @file battery_policy.c
 * @brief Apply low-battery warning, critical confirmation, and recovery hysteresis to fresh
 * power measurements.
 */

#include "monitor.h"

/**
 * @brief Update voltage warning and critical state with confirmation and recovery hysteresis.
 *
 * @param battery Fresh measurements and persistent policy state to update; must not be null.
 */
void battery_policy_update(struct battery_status *battery)
{
    /* Only fresh measurements advance the critical confirmation count. */
    battery->policy_voltage_valid = battery->voltage_valid && battery->usb_valid &&
        battery->voltage_mv > 0 && battery->voltage_mv <= 4450;
    if (battery->usb_valid && battery->usb_present) {
        battery->level = BATTERY_NORMAL;
        battery->critical_readings = 0;
        return;
    }
    if (!battery->policy_voltage_valid) {
        battery->critical_readings = 0;
        return; /* A failed read never clears an existing critical state. */
    }
    if (battery->voltage_mv >= BATTERY_NORMAL_MV) {
        battery->level = BATTERY_NORMAL;
        battery->critical_readings = 0;
        return;
    }
    if (battery->level == BATTERY_CRITICAL) {
        return;
    }
    if (battery->voltage_mv <= BATTERY_CRITICAL_MV) {
        if (++battery->critical_readings >= 2) {
            battery->level = BATTERY_CRITICAL;
        } else {
            battery->level = BATTERY_LOW;
        }
    } else {
        battery->critical_readings = 0;
        if (battery->voltage_mv <= BATTERY_LOW_MV) {
            battery->level = BATTERY_LOW;
        }
        /* LOW stays latched until recovery voltage, preventing chatter. */
    }
}
