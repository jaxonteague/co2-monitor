# CO2 monitor firmware

C firmware for the BMD-300 (nRF52832, 512 KiB flash / 64 KiB RAM), built with
nRF Connect SDK v3.4.1 (Zephyr 4.4.2). The custom board target is
`co2_monitor/nrf52832`. Sensor readout, UART, PMIC and epaper operation have
initial hardware validation; CO2 accuracy remains under investigation.
See the [project overview](../README.md) for board photos and hardware details.

## Install and open

1. Clone the repository to a path without spaces, for example
   `C:\Projects\co2-monitor`, and open `firmware/co2-monitor.code-workspace`
   in VS Code. The supplied firmware workspace uses that application path and
   an SDK at `C:\ncs\v3.4.1`; adjust its paths if your installation differs.
   The SDK is referenced in place and is not part of this repository.
   On the original development PC, the space-free project path is a junction
   to the Desktop checkout. Continue using that path for Nordic builds.
2. Open Nordic's nRF Connect sidebar, then **Install SDK** / **Manage SDKs**.
3. Install **nRF Connect SDK v3.4.1** and its matching toolchain for the
   configuration validated here. Other versions require a fresh build and review.
4. Add this `firmware` folder as an existing application.
5. Add a build configuration using **`co2_monitor/nrf52832`**. The custom
   board is in `boards/others/co2_monitor`; the firmware workspace is its board
   root. `app.overlay` holds application policy instead of DK pin overrides.
   Both ordinary builds and sysbuild register this board root automatically.
   Use build directory `build`; no extra Kconfig fragments or overlays are needed.
6. Build. The verified SDK v3.4.1 build uses sysbuild and places the application
   ELF at `build/firmware/zephyr/zephyr.elf`.

From an **nRF Connect terminal** with the installed SDK/toolchain selected:

```powershell
west build -b co2_monitor/nrf52832 -d build . --pristine
west flash -d build --runner jlink
```

Use a compatible SWD probe (for example J-Link or an appropriate Nordic DK).
This project uses a **SEGGER J-Link EDU Mini**. Install the J-Link Software
and Documentation Pack, which includes Commander, GDB Server and RTT tools.
The supplied workspace expects J-Link under `%USERPROFILE%\SEGGER\JLink`;
adjust its terminal PATH and Cortex-Debug GDB server path if necessary.
Reload VS Code and open a new terminal after changing these paths.
Flashing through the project's EDU Mini has been verified with J-Link 9.84.
In nRF Connect, select the EDU Mini in Connected Devices and use the build
configuration's Debug action. Select `debug.conf` as an extra Kconfig fragment
for a debug build, then rebuild. The target is `nRF52832_xxAA`, interface SWD.
Start at 1000 kHz SWD speed for initial board bring-up.
For command-line flashing: `west flash -d build --runner jlink --dev-id SERIAL`,
replacing SERIAL with the probe's serial number if multiple probes are present.
Power the target board separately and connect its 3 V rail to the probe's VTref,
along with GND, SWDIO, SWCLK and optionally RESET/SWO. Use the appropriate
10-pin Cortex to 14-pin STDC14 adapter or cable; do not assume pin numbers match.
The CH340K USB-to-UART connection alone does not provide SWD programming.
Repair the swapped J3 SWDIO/SWO wiring before using that connector:
U6 pad 44 -> J3 pin 4; U6 pad 36 -> J3 pin 8.
Open the CH340 serial port at 115200 baud, 8N1, without hardware flow control.
The normal build includes USB-gated diagnostics about every five seconds.
See `POWER_AND_DIAGNOSTICS.md` for battery settings and report format.

## Board connections confirmed from schematic

| Function | GPIO | Module pad |
|---|---|---|
| UART TX / RX | P0.06 / P0.07 | 22 / 23 |
| I2C SDA / SCL | P0.11 / P0.12 | 27 / 28 |
| epaper SCK / MOSI / CS / DC | P0.13 / .14 / .15 / .16 | 31 / 32 / 33 / 34 |
| epaper RESET / BUSY | P0.17 / P0.19 | 35 / 37 |
| SWO / DEBUG test point / RESET | P0.18 / P0.20 / P0.21 | 36 / 38 / 39 |
| User button | P0.22 | 40 |
| RGB red / green / blue | P0.05 / P0.04 / P0.03 | 21 / 20 / 19 |
| EEPROM write control | P0.08 | 24 |
| LINK1 / LINK2 | P0.27 / P0.26 | 8 / 7 |
| nPM1300 GPO_IRQ / GPO_PLW | P0.30 / P0.31 | 11 / 12 |
| 32.768 kHz crystal | P0.00 / P0.01 | 13 / 14 |

## Next firmware stages

See `PERIPHERALS.md` for native-driver configuration for STCC4 and nPM1300.
The 200 x 200 SSD1681 display is enabled for explicit
activation with the UART `display` command. It does not initialize automatically
at boot. See `EPAPER.md` for the first layout and graphics workflow.

- Add the M24512 EEPROM driver to the existing shared I2C bus.
- Investigate CO2 accuracy and validate commissioning under controlled conditions.
- Measure board sleep current and battery life.
- Validate the configured 4.2V/240mA charging with 24mA termination on hardware. No NTC is fitted;
  see `POWER_AND_DIAGNOSTICS.md` for settings and limitations.
- Use rough voltage-based battery percentage; model-based fuel gauging is
  intentionally excluded. No external battery ADC divider is needed.
- Evaluate further epaper power savings and refresh behaviour.
- Add BLE after the sensing and power behaviour are validated.

Normal sampling is every five minutes, with STCC4 sleep and event-driven MCU
System ON sleep between work. Diagnostics run while USB is present. UART
`factory_reset` verifies the sensor reset and starts 12-hour commissioning;
JP4 has no commissioning role. See [SAMPLING.md](SAMPLING.md) and
[POWER_AND_DIAGNOSTICS.md](POWER_AND_DIAGNOSTICS.md) before using that command.
