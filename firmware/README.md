# Firmware

C firmware for the BMD-300 / nRF52832, using nRF Connect SDK v3.4.1 and
Zephyr 4.4.2. The custom board target is `co2_monitor/nrf52832`, with
512 KiB flash and 64 KiB RAM.

The application handles STCC4/SHT41 measurements, nPM1300 power management,
epaper rendering and USB-gated UART diagnostics. Sensor readout, display output,
UART, J-Link flashing, sensor conditioning and the factory-reset command have
been exercised on the assembled board. CO₂ accuracy remains under investigation.

## Build configuration

| File | Responsibility |
| --- | --- |
| `prj.conf` | Driver selection, runtime power management, stacks and framebuffer heap |
| `app.overlay` | Charging policy, single-shot sensor mode and deferred display initialization |
| `boards/others/co2_monitor/` | Physical devices, pin assignments, clocks and debug runner |
| `sysbuild/CMakeLists.txt` | Custom board discovery for the sysbuild application |

The build uses the matching Nordic SDK toolchain. Application paths are kept
free of whitespace. The firmware VS Code workspace references the SDK at
`C:/ncs/v3.4.1` and the application at `C:/Projects/co2-monitor/firmware`;
these are local development paths rather than repository dependencies.

Build and flash commands, from the firmware directory in the SDK environment:

```powershell
west build -b co2_monitor/nrf52832 -d build . --sysbuild
west flash -d build --runner jlink
```

The application ELF is `build/firmware/zephyr/zephyr.elf`. The firmware links
at flash offset zero, without a bootloader. Generated builds and debug output
are excluded from Git.

Programming uses a SEGGER J-Link EDU Mini over SWD at 1000 kHz. J-Link 9.84
has been used successfully. The target provides power and VTref; the USB UART
bridge is separate from the programming interface. `debug.conf` is the optional
debug configuration fragment.

## Board connections

| Function | GPIO | BMD-300 pad |
| --- | --- | --- |
| UART TX / RX | P0.06 / P0.07 | 22 / 23 |
| I2C SDA / SCL | P0.11 / P0.12 | 27 / 28 |
| Epaper SCK / MOSI / CS / DC | P0.13 / P0.14 / P0.15 / P0.16 | 31 / 32 / 33 / 34 |
| Epaper RESET / BUSY | P0.17 / P0.19 | 35 / 37 |
| SWO / debug test point / RESET | P0.18 / P0.20 / P0.21 | 36 / 38 / 39 |
| User button | P0.22 | 40 |
| Status RGB red / green / blue | P0.05 / P0.04 / P0.03 | 21 / 20 / 19 |
| EEPROM write control | P0.08 | 24 |
| LINK1 / LINK2 | P0.27 / P0.26 | 8 / 7 |
| nPM1300 IRQ / power-loss warning | P0.30 / P0.31 | 11 / 12 |
| 32.768 kHz crystal | P0.00 / P0.01 | 13 / 14 |

## Remaining work

- Resolve the outdoor CO₂ offset and assess five-minute sampling accuracy.
- Measure whole-board sleep current and battery life.
- Characterize charging current, termination and thermal behaviour with the fitted cell.
- Evaluate epaper rail-off operation.
- Add EEPROM storage and BLE.

[Application structure](src/README.md) · [Peripheral integration](PERIPHERALS.md) ·
[Sampling](SAMPLING.md) · [Power and diagnostics](POWER_AND_DIAGNOSTICS.md) ·
[Epaper](EPAPER.md)
