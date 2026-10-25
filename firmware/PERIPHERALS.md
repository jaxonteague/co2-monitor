# Native peripheral drivers

The installed nRF Connect SDK v3.4.1 includes STCC4, SSD16XX and nPM13xx
drivers. No extra downloaded sensor libraries or west workspace are needed.

The single normal configuration includes the PMIC and sensor drivers in
`prj.conf` and enables their devices in `app.overlay`. No extra fragments are
required. In Nordic's Add Build Configuration dialog, select:

- Board: `co2_monitor/nrf52832`
- Build directory: `build`

Or use an SDK-enabled nRF Connect terminal from the space-free firmware path:

```powershell
west build -b co2_monitor/nrf52832 -d build .
```

The application fetches STCC4 CO2/temperature/humidity and nPM1300 battery
voltage. UART diagnostics and commands are gated by PMIC USB power presence.
Epaper SPI/DBI/panel drivers are compiled but initialization is deferred until
the UART `display` command enables the supply. See `EPAPER.md` for layout/design
and first-image validation.
See `POWER_AND_DIAGNOSTICS.md` for commands, timing and battery settings.
STCC4 now sleeps between five-minute single-shot samples; see `SAMPLING.md`.

| Component | Integration | Application API |
|---|---|---|
| STCC4 | Native driver at I2C address 0x64; single-shot mode | `sensor_sample_fetch()` and `sensor_channel_get()` |
| SHT41 | Controlled by STCC4 on its separate sensor bus | Read temperature and humidity through STCC4 |
| nPM1300 | MFD, charger measurement and BUCK2 regulator drivers at 0x6b | Sensor and regulator APIs |
| SSD1681 | Native driver; manual activation and full refresh | Zephyr display API and character framebuffer |

Shared I2C is configured at 400 kHz on P0.11/P0.12. Display pins follow
the schematic: SCK P0.13, MOSI P0.14, CS P0.15, DC P0.16, RESET P0.17,
BUSY P0.19. SPI starts at 1 MHz. No MISO is assigned.

Display full refresh uses controller OTP settings; the exact panel waveform
and appearance must be checked on hardware. Partial refresh is not enabled.

The charger is enabled at 4.2V with a user-selected 240mA limit (about 0.20C of 1200mAh)
and minimum 10% termination current (24mA),
with USB input limits adapted to source capability. BUCK2 supplies 3.0V. No NTC is fitted.
No model-based fuel gauging is used; only an uncalibrated voltage estimate.
PMIC GPIO0 drives the IRQ connection to P0.30 for VBUS and charger events.
GPIO1 drives the power-loss warning on P0.31. See `POWER_AND_DIAGNOSTICS.md`
for wake-up handling and power-loss limitations.

The STCC4 sensor driver is sufficient for ordinary CO2/temperature/humidity
readout. Sensirion's C library remains an option if calibration or advanced
commands not exposed by this SDK driver are needed later.
