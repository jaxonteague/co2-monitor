/**
 * @file monitor.h
 * @brief Define the shared CO2, temperature and humidity reading for consumers.
 */

#ifndef CO2_MONITOR_H
#define CO2_MONITOR_H

#include <stdbool.h>
#include <stdint.h>

struct monitor_reading {
    int64_t timestamp_ms;
    int32_t co2_ppm;
    int32_t temperature_millic;
    int32_t humidity_millipercent;
    bool valid;
};

#endif
