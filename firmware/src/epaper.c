/**
 * @file epaper.c
 * @brief Draw a 200x200 SSD1681 screen using native Zephyr CFB and full refreshes.
 * UART display requests or button conditioning activate the panel; samples request refreshes.
 * LSOUT2 stays enabled after activation. The driver disables high-voltage analog circuitry
 * and its clock after each refresh. Panel deep sleep and rail cycling are not implemented.
 */

#include "epaper.h"
#include "epaper_layout.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <zephyr/device.h>
#include <zephyr/display/cfb.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/kernel.h>

static const struct device *const panel = DEVICE_DT_GET(DT_NODELABEL(epaper));
static const struct device *const spi = DEVICE_DT_GET(DT_NODELABEL(spi2));
static const struct device *const dbi = DEVICE_DT_GET(DT_NODELABEL(epaper_bus));
static const struct gpio_dt_spec busy = GPIO_DT_SPEC_GET(DT_NODELABEL(epaper), busy_gpios);
static bool initialized;
static uint8_t text_font;
static uint8_t unit_font;
static uint8_t environment_font;
static uint8_t footer_font;
static uint8_t value_font;
static int64_t last_refresh = -1;
static enum { CO2_GOOD, CO2_FAIR, CO2_POOR } co2_band;
static bool co2_band_valid;

/**
 * @brief Initialize a deferred device once, accepting an already-ready dependency.
 * @param dev Device to initialize.
 * @return 0 if ready, otherwise the device initialization error.
 */
static int init_device(const struct device *dev)
{
    return device_is_ready(dev) ? 0 : device_init(dev);
}

/**
 * @brief Locate a CFB font by cell size instead of depending on linker font order.
 * @param width Desired width in pixels.
 * @param height Desired height in pixels.
 * @param index Output font index.
 * @return 0 if found, or -ENOENT.
 */
static int find_font(uint8_t width, uint8_t height, uint8_t *index)
{
    int count = cfb_get_numof_fonts(panel);
    for (int i = 0; i < count; i++) {
        uint8_t font_width, font_height;
        if (cfb_get_font_size(panel, i, &font_width, &font_height) == 0 &&
            font_width == width && font_height == height) {
            *index = i;
            return 0;
        }
    }
    return -ENOENT;
}

/**
 * @brief Wait for physical full-refresh completion, with a bounded post-refresh wait.
 * @return 0 when idle, -ETIMEDOUT or a negative GPIO error.
 */
static int wait_ready(void)
{
    int64_t deadline = k_uptime_get() + EPAPER_BUSY_TIMEOUT_MS;
    while (true) {
        int active = gpio_pin_get_dt(&busy);
        if (active <= 0) { return active; }
        if (k_uptime_get() >= deadline) { return -ETIMEDOUT; }
        k_msleep(10);
    }
}

/**
 * @brief Enable LSOUT2 before initializing panel-facing outputs or controller commands.
 * @return 0 if initialized, or a negative power, driver, geometry or allocation error.
 */
int epaper_init(void)
{
    if (initialized) { return 0; }
    int ret = epaper_power_set(true);
    if (ret != 0) { return ret; }
    k_msleep(EPAPER_POWER_SETTLE_MS);
    ret = init_device(spi);
    if (ret == 0) { ret = init_device(dbi); }
    if (ret == 0) { ret = init_device(panel); }
    if (ret != 0) { return ret; }
    ret = wait_ready();
    if (ret != 0) { return ret; }
    struct display_capabilities caps;
    display_get_capabilities(panel, &caps);
    if (caps.x_resolution != EPAPER_WIDTH || caps.y_resolution != EPAPER_HEIGHT) {
        return -EINVAL;
    }
    ret = cfb_framebuffer_init(panel);
    if (ret != 0) { return ret; }
    ret = find_font(EPAPER_TEXT_CELL_WIDTH, EPAPER_TEXT_HEIGHT, &text_font);
    if (ret == 0) { ret = find_font(EPAPER_UNIT_CELL_WIDTH, EPAPER_UNIT_HEIGHT, &unit_font); }
    if (ret == 0) {
        ret = find_font(EPAPER_ENVIRONMENT_CELL_WIDTH, EPAPER_ENVIRONMENT_HEIGHT, &environment_font);
    }
    if (ret == 0) { ret = find_font(EPAPER_FOOTER_CELL_WIDTH, EPAPER_FOOTER_HEIGHT, &footer_font); }
    if (ret == 0) { ret = find_font(EPAPER_VALUE_CELL_WIDTH, EPAPER_VALUE_HEIGHT, &value_font); }
    if (ret != 0) {
        cfb_framebuffer_deinit(panel);
        return ret;
    }
    initialized = true;
    return 0;
}

