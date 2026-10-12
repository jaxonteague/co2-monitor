#include "monitor.h"

void monitor_battery_policy_update(struct monitor_battery_policy *policy,
                                   const struct battery_status *battery)
{
    /* Only fresh measurements advance the critical confirmation count. */
    policy->measurement_valid = battery->voltage_valid && battery->usb_valid &&
        battery->voltage_mv > 0 && battery->voltage_mv <= 4450;
    if (battery->usb_valid && battery->usb_present) {
        policy->level = MONITOR_BATTERY_NORMAL;
        policy->critical_readings = 0;
        return;
    }
    if (!policy->measurement_valid) {
        policy->critical_readings = 0;
        return; /* A failed read never clears an existing critical state. */
    }
    if (battery->voltage_mv >= MONITOR_BATTERY_RECOVER_MV) {
        policy->level = MONITOR_BATTERY_NORMAL;
        policy->critical_readings = 0;
        return;
    }
    if (policy->level == MONITOR_BATTERY_CRITICAL) {
        return;
    }
    if (battery->voltage_mv <= MONITOR_BATTERY_CRITICAL_MV) {
        if (++policy->critical_readings >= 2) {
            policy->level = MONITOR_BATTERY_CRITICAL;
        } else {
            policy->level = MONITOR_BATTERY_LOW;
        }
    } else {
        policy->critical_readings = 0;
        if (battery->voltage_mv <= MONITOR_BATTERY_WARN_MV) {
            policy->level = MONITOR_BATTERY_LOW;
        }
        /* LOW stays latched until recovery voltage, preventing chatter. */
    }
}
