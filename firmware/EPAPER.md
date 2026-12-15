# Epaper display

The assembled board uses an SSD1681-based 200 × 200 monochrome panel marked
`ZJY200200-0154DAAMFGN`. Display output has been exercised on hardware.
Rotation is 90 degrees anticlockwise (`rotation = <270>` in devicetree).

## Rendering

`epaper.c` uses Zephyr's native SSD16xx driver and Character Framebuffer (CFB).
The screen is drawn from text and coordinates rather than a stored background
image. Layout constants are in `src/epaper_layout.h`; generated fonts are in
`src/epaper_font.c`.

| Element | Format |
| --- | --- |
| CO₂ | One fixed 48 × 88 digit font; four digits fit in 192 pixels |
| Units | Smaller `ppm CO2` label below the reading |
| Temperature / humidity | Stacked 24 × 40 numbers with separate unit labels |
| Footer | Battery percentage and GOOD / FAIR / POOR CO₂ label |

The layout has no border or title. Missing values use dashes. Values outside
0–9999 show dashes and RANGE while the full reading remains available over UART.
STALE and RANGE take priority over the CO₂ label. Battery percentage is derived
from voltage and is uncalibrated, particularly while charging.

| CO₂ band | Entry threshold | Return threshold |
| --- | --- | --- |
| GOOD | Below 1000 ppm at initialization | FAIR returns below 950 ppm |
| FAIR | 1000–1499 ppm at initialization | GOOD below 950 ppm; POOR at 1500 ppm |
| POOR | At least 1500 ppm | Below 1450 ppm |

The 50 ppm return margin limits label changes near thresholds. These labels
describe CO₂/ventilation, not overall air quality or a safety rating.

CFB allocates one 5000-byte framebuffer from the configured 6 KiB heap.
Fonts occupy 10,725 bytes of constant glyph data in flash. No floating-point
formatting or full-screen bitmap asset is used.

## Refresh and power

Refreshes use the controller's full-refresh OTP settings. Partial refresh is
not implemented. Automatic refresh requests are spaced at least five minutes
apart, independently of the sampling interval. USB and battery events do not
independently request refreshes.

Panel power switching, refresh timing and activation are coordinated by the
application. The supply remains enabled after activation; the native refresh
sequence turns off the controller's high-voltage analog circuitry and clock.
SPI uses runtime power management. Rail-off operation remains future work.

## Graphics assets

`tools/preview_epaper.py` uses the layout header and Zephyr's bitmap font data
to generate the [current preview](docs/epaper-preview.png) and
[3× view](docs/epaper-preview-3x.png). Font generation is enabled by its
`--generate-font` option. The script requires Python, Pillow and the SDK font
source. Preview rendering is maintained alongside the firmware drawing logic.

Earlier layout experiments are retained in
[docs/archive/epaper-layouts/](docs/archive/epaper-layouts/).

Reference: [SSD1681 datasheet](../datasheets/SSD1681.pdf).