/**
 * @brief Draw text at a pixel position, or center it when X is negative.
 * @param text ASCII text to draw, without wrapping.
 * @param font CFB font index.
 * @param x Horizontal pixel position, or -1 to center.
 * @param y Vertical pixel position.
 * @return 0 on success, or a negative drawing/size error.
 */
static int draw_text(const char *text, uint8_t font, int16_t x, int16_t y)
{
    uint8_t width;
    int ret = cfb_framebuffer_set_font(panel, font);
    if (ret == 0) { ret = cfb_get_font_size(panel, font, &width, NULL); }
    if (ret != 0) { return ret; }
    int text_width = strlen(text) * width;
    if (x < 0) { x = (EPAPER_WIDTH - text_width) / 2; }
    if (x < 0 || x + text_width > EPAPER_WIDTH) { return -EOVERFLOW; }
    return cfb_draw_text(panel, text, x, y);
}

/** @brief Send a completed framebuffer and wait for the physical full refresh. */
static int finish_frame(void)
{
    last_refresh = k_uptime_get();
    int ret = cfb_framebuffer_finalize(panel);
    if (ret == 0) { ret = wait_ready(); }
    return ret;
}

/** @brief Show the requested conditioning notice immediately, even after a recent refresh. */
int epaper_show_calibrating(void)
{
    if (!initialized) { return -EACCES; }
    int ret = cfb_framebuffer_clear(panel, false);
    if (ret == 0) {
        ret = draw_text("CALIBRATING", footer_font, -1,
                        (EPAPER_HEIGHT - EPAPER_FOOTER_HEIGHT) / 2);
    }
    return ret == 0 ? finish_frame() : ret;
}

/**
 * @brief Draw fixed unit labels without a border or title.
 * @return 0 on success, or a negative drawing error.
 */
static int draw_labels(void)
{
    int ret = draw_text("ppm CO2", text_font, -1, EPAPER_UNIT_Y);
    if (ret == 0) {
        ret = draw_text("C", unit_font, EPAPER_ENVIRONMENT_UNIT_X, EPAPER_TEMPERATURE_UNIT_Y);
    }
    if (ret == 0) {
        ret = draw_text("%RH", unit_font, EPAPER_ENVIRONMENT_UNIT_X, EPAPER_HUMIDITY_UNIT_Y);
    }
    return ret;
}

/**
 * @brief Classify valid CO2 readings, with hysteresis when returning to a lower band.
 * @param ppm Current CO2 concentration; call only with a valid, fresh reading.
 * @return GOOD, FAIR or POOR; this is a CO2 ventilation indicator, not an overall AQ rating.
 */
static const char *co2_label(int32_t ppm)
{
    if (!co2_band_valid) {
        co2_band = ppm >= EPAPER_CO2_POOR_PPM ? CO2_POOR :
                   ppm >= EPAPER_CO2_FAIR_PPM ? CO2_FAIR : CO2_GOOD;
        co2_band_valid = true;
    } else if (ppm >= EPAPER_CO2_POOR_PPM) {
        co2_band = CO2_POOR;
    } else if (co2_band == CO2_POOR &&
               ppm >= EPAPER_CO2_POOR_PPM - EPAPER_CO2_HYSTERESIS_PPM) {
        /* Retain POOR until below the return threshold. */
    } else if (ppm >= EPAPER_CO2_FAIR_PPM) {
        co2_band = CO2_FAIR;
    } else if (ppm < EPAPER_CO2_FAIR_PPM - EPAPER_CO2_HYSTERESIS_PPM) {
        co2_band = CO2_GOOD;
    } else if (co2_band == CO2_POOR) {
        co2_band = CO2_FAIR;
    }
    return co2_band == CO2_GOOD ? "GOOD" : co2_band == CO2_FAIR ? "FAIR" : "POOR";
}

