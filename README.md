# CO₂ Monitor

A battery-powered CO₂ monitor with a custom PCB, a 200 × 200 monochrome epaper
display, and firmware written in C using Nordic's nRF Connect SDK / Zephyr.
The display shows CO₂, temperature, relative humidity, battery charge, and a GOOD / FAIR / POOR CO₂ label.

| Front | Rear |
| --- | --- |
| ![Assembled monitor with its epaper display](docs/images/assembled-front.jpg) | ![Rear of the assembled PCB, showing components and the 14500 cell](docs/images/assembled-rear.jpg) |

## Hardware

- **BMD-300 / nRF52832** microcontroller with an external 32.768 kHz crystal.
- **Sensirion STCC4 + SHT41** for CO₂, temperature and humidity.
- **SSD1681-based epaper display**, 200 × 200 pixels, black and white.
- **Nordic nPM1300** for USB-C charging, the 3 V rail and battery-voltage readings.
- **14500 Li-ion cell**, with charging configured for 4.2 V, 240 mA and 10% termination.
- **CH340K USB UART** for diagnostics and commands; J-Link SWD for programming.

## Firmware

Normal sampling runs every five minutes, with the sensor asleep between readings
and the MCU using event-driven System ON sleep. USB-connected diagnostics run at
115200 baud, 8N1, without flow control. UART commands include `status`, `sample`,
`display`, `selftest`, `interval <seconds>` and `factory_reset`.

`factory_reset` clears the sensor's learned calibration history and starts a
12-hour continuous commissioning run. Battery percentage uses a voltage lookup
table; model-based fuel gauging is not enabled. BLE and EEPROM support are deferred.

This is a prototype under hardware evaluation. CO₂ accuracy remains under
investigation; the display labels are ventilation indicators, not a safety rating.

## Remaining work

- Resolve the outdoor CO₂ offset and characterize five-minute sampling accuracy.
- Measure whole-board sleep current and battery life.
- Add EEPROM storage and BLE support.

## Repository

| Folder | Contents |
| --- | --- |
| [firmware/](firmware/) | C source, custom Zephyr board, configuration, build instructions and firmware notes |
| [pcb/](pcb/) | KiCad schematic, PCB and manufacturing files |
| [datasheets/](datasheets/) | Component and battery reference documents |
| [docs/images/](docs/images/) | Photos of the assembled monitor |

[Firmware configuration](firmware/README.md) and design notes cover
[sampling and commissioning](firmware/SAMPLING.md),
[power and UART diagnostics](firmware/POWER_AND_DIAGNOSTICS.md), and
[epaper graphics](firmware/EPAPER.md).
