# Peripheral integration

The firmware uses the STCC4, SSD16xx and nPM13xx drivers supplied with
nRF Connect SDK v3.4.1. No additional sensor-library repositories are required.

| Component | Interface | Integration |
| --- | --- | --- |
| STCC4 | I2C, 0x64 | Native single-shot driver; continuous commissioning and maintenance commands in `sensors.c` |
| SHT41 | STCC4's dedicated I2C bus, 0x44 | Temperature and humidity read through STCC4 |
| nPM1300 | I2C, 0x6B | Native MFD, charger, regulator, GPIO and LED drivers |
| SSD1681 | SPI, 1 MHz | Native display driver and monochrome Character Framebuffer |
| M24512 EEPROM | Shared I2C bus | Hardware fitted; firmware support deferred |

Shared I2C runs at 400 kHz on P0.11/P0.12. The display uses SPI2 without MISO.
Physical connections are defined in the custom board devicetree; driver selection
and application policy are in `prj.conf` and `app.overlay`.

STCC4 obtains temperature and humidity compensation from the attached SHT41.
Pressure compensation remains at the sensor default; no pressure sensor or
runtime pressure update is implemented.

The nPM1300 supplies the main 3.0 V rail from BUCK2. Charging is configured for
4.2 V, 240 mA and 10% termination. Battery voltage comes from the PMIC;
the MCU ADC and model-based fuel gauging are unused.

The display supply and SPI/DBI/panel initialization are deferred until a UART
display request or button-conditioning action. Refreshes use the controller's
full-refresh OTP settings; partial refresh is not implemented.

[Sampling](SAMPLING.md) · [Power and diagnostics](POWER_AND_DIAGNOSTICS.md) ·
[Epaper](EPAPER.md)
