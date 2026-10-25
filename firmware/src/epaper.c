/**
 * @file epaper.c
 * @brief Draw a 200x200 SSD1681 screen using native Zephyr CFB and full refreshes.
 * Activation is explicit via the UART display command; subsequent samples refresh the screen.
 * LSOUT2 stays enabled after activation. The driver disables high-voltage analog circuitry
 * and its clock after each refresh; deep sleep and rail cycling remain future work.
 */

#include "monitor.h"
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
static uint8_t environment_font;
static uint8_t value_font;
static int64_t last_refresh = -1;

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
 * @brief Locate a CFB font by height instead of depending on linker font order.
 * @param height Desired height in pixels.
 * @param index Output font index.
 * @return 0 if found, or -ENOENT.
 */
static int find_font(uint8_t height, uint8_t *index)
{
    int count = cfb_get_numof_fonts(panel);
    for (int i = 0; i < count; i++) {
        uint8_t font_height;
        if (cfb_get_font_size(panel, i, NULL, &font_height) == 0 && font_height == height) {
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
    ret = find_font(EPAPER_TEXT_HEIGHT, &text_font);
    if (ret == 0) { ret = find_font(EPAPER_ENVIRONMENT_HEIGHT, &environment_font); }
    if (ret == 0) { ret = find_font(EPAPER_VALUE_HEIGHT, &value_font); }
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

/**
 * @brief Draw the fixed screen frame from shapes and labels, without a background bitmap.
 * @return 0 on success, or a negative drawing error.
 */
static int draw_frame(void)
{
    const struct cfb_position top_left = {1, 1};
    const struct cfb_position bottom_right = {198, 198};
    const struct cfb_position header_left = {1, EPAPER_HEADER_LINE_Y};
    const struct cfb_position header_right = {198, EPAPER_HEADER_LINE_Y};
    const struct cfb_position footer_left = {1, EPAPER_FOOTER_LINE_Y};
    const struct cfb_position footer_right = {198, EPAPER_FOOTER_LINE_Y};
    int ret = cfb_draw_rect(panel, &top_left, &bottom_right);
    if (ret == 0) { ret = cfb_draw_line(panel, &header_left, &header_right); }
    if (ret == 0) { ret = cfb_draw_line(panel, &footer_left, &footer_right); }
    if (ret == 0) { ret = draw_text("CO2 MONITOR", text_font, -1, EPAPER_HEADER_Y); }
    if (ret == 0) { ret = draw_text("ppm CO2", text_font, -1, EPAPER_UNIT_Y); }
    return ret;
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
 * @return 0 on success, -EAGAIN if throttled, or a negative drawing/driver error.
 */
int epaper_update(const struct monitor_reading *reading, const struct battery_status *battery)
{
    if (reading == NULL || battery == NULL) { return -EINVAL; }
    if (!initialized) { return -EACCES; }
    int64_t now = k_uptime_get();
    if (last_refresh >= 0 && now - last_refresh < EPAPER_MIN_REFRESH_MS) { return -EAGAIN; }
    int ret = cfb_framebuffer_clear(panel, false);
    if (ret == 0) { ret = draw_frame(); }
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
    if (ret == 0) { ret = draw_text(text, environment_font, EPAPER_MARGIN, EPAPER_ENVIRONMENT_Y); }
    int16_t temperature_unit_x = MIN(EPAPER_TEMPERATURE_UNIT_MAX_X,
        EPAPER_MARGIN + strlen(text) * EPAPER_ENVIRONMENT_CELL_WIDTH + 6);
    if (ret == 0) {
        ret = draw_text("C", text_font, temperature_unit_x, EPAPER_ENVIRONMENT_UNIT_Y);
    }
    if (reading->valid) {
        format_tenths(text, sizeof(text), reading->humidity_millipercent);
    } else { snprintf(text, sizeof(text), "--.-"); }
    int16_t humidity_x = EPAPER_HUMIDITY_RIGHT - strlen(text) * EPAPER_ENVIRONMENT_CELL_WIDTH;
    if (ret == 0) { ret = draw_text(text, environment_font, humidity_x, EPAPER_ENVIRONMENT_Y); }
    if (ret == 0) {
        ret = draw_text("%", text_font, EPAPER_HUMIDITY_UNIT_X, EPAPER_ENVIRONMENT_UNIT_Y);
    }
    if (battery->rough_percent_valid) {
        snprintf(text, sizeof(text), "BAT %u%%", battery->rough_percent);
    } else { snprintf(text, sizeof(text), "BAT --%%"); }
    if (ret == 0) { ret = draw_text(text, text_font, EPAPER_MARGIN, EPAPER_FOOTER_Y); }
    bool stale = !reading->valid || now - reading->timestamp_ms > 2LL * sampling_interval_ms();
    const char *note = battery->level == BATTERY_CRITICAL ? "CRIT" :
                       battery->level == BATTERY_LOW ? "LOW" : co2_out_of_range ? "RANGE" :
                       stale ? "STALE" : "";
    if (ret == 0) { ret = draw_text(note, text_font, EPAPER_NOTE_X, EPAPER_FOOTER_Y); }
    if (ret != 0) { return ret; }
    /* Use OTP full-refresh waveforms. No partial profile is enabled. */
    last_refresh = now;
    ret = cfb_framebuffer_finalize(panel);
    if (ret == 0) { ret = wait_ready(); }
    return ret;
}
