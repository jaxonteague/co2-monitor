# Epaper implementation and graphics design

The fitted panel is marked `ZJY200200-0154DAAMFGN N225112407`. The implementation
targets the previously specified SSD1681, 200 x 200, black/white panel. Actual
controller compatibility, BUSY polarity, image orientation and OTP waveforms
still need validation on this physical panel. No partial-refresh LUT is assumed.
The panel output is rotated 90 degrees anticlockwise (`rotation = <270>` in
Zephyr's clockwise convention). Logical layout coordinates remain unchanged.

## Initial implementation

`epaper.c` uses Zephyr's native SSD16xx driver and Character Framebuffer (CFB).
No Arduino display library, LVGL, full-screen background asset or floating-point
formatting is required. Coordinates and font heights are in `src/epaper_layout.h`.

The screen is borderless, with no title. It contains a large CO2 reading,
smaller `ppm CO2` label, large stacked temperature/humidity values, and a larger
battery/CO2-status footer. The percentage remains approximate even
though the screen does not include a tilde. Missing values use
dashes. The footer shows GOOD, FAIR or POOR; STALE or RANGE take priority
when applicable. Battery percentage does not override the CO2 quality label. Battery voltage percentage remains
uncalibrated and can be biased by charging; it is not a calibrated fuel gauge.

Fixed unit labels are drawn by `draw_labels()`, with no stored background.
Live values are then drawn into the same framebuffer. CFB holds
one 5,000-byte pixel buffer in RAM, allocated from the 6 KiB configured heap;
the heap is included in the build's reported RAM allocation. Fonts live in flash.
The CO2 font uses one fixed 48x88 cell size; four digits fit in 192 pixels.
Values outside 0..9999 show dashes
and RANGE rather than wrapping or silently clipping; UART still reports the value.
Temperature/humidity numbers use a generated 24x40 font, with separate 15x24
unit labels. Both are right-aligned with room for `-40.0 C` and `100.0%RH`.
The footer uses a generated 13x24 font. USB text is not displayed.

Initial CO2 bands are GOOD below 1000 ppm, FAIR from 1000 through 1499 ppm,
and POOR at 1500 ppm or above. A latched FAIR returns to GOOD below 950 ppm;
POOR returns to a lower band below 1450 ppm. This 50 ppm hysteresis prevents
threshold chatter. Invalid/stale readings show their diagnostic label instead.
UART and epaper use one freshness rule from `sampling_reading_stale()`: no
valid reading, latest measurement failure, or age >= the sampling interval.
The application passes this classification to `epaper_update()`. The label
changes on the next requested refresh, without an extra stale-data wake timer.
These labels indicate CO2/ventilation, not overall air quality or a safety rating.
Thresholds are named constants in `epaper_layout.h`. Classification uses existing
display updates and introduces no additional sampling, refresh or wake timer.

## Bring-up

After building/flashing this revision, leave USB/UART connected and enter:

```text
display
```

This powers LSOUT2/EINK_3V first, then initializes SPI2, MIPI DBI and the display.
The native controller initialization clears display memory and can visibly
refresh once before the first composed screen. A full refresh may flash the
whole panel. Then check:

```text
[epaper] active=1 init_rc=0 update_rc=0 refreshes=1 mode=full
```

Successful initialization is not proof of a visible image: SPI is write-only.
Check the physical image, orientation and legibility. Confirm SCK P0.13, MOSI
P0.14, CS P0.15, DC P0.16, RESET P0.17, BUSY P0.19 and switched 3 V supply.
BUSY is currently active HIGH, following the SSD1681 binding. The driver waits
on BUSY internally without its own timeout; a wrong polarity or stuck BUSY can
block initialization. Do not use repeated automatic retries for initial bring-up.
The application additionally bounds its post-refresh BUSY wait to 15 seconds.

After activation, sample attempts request an automatic refresh. Automatic
refreshes are spaced at least five minutes apart using
`EPAPER_REFRESH_INTERVAL_MS` in `src/epaper.h`, independently of the sensor
sampling interval. Pending data is rendered at the next display deadline.
UART reports, USB events and battery changes do not independently refresh it.
Outside commissioning, an explicit `display` command can refresh sooner, subject
to the driver's 30-second minimum gap. During commissioning that command also
respects five-minute spacing. `update_rc=-11` means driver throttling, not a
sensor fault. Changing `interval` for a sensor test does not speed up automatic
panel refreshes. See `SAMPLING.md` for UART commissioning.
After reset, activation is explicit again: UART `display` or a 10-second button
hold for conditioning. No automatic boot display is enabled. Conditioning shows
centered CALIBRATING for 30 seconds, then restores the normal screen; these two
user-action refreshes override the automatic cadence. See `SAMPLING.md`.

For this first version, the display supply stays on after activation. The native
refresh sequence turns off its high-voltage analog circuitry and clock; SPI
uses runtime PM. This is not yet deep sleep or rail-off operation. Panel power-off
and wake/reset handling are a separate next step after image validation.

## What to design

Start with a 200 x 200 pixel black/white canvas in your preferred image editor.
Use an integer zoom, a pixel grid, and no antialiasing when drawing bitmap icons.
The origin is the top-left; X increases rightwards and Y downwards.

1. Allocate boxes for CO2, temperature, humidity and battery information.
2. Pick text sizes and leave room for the longest values: e.g. `10000`, `-10.0 C`
   and `100.0%`. Default CFB fonts have fixed cells: 10x16, 15x24 and 20x32;
   the approved CO2 font is generated from the 20x32 font at one fixed larger size.
3. Draw borders/separators as lines. These need a few coordinates, not image arrays.
4. Design any custom icons separately, at their final pixel dimensions.
5. Save an editable original plus a 200x200 PNG reference. Mark which regions
   contain changing text; do not bake sample numbers into the background asset.

The included preview uses Zephyr's actual default bitmap fonts and the layout
header, with illustrative values. `tools/preview_epaper.py` can regenerate it
with Python/Pillow. It mirrors the initial draw code; changes to drawing logic
must also be reflected in the preview script.

```powershell
python tools/preview_epaper.py --sdk C:/ncs/v3.4.1/zephyr
```

To regenerate `src/epaper_font.c` as well as the preview after an approved
font-size change, add `--generate-font`. This produces 10,725 bytes of constant
glyph data for CO2/environment digits and footer text, registered with CFB.
The digit bitmap is
nearest-neighbour scaled from Zephyr's default font to match the approved preview.

For custom artwork, a monochrome bitmap becomes a `static const uint8_t[]`
in flash. Eight pixels fit in each byte. For example:

| Asset | Uncompressed pixel data |
|---|---:|
| 16x16 icon | 32 bytes |
| 32x32 icon | 128 bytes |
| Whole 200x200 background | 5,000 bytes |

An entire background array is an option for detailed artwork, not a requirement.
It would still be combined with dynamic text in the RAM framebuffer. The initial
implementation uses no bitmap asset arrays; bitmap compositing can be added when
you have an icon/background to use. The Zephyr driver handles the panel's transfer
format, so artwork should be converted to a documented pixel packing before use.

Sources: [Zephyr CFB](https://docs.zephyrproject.org/latest/doxygen/html/group__monochrome__character__framebuffer.html),
[SSD1681 binding](https://docs.zephyrproject.org/latest/build/dts/api/bindings/display/solomon%2Cssd1681.html),
[deferred device initialization](https://docs.zephyrproject.org/latest/kernel/drivers/index.html#deferred-initialization).