/**
 * @brief Format a signed sensor value to one decimal without floating-point printf.
 * @param text Output text buffer.
 * @param size Buffer capacity.
 * @param milli Sensor value in thousandths.
 */
static void format_tenths(char *text, size_t size, int32_t milli)
{
    int64_t tenths = milli / 100;
    int64_t magnitude = tenths < 0 ? -tenths : tenths;
    snprintf(text, size, "%s%lld.%lld", tenths < 0 ? "-" : "",
             magnitude / 10, magnitude % 10);
}

/**
 * @brief Compose live values and send one complete black/white frame, rate-limited to 30 seconds.
 * @param reading Last valid reading; invalid data is shown as dashes.
 * @param battery Latest battery/USB snapshot; percentage is explicitly approximate.
 * @param stale Shared freshness classification for the last-good reading.
 * @return 0 on success, -EAGAIN if throttled, or a negative drawing/driver error.
 */
int epaper_update(const struct monitor_reading *reading, const struct battery_status *battery,
                  bool stale)
{
    if (reading == NULL || battery == NULL) { return -EINVAL; }
    if (!initialized) { return -EACCES; }
    int64_t now = k_uptime_get();
    if (last_refresh >= 0 && now - last_refresh < EPAPER_MIN_REFRESH_MS) { return -EAGAIN; }
    int ret = cfb_framebuffer_clear(panel, false);
    if (ret == 0) { ret = draw_labels(); }
    char text[24];
    bool co2_out_of_range = reading->valid && (reading->co2_ppm < 0 || reading->co2_ppm > 9999);
    if (reading->valid && !co2_out_of_range) {
        snprintf(text, sizeof(text), "%d", reading->co2_ppm);
    }
    else { snprintf(text, sizeof(text), "----"); }
    if (ret == 0) { ret = draw_text(text, value_font, -1, EPAPER_VALUE_Y); }
    if (reading->valid) {
        format_tenths(text, sizeof(text), reading->temperature_millic);
    } else { snprintf(text, sizeof(text), "--.-"); }
    int16_t temperature_x = EPAPER_ENVIRONMENT_RIGHT - strlen(text) * EPAPER_ENVIRONMENT_CELL_WIDTH;
    if (ret == 0) {
        ret = draw_text(text, environment_font, temperature_x, EPAPER_TEMPERATURE_Y);
    }
    if (reading->valid) {
        format_tenths(text, sizeof(text), reading->humidity_millipercent);
    } else { snprintf(text, sizeof(text), "--.-"); }
    int16_t humidity_x = EPAPER_ENVIRONMENT_RIGHT - strlen(text) * EPAPER_ENVIRONMENT_CELL_WIDTH;
    if (ret == 0) {
        ret = draw_text(text, environment_font, humidity_x, EPAPER_HUMIDITY_Y);
    }
    if (battery->rough_percent_valid) {
        snprintf(text, sizeof(text), "BAT %u%%", battery->rough_percent);
    } else { snprintf(text, sizeof(text), "BAT --%%"); }
    if (ret == 0) { ret = draw_text(text, footer_font, EPAPER_FOOTER_X, EPAPER_FOOTER_Y); }
    const char *note = co2_out_of_range ? "RANGE" :
                       stale ? "STALE" : co2_label(reading->co2_ppm);
    int16_t note_x = EPAPER_FOOTER_RIGHT - strlen(note) * EPAPER_FOOTER_CELL_WIDTH;
    if (ret == 0) { ret = draw_text(note, footer_font, note_x, EPAPER_FOOTER_Y); }
    if (ret != 0) { return ret; }
    /* Use OTP full-refresh waveforms. No partial profile is enabled. */
    return finish_frame();
}
