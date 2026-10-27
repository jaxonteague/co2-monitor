/**
 * @file epaper.h
 * @brief Declare explicit panel activation and rendering of current readings.
 */

#ifndef CO2_EPAPER_H
#define CO2_EPAPER_H

#include "monitor.h"
#include "power.h"

/* Automatic display cadence is independent of the sensor test/sampling interval. */
#define EPAPER_REFRESH_INTERVAL_MS (5U * 60U * 1000U)
#define EPAPER_CALIBRATION_NOTICE_MS 30000U

/**
 * @brief Power and initialize the panel, SPI/DBI drivers and CFB on explicit activation.
 *
 * @return 0 if ready, or a negative power, driver or framebuffer error.
 */
int epaper_init(void);

/**
 * @brief Immediately show CALIBRATING for a user-requested conditioning operation.
 * @return Zero on success, -EACCES before initialization, or a display error.
 * This explicit user action bypasses the normal refresh rate limiter.
 */
int epaper_show_calibrating(void);

/**
 * @brief Compose live values and a procedural frame, then perform one full refresh.
 *
 * @param reading Last valid sensor reading to report or display.
 * @param battery Latest battery and USB measurement snapshot.
 * @param stale Shared freshness classification supplied by the sampling module.
 *
 * @return 0 on success, -EACCES before activation, -EAGAIN inside the minimum refresh
 * interval, or a negative drawing/driver error. Commissioning may schedule a pending refresh.
 */
int epaper_update(const struct monitor_reading *reading,
                  const struct battery_status *battery, bool stale);

#endif
