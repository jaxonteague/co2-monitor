# CO2 monitor firmware

Minimal nRF Connect SDK / Zephyr UART bring-up for the BMD-300 (nRF52832,
512 KiB flash / 64 KiB RAM). Successfully compiled with nRF Connect SDK
v3.4.1 (Zephyr 4.4.2) on 2026-10-12; not yet tested on hardware.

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
5. Add a build configuration using `nrf52dk/nrf52832`. `app.overlay` remaps
   UART and removes DK LEDs/buttons. This is a temporary base for bring-up,
   not a claim that this PCB is an nRF52 DK.
6. Build. The verified SDK v3.4.1 build uses sysbuild and places the application
   ELF at `build/firmware/zephyr/zephyr.elf`.

From an **nRF Connect terminal** with the installed SDK/toolchain selected:

```powershell
west build -b nrf52dk/nrf52832 -d build . --pristine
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
Expected output: a startup banner and an `Alive` message every five seconds.

## Board connections confirmed from schematic

| Function | GPIO | Module pad |
|---|---|---|
| UART TX / RX | P0.06 / P0.07 | 22 / 23 |
| I2C SDA / SCL | P0.11 / P0.12 | 27 / 28 |
| E-ink SCK / MOSI / CS / DC | P0.13 / .14 / .15 / .16 | 31 / 32 / 33 / 34 |
| E-ink RESET / BUSY | P0.17 / P0.19 | 35 / 37 |
| SWO / DEBUG test point / RESET | P0.18 / P0.20 / P0.21 | 36 / 38 / 39 |
| User button | P0.22 | 40 |
| RGB red / green / blue | P0.05 / P0.04 / P0.03 | 21 / 20 / 19 |
| EEPROM write control | P0.08 | 24 |
| LINK1 / LINK2 | P0.27 / P0.26 | 8 / 7 |
| nPM1300 GPO_IRQ / GPO_PLW | P0.30 / P0.31 | 11 / 12 |
| 32.768 kHz crystal | P0.00 / P0.01 | 13 / 14 |

## Next firmware stages

See `PERIPHERALS.md` for the optional native-driver configuration already added
for STCC4, nPM1300, and the 200 x 200 SSD1681 display.

- Create a dedicated custom board definition after confirming the SDK version.
- Enable the shared I2C bus for nPM1300, STCC4 and M24512 EEPROM.
- Implement SHT41 through its actual STCC4 connections; it is not directly
  on the MCU I2C bus in the schematic.
- Add nPM1300 configuration after confirming cell limits, charge current,
  temperature monitoring and regulator requirements. No charging registers
  are modified by this starter application.
- Integrate Nordic's host-side fuel-gauge library and a suitable model for
  the actual 14500 cell. nPM1300 supplies measurements; state-of-charge
  estimation runs on the nRF52832. No external battery ADC divider is needed.
- Add the display driver after identifying the panel/controller model.
- Add BLE and power management after basic board bring-up works.

The initial serial heartbeat is for bring-up, not low-power operation.
