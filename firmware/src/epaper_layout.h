/**
 * @file epaper_layout.h
 * @brief Define editable pixel coordinates and full-refresh timing for the first epaper layout.
 * Origin is top-left; X grows rightwards, Y downwards. No stored full-screen image is needed.
 */

#ifndef CO2_EPAPER_LAYOUT_H
#define CO2_EPAPER_LAYOUT_H

#define EPAPER_WIDTH 200
#define EPAPER_HEIGHT 200
#define EPAPER_MARGIN 10
#define EPAPER_HUMIDITY_RIGHT 175
#define EPAPER_HUMIDITY_UNIT_X 180
#define EPAPER_TEMPERATURE_UNIT_MAX_X 88
#define EPAPER_NOTE_X 130
#define EPAPER_HEADER_Y 8
#define EPAPER_HEADER_LINE_Y 30
#define EPAPER_VALUE_Y 40
#define EPAPER_UNIT_Y 120
#define EPAPER_ENVIRONMENT_Y 139
#define EPAPER_ENVIRONMENT_UNIT_Y 145
#define EPAPER_FOOTER_LINE_Y 166
#define EPAPER_FOOTER_Y 176
#define EPAPER_TEXT_HEIGHT 16
#define EPAPER_ENVIRONMENT_HEIGHT 24
#define EPAPER_ENVIRONMENT_CELL_WIDTH 15
#define EPAPER_VALUE_CELL_WIDTH 48
/* The approved 48x77 glyph is padded to 80 rows for CFB's 8-row packing. */
#define EPAPER_VALUE_GLYPH_HEIGHT 77
#define EPAPER_VALUE_HEIGHT 80
/* Prevent retry/manual sampling from causing rapid physical full refreshes. */
#define EPAPER_MIN_REFRESH_MS 30000U
#define EPAPER_POWER_SETTLE_MS 20U
#define EPAPER_BUSY_TIMEOUT_MS 15000U

#endif
