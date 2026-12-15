# Custom board

Target: `co2_monitor/nrf52832`. The board uses a BMD-300 module with
512 KiB flash, 64 KiB RAM and an external 32.768 kHz crystal for LFCLK.
P0.21 is hardware reset; NFC functionality is disabled on P0.09/P0.10.

## Definition files

- `co2_monitor_nrf52832.dts`: physical devices, supplies and signals.
- `co2_monitor_nrf52832-pinctrl.dtsi`: UART, I2C and SPI pin states.
- `co2_monitor_nrf52832_defconfig`: board clock, GPIO, serial and MPU defaults.
- `board.cmake`: J-Link flash/debug runner.
- `board.yml` and `co2_monitor_nrf52832.yaml`: board identity and capabilities.

The application and sysbuild configuration register the firmware directory as
`BOARD_ROOT`. No DK LEDs, Arduino connectors or bootloader partitions are inherited.
The firmware links at flash offset zero.

## Interfaces

| Interface | Connection |
| --- | --- |
| USB UART | TX P0.06, RX P0.07; USB-powered CH340K |
| Shared I2C | SDA P0.11, SCL P0.12; 400 kHz |
| nPM1300 | Address 0x6B; IRQ to P0.30, power-loss warning to P0.31 |
| STCC4 | Address 0x64; SHT41 on the sensor's separate I2C controller |
| Epaper SPI | SCK P0.13, MOSI P0.14, CS P0.15, DC P0.16 |
| Epaper controls | RESET P0.17, BUSY P0.19; supply from nPM1300 LSOUT2 |
| D7 status RGB | Red P0.05, green P0.04, blue P0.03; active high |
| User button | P0.22, active low, external pull-up |
| Links 1 / 2 | P0.27 / P0.26; sampled at boot, then disconnected |
| TP3 | P0.20; dormant debug-output API |

The button uses PORT/SENSE interrupts and 30 ms debounce. A 10-second hold
requests STCC4 conditioning. TP3 remains disconnected during normal operation.

Application policy is in `app.overlay`: 4.2 V / 240 mA / 10% charging,
STCC4 single-shot mode and deferred epaper initialization. EEPROM firmware
support is deferred.

J-Link targets `nRF52832_xxAA` over SWD at 1000 kHz. Target power and VTref
come from the board. Flashing has been verified with the SEGGER EDU Mini.
