# CO2 monitor firmware

Minimal nRF Connect SDK / Zephyr UART bring-up for the BMD-300 (nRF52832,
512 KiB flash / 64 KiB RAM). Successfully compiled with nRF Connect SDK
v3.4.1 (Zephyr 4.4.2). The custom board target is `co2_monitor/nrf52832`;
sensor/UART/PMIC operation has initial hardware validation. Display support
is available for controlled bring-up; see [EPAPER.md](EPAPER.md).

## Install and open

1. Open `C:\Projects\co2-monitor\firmware\co2-monitor.code-workspace`
   in VS Code. Nordic requires an application path without whitespace.
   `C:\Projects\co2-monitor` is a Windows junction to the original Desktop
   project, so edits through either path affect the same files. Always use
   the space-free path for Nordic applications, terminals and build folders.
   All firmware editor configuration is kept inside `firmware`.
   The workspace also opens the installed `C:\ncs\v3.4.1` SDK as a second
   folder so Nordic can discover its west workspace even if CMake registry
   discovery fails. This references the SDK in place; it does not copy it
   into the project. The existing build has explicit local Nordic SDK and
   toolchain metadata in `build/.vscode-nrf-connect.json`.
2. Open Nordic's nRF Connect sidebar, then **Install SDK** / **Manage SDKs**.
3. Install a stable SDK release and its matching toolchain together. Prefer
   the pre-packaged installation at `C:\ncs`; avoid preview releases.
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
J-Link 9.84 was installed on this PC at `C:\Users\jaxon\SEGGER\JLink`.
The workspace terminal PATH and Cortex-Debug GDB server path point there.
Reload VS Code and open a new terminal after this change. Commander starts
successfully, but no probe was detected during setup; hardware communication
has not been verified yet. Existing SEGGER USB drivers are registered in Windows.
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

See `PERIPHERALS.md` for the optional native-driver configuration already added
for STCC4 and nPM1300. The 200 x 200 SSD1681 display is enabled for explicit
activation with the UART `display` command. It does not initialize automatically
at boot. See `EPAPER.md` for the first layout and graphics workflow.

- Validate the custom board pin routing, crystal and SWD connection on hardware.
- Add the M24512 EEPROM driver to the existing shared I2C bus.
- Validate STCC4/SHT41 readout and nPM1300 voltage/USB reporting on hardware.
- Validate the configured 4.2V/240mA charging with 24mA termination on hardware. No NTC is fitted;
  see `POWER_AND_DIAGNOSTICS.md` for settings and limitations.
- Use rough voltage-based battery percentage; model-based fuel gauging is
  intentionally excluded. No external battery ADC divider is needed.
- Validate the initial display layout, BUSY polarity and SSD1681 OTP refresh settings.
- Add BLE and power management after basic board bring-up works.

Periodic USB diagnostics are for bring-up; full low-power operation is future work.
