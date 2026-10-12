# USB diagnostics and nPM1300 setup

Use `build-peripherals` for battery/USB measurements. The basic build has no
PMIC driver, so it deliberately stays silent rather than assuming USB is present.
UART uses P0.06 TX / P0.07 RX at 115200 baud, 8N1, without flow control.

The application polls nPM1300 VBUS presence about once per second. It prints
diagnostics on USB insertion and about every five seconds while USB power
remains present. Every output line rechecks VBUS; a failed I2C query suppresses
output. USB power presence does not prove a computer or serial terminal is
connected. A wall charger also counts as USB present.

Diagnostic lines include uptime, sensor/power/display error codes, CO2,
temperature, humidity, battery millivolts, approximate percentage, raw charger
status and raw charger error. Boot banners, UART console and SDK logging are
disabled, so they cannot bypass the USB gate. The UART peripheral remains
configured; this is output gating, not full low-power UART suspension.

## Battery configuration

The purchased cell is advertised as DLG POWER 14500, 1200 mAh, 3.7 V nominal.
There is no battery NTC thermistor. The charger driver uses `thermistor-ohms=0`
and does not report battery temperature. MCU/PMIC die or ambient temperature
must not be presented as measured battery temperature.

BUCK2 (schematic VOUT2) is set to 3.0 V and always on. Other PMIC outputs are
not changed by this regulator configuration. The charger driver programs
user-confirmed 4.2 V termination and a user-selected 500 mA maximum charge current
(about 0.42C of 1200 mAh), with 10% termination current (50 mA), a 100 mA startup USB input limit and
1 A battery discharge limit. Charging is enabled. The application reads USB-C
source capability through the PMIC: default 500 mA sources receive a 500 mA
input limit, while sources advertising at least 1.5 A receive a 1 A input limit.
Actual charging can be lower than 500 mA due to source limits, system load,
thermal regulation and the constant-voltage taper. Without an NTC, the board cannot provide
battery-temperature-based charging protection.

## PMIC status LED

The schematic's D6 RGB LED connects LED0 through R1 to blue, LED1 through
R13 to green, and LED2 through R12 to red. The nPM1300 LED driver configures
green in built-in charging mode and red in built-in error mode. Blue is in
host mode and explicitly switched off during application initialization,
including after an MCU-only reset. No application polling or blinking loop
controls the green/red indications. Green indicates charging, rather than
a separate charge-complete indication; red indicates the PMIC's error signal.
These modes are applied during firmware startup and require hardware validation.

## Approximate percentage

No Nordic fuel-gauge library or battery model is used. Battery millivolts are
converted linearly between 3300 mV (0%) and 4200 mV (100%), clamped at the ends.
For example, 3750 mV produces 50%. The endpoints are adjustable development
assumptions, not measured calibration of this cell. Percentage is marked invalid
outside 2500..4450 mV. That range does not implement battery detection; nPM1300
can report voltage even with the cell removed.

This estimate is especially biased during charging or load transients. The
UART explicitly labels it uncalibrated. Never use it to choose charge voltage,
set charge current, or replace hardware battery protection. Display code can
consume voltage/percentage validity flags when its layout is implemented.

## Hardware acceptance checks

Once the board arrives, confirm USB insertion/removal gates UART output, compare
battery voltage against a multimeter, verify BUCK2 at 3.0 V, and check error
reporting with devices disconnected. Test the actual CH340 serial connection.
Verify charging current, termination and thermal behaviour with the actual cell.

Both configurations compile with SDK v3.4.1. UART/USB gating, PMIC settings,
and voltage accuracy have not been tested on the actual board yet.
