# CO2 monitor custom board

Target: `co2_monitor/nrf52832`. Hardware is the BMD-300 module with
512 KiB flash, 64 KiB RAM, a module high-frequency crystal and the PCB's
external 32.768 kHz crystal. P0.21 is hardware reset; P0.09/10 use GPIO mode.

`co2_monitor_nrf52832.dts` describes physical devices and signals.
`co2_monitor_nrf52832-pinctrl.dtsi` holds UART, I2C and future SPI routing.
The board defconfig selects the external LF crystal, GPIO, serial and MPU.
No DK LEDs, buttons, Arduino connectors or bootloader partitions are inherited.
The application still links at flash offset zero, without a bootloader.

- UART: TX P0.06, RX P0.07, 115200 baud; CH340K is USB-powered.
- Shared I2C: SDA P0.11, SCL P0.12, 400 kHz.
- nPM1300: 7-bit address 0x6B, IRQ GPIO0 to P0.30, power-loss GPIO1 to P0.31.
- STCC4: 7-bit address 0x64, with the SHT41 connected to its own sensor bus.
- D7 status RGB: red P0.05, green P0.04, blue P0.03; active high.
- Link 1/2: P0.27/26, internal pull-ups, grounded links are active low.
- Future epaper: SCK P0.13, MOSI P0.14, CS P0.15, DC P0.16,
  reset P0.17, busy P0.19; nPM1300 LSOUT2 is its switched supply.

PMIC, charger and STCC4 hardware nodes are described by the board. The single
normal application enables them in `app.overlay` and selects their drivers in
`prj.conf`.
The application `app.overlay` supplies 4.20 V / 240 mA / 10% termination,
USB startup current and STCC4 single-shot mode. Epaper drivers are deferred until
the UART `display` command enables the supply and initializes SPI/DBI/panel;
EEPROM support is deferred. MCU unused-pin setup stays in `board_io.c`.

The user button (S1/P0.22) and debug test point (TP3/P0.20) are disconnected
at boot. Optional templates in `board_io.c`, declared in `monitor.h`,
provide init/read-or-set/disable functions, but the application does not call
them yet. The button uses its external PCB pull-up, with no internal pull-up;
its raw read returns 1 when pressed. Future button actions require debounce
and an explicit wake policy. The debug output starts LOW when enabled and
can be used for scope/logic-analyser timing markers; it is separate from SWO.

J-Link is the default flash/debug runner, targeting `nRF52832_xxAA` over SWD
at 1000 kHz. Power and VTref must come from the target board. The board's
SWDIO/SWO connector wiring must be repaired as documented in the main firmware
README; a board definition cannot fix physical wiring. Flash/debug hardware
operation is not yet validated.

From the firmware directory in an SDK terminal:

```powershell
west build -b co2_monitor/nrf52832 -d build . --pristine
west flash -d build --runner jlink
```

The application and its custom sysbuild CMake entry register the firmware
folder as `BOARD_ROOT`. VS Code automatically discovers workspace folders
containing `boards/`; the workspace also explicitly lists the board root.
