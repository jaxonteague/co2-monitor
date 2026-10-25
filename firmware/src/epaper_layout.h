/**
 * @file epaper_layout.h
 * @brief Define the borderless screen layout, font sizes, CO2 labels and refresh timing.
 * Coordinates use a top-left origin. Layout matches the approved air-quality preview.
 */
#ifndef CO2_EPAPER_LAYOUT_H
#define CO2_EPAPER_LAYOUT_H

#define EPAPER_WIDTH 200
#define EPAPER_HEIGHT 200
#define EPAPER_VALUE_Y 0
#define EPAPER_UNIT_Y 76
#define EPAPER_ENVIRONMENT_RIGHT 140
#define EPAPER_ENVIRONMENT_UNIT_X 150
#define EPAPER_TEMPERATURE_Y 92
#define EPAPER_TEMPERATURE_UNIT_Y 100
#define EPAPER_HUMIDITY_Y 132
#define EPAPER_HUMIDITY_UNIT_Y 140
#define EPAPER_FOOTER_X 5
#define EPAPER_FOOTER_RIGHT 195
#define EPAPER_FOOTER_Y 174
#define EPAPER_TEXT_CELL_WIDTH 10
#define EPAPER_TEXT_HEIGHT 16
#define EPAPER_UNIT_CELL_WIDTH 15
#define EPAPER_UNIT_HEIGHT 24
#define EPAPER_ENVIRONMENT_CELL_WIDTH 24
#define EPAPER_ENVIRONMENT_HEIGHT 40
#define EPAPER_FOOTER_CELL_WIDTH 13
#define EPAPER_FOOTER_HEIGHT 24
#define EPAPER_VALUE_CELL_WIDTH 48
#define EPAPER_VALUE_GLYPH_HEIGHT 88
#define EPAPER_VALUE_HEIGHT 88

/* CO2 ventilation display bands; lower bands require a 50 ppm return margin. */
#define EPAPER_CO2_FAIR_PPM 1000
#define EPAPER_CO2_POOR_PPM 1500
#define EPAPER_CO2_HYSTERESIS_PPM 50

#define EPAPER_MIN_REFRESH_MS 30000U
#define EPAPER_POWER_SETTLE_MS 20U
#define EPAPER_BUSY_TIMEOUT_MS 15000U
#endif
