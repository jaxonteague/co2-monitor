# USB diagnostics and nPM1300 setup

Use `build-peripherals` for battery/USB measurements. The basic build has no
PMIC driver, so it deliberately stays silent rather than assuming USB is present.
UART uses P0.06 TX / P0.07 RX at 115200 baud, 8N1, without flow control.

The application polls nPM1300 VBUS presence about once per second. It prints
diagnostics on USB insertion and about every five seconds while USB power
remains present. Every output line rechecks VBUS; a failed I2C query suppresses
output. USB power presence does not prove a computer or serial terminal is
connected. A wall charger also counts as USB present.

Diagnostic lines include uptime, separate measurement/sleep error codes, CO2,
temperature, humidity, reading age/staleness, sample count/countdown, measurement
duration, consecutive/total measurement failures, sleep failures, power-read
failures, battery millivolts, approximate percentage, and decoded charger state
and fault bits alongside raw registers. Boot banners, UART console and SDK logging are
disabled, so they cannot bypass the USB gate. The UART peripheral remains
configured; this is output gating, not full low-power UART suspension.

On USB insertion, a startup summary reports firmware version, saved reset flags,
initialization errors, and configuration. Reset flags are captured once at boot
and cleared for the next reset; the summary can be reprinted on reconnection.
Zero flags mean unknown, not confirmed power-on/brownout on nRF52832.

## UART commands and sampling diagnostics

Send lowercase commands with CR, LF, or CRLF line endings at 115200 baud, 8N1:

| Command | Behaviour |
|---|---|
| `status` | Refresh PMIC readings and print a report immediately |
| `sample` | Take a single-shot sample now, then print a report; requires at least 5 seconds since the last sample start |
| `interval 300` | Set sampling interval in integer seconds, 5..600; reports the new value |
| `help` | Print the command list |

Intervals remain in RAM and revert to five minutes after reset. A manual sample
starts a new sampling interval. Commands received together are coalesced into
one report/sample request. No automatic adaptive policy is implemented.
Input is buffered by an RX interrupt (128 bytes) while measurement blocks;
lines longer than 47 characters and malformed input are discarded. RX overflow
flushes the entire queue and discards input until the next newline; send a newline
and retry the command if this occurs.
No local character echo is generated; enable terminal local echo if needed.
Commands are discarded while USB is absent or its status is unknown.

The last valid sensor reading is retained when a later measurement fails and
marked stale. A successful read followed by a failed sleep command remains a
valid measurement, with a separate sleep failure. `sleep_command=ok` only confirms
the command transaction, not a measured sleep current. Measurement duration
includes waking and fetching channels but excludes the sleep command.
Power-read failure totals count refresh attempts, not unique faults; a sample
and a diagnostic report can both refresh power in the same loop.
The sensor schedule is checked about every 20 ms on USB and every second on
battery, plus blocking conversion time. E-paper drivers and SPI are disabled
for sensor/UART bring-up; the saved overlay is retained for later use.

Illustrative output (values are examples, not hardware measurements):

```text
[diag] uptime_ms=305000 measurement_rc=0 sleep_rc=0 power_rc=0
[sampling] interval_ms=300000 next_ms=295000 attempts=2 samples_ok=2 samples_failed=0
[health] consecutive_measurement_failures=0 sleep_failures=0 power_read_failures=0
[sensor] measurement_ms=507 sleep_attempted=1 sleep_command=ok
[sensor] co2_ppm=612 temperature_mC=24300 humidity_milli_pct=48200 age_ms=4493 stale=0
[battery] voltage_mV=3980 rough_pct=75 estimate_valid=1 uncalibrated=1 usb_bias_possible=1
[pmic] state=constant_current status=0x08 error=0x00 supplement=0 charge_target_mA=500
```

Charger decoding follows Nordic's `BCHGCHARGESTATUS` and `BCHGERRREASON`
register definitions in the [nPM1300 specification](https://docs.nordicsemi.com/r/bundle/ps_npm1300/page/chapters/charger.html).
Charge-complete status does not establish that a battery is physically present;
no battery-presence inference uses reserved bit 0. Faults are reported, not
automatically cleared. D6 remains PMIC-controlled and D7 remains off.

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
Check commands with CR/LF/CRLF, invalid intervals (`4`, `601`, negative, or
non-numeric), oversized lines, and input sent during conversion. Confirm failed
measurements retain a stale last-good reading and that sleep errors are separate.
Verify manual sampling resets the countdown and refuses intervals below 5 seconds.
Verify reset reporting after an external reset and an MCU software reset.

Both configurations compile with SDK v3.4.1. UART/USB gating, PMIC settings,
and voltage accuracy have not been tested on the actual board yet.
