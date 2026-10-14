/**
 * @file app.h
 * @brief Declare application initialization, scheduled work and event-driven waiting.
 */
#ifndef CO2_APP_H
#define CO2_APP_H

/** @brief Initialize modules and application state before entering the main loop. */
void app_init(void);

/** @brief Handle power events and run due battery, sampling and diagnostic work. */
void app_process(void);

/** @brief Feed the watchdog and sleep until the next deadline or external event. */
void app_wait(void);

#endif
