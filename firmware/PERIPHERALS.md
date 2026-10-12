# Native peripheral drivers

The installed nRF Connect SDK v3.4.1 includes STCC4, SSD16XX and nPM13xx
drivers. No extra downloaded sensor libraries or west workspace are needed.

Enable the optional configuration in Nordic's Add Build Configuration dialog:

- Board: `nrf52dk/nrf52832`
- Build directory: `build-peripherals`
- Extra Kconfig fragment: `peripherals.conf`
- Extra Devicetree overlay: `peripherals.overlay` (in addition to `app.overlay`)

Or use an SDK-enabled nRF Connect terminal from the space-free firmware path:

```powershell
west build -b nrf52dk/nrf52832 -d build-peripherals . -- '-DEXTRA_CONF_FILE=peripherals.conf' '-DEXTRA_DTC_OVERLAY_FILE=peripherals.overlay'
```

The current application still prints its UART heartbeat. Enabled drivers
initialize at boot, but no application measurement/display loop is added yet.
This configuration compiled successfully with SDK v3.4.1 on 2026-10-12,
using 48,760 bytes of flash and 6,272 bytes of static RAM. Framebuffer runtime
allocation and later application features add to that RAM usage.

| Component | Integration | Application API |
|---|---|---|
| STCC4 | Native driver at I2C address 0x64; single-shot mode | `sensor_sample_fetch()` and `sensor_channel_get()` |
| SHT41 | Controlled by STCC4 on its separate sensor bus | Read temperature and humidity through STCC4 |
| nPM1300 | Native base MFD driver at 0x6b | `zephyr/drivers/mfd/npm13xx.h` |
| SSD1681 | Native SSD16XX through MIPI DBI SPI, 200 x 200 | Zephyr display API and character framebuffer |

Shared I2C is configured at 400 kHz on P0.11/P0.12. Display pins follow
the schematic: SCK P0.13, MOSI P0.14, CS P0.15, DC P0.16, RESET P0.17,
BUSY P0.19. SPI starts at 1 MHz. No MISO is assigned.

Display full refresh uses controller OTP settings; the exact panel waveform
and appearance must be checked on hardware. Partial refresh is not enabled.

Charger, regulator, and PMIC GPIO child drivers are not configured yet. Fuel
gauging is not enabled: a suitable battery model and measurement setup remain
necessary. The nPM1300 base driver does initialize the PMIC; this configuration
is not a passive bus scan. No charging current or voltage is set by this overlay.

The STCC4 sensor driver is sufficient for ordinary CO2/temperature/humidity
readout. Sensirion's C library remains an option if calibration or advanced
commands not exposed by this SDK driver are needed later.
