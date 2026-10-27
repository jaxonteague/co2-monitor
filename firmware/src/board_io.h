/**
 * @file board_io.h
 * @brief Declare boot links, low-power board GPIO setup and optional GPIO templates.
 */

#ifndef CO2_BOARD_IO_H
#define CO2_BOARD_IO_H

#include <stdbool.h>
#include <stdint.h>

/* JP4 connects LINK2 / P0.26 to ground; sampled only at boot. */
#define BOARD_LINK_COMMISSIONING (1U << 1)
#define USER_BUTTON_HOLD_MS 10000U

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

/**
 * @brief Enable debounced P0.22 interrupts and a 10-second hold using the external pull-up.
 * @return 0 on success, or a negative GPIO error.
 */
int user_button_init(void);

/**
 * @brief Read the raw button state; debounce must be added before assigning actions.
 * @return 1 when pressed, 0 when released, or a negative error if disabled/read failed.
 */
int user_button_read(void);

/** @brief Consume one conditioning request per long hold; release is required to rearm. */
bool user_button_take_conditioning_request(void);

/**
 * @brief Cancel button work and disconnect the input; call from the application thread.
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

#endif
