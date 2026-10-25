# USB diagnostics and nPM1300 setup

Use the single `build` configuration for battery/USB measurements. The PMIC
and sensor drivers are enabled by default.
UART uses P0.06 TX / P0.07 RX at 115200 baud, 8N1, without flow control.

The application reads USB status at startup and when nPM1300 interrupts signal
VBUS insertion/removal or charger events. It prints
diagnostics on USB insertion and about every five seconds while USB power
remains present. Every output line rechecks VBUS; a failed I2C query suppresses
output. USB power presence does not prove a computer or serial terminal is
connected. A wall charger also counts as USB present.

Diagnostic lines include uptime, separate measurement/sleep error codes, CO2,
temperature, humidity, reading age/staleness, sample count/countdown, measurement
duration, consecutive/total measurement failures, sleep failures, power-read
failures, battery millivolts, approximate percentage, and decoded charger state
and fault bits alongside raw registers. Boot banners, UART console and SDK logging are
disabled, so they cannot bypass the USB gate. UART RX and the peripheral are
suspended while USB is absent or its status is unknown, then resumed when USB
is detected. An event wakes the main loop to resume UART; a command sent before
resume may be lost, so wait for the startup summary before sending commands.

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
| `display` | Power/initialize the SSD1681 and draw the current screen; subsequent sample attempts update it. Full refreshes are limited to one per 30 seconds. |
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
The sensor schedule uses RTC deadlines and semaphore wake-ups from UART/PMIC
events, plus blocking conversion time. Epaper SPI/DBI/panel initialization is
deferred until `display`; full refreshes then follow sample attempts, manual
display requests, and USB/battery-level changes, with a 30-second minimum gap.
No display wake timer is added. See `EPAPER.md` for power and validation limits.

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

BUCK2 (schematic VOUT2) is set to 3.0 V and always on. Unused outputs are
disabled as described below. The charger driver programs
user-confirmed 4.2 V termination and a user-selected 240 mA maximum charge current
(about 0.20C of 1200 mAh), with minimum 10% termination current (24 mA), a 100 mA startup USB input limit and
1 A battery discharge limit. Charging is enabled. The application reads USB-C
source capability through the PMIC: default 500 mA sources receive a 500 mA
input limit, while sources advertising at least 1.5 A receive a 1 A input limit.
Actual charging can be lower than 240 mA due to source limits, system load,
thermal regulation and the constant-voltage taper. Without an NTC, the board cannot provide
battery-temperature-based charging protection.

The supplied manufacturer sheet specifies a 240 mA limit at 0–15°C and standard
600 mA charging at 25±2°C. The selected 240 mA meets the listed current limit
for 0–15°C; charging-temperature limits are not enforced without battery-temperature sensing.
The sheet's 12 mA termination is lower than the configured 24 mA.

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
converted using `battery_voltage_curve` at the top of `src/power.c`. Its 21 points
form a generic nonlinear Li-ion voltage/charge curve. Values between points are
linearly interpolated with integer arithmetic, rounded down to whole percentages.
Below 3300 mV the result is 0%; at/above 4200 mV it is 100%.

Intermediate points come from the typical-cell OCV data in
[Analog Devices Table 1](https://www.analog.com/en/resources/design-notes/characterizing-a-lithiumion-li-cell-for-use-with-an-opencircuitvoltage-ocv-based-fuel-gauge.html),
rounded to millivolts. The end points are adapted to the application's existing
3.3..4.2 V display range. This is not characterization of the fitted PYTES
INR14500-120: the supplied manufacturer sheets have no discharge/OCV capacity
curve, and a generic curve is not guaranteed to improve its actual accuracy.

Examples: 3700 mV gives 12%, 3821 mV gives 50%, 3900 mV gives 62%, and 4008 mV
gives 80%. The endpoints remain development assumptions, not measured calibration.
Percentage is marked invalid
outside 2500..4450 mV. That range does not implement battery detection; nPM1300
can report voltage even with the cell removed.

This estimate is especially biased during charging or load transients. The
UART explicitly labels it uncalibrated. Never use it to choose charge voltage,
set charge current, or replace hardware battery protection. Both UART and epaper
use this estimate; battery policy continues to use its separate voltage thresholds.

## Recovery, low battery and watchdog

Recoverable measurement or sleep failures schedule up to two retries, at least
five seconds apart. Each retry attempts I2C bus recovery and wake/sleep
re-synchronization, then takes another single-shot measurement. A successful
measurement plus sleep ends recovery; after exhaustion the next normal sampling
interval starts a new cycle. Unavailable/unconfigured devices (`-ENODEV` or
`-ENOTSUP`) are not repeatedly retried. No general-call reset or sensor power
cycling is used, preserving STCC4 calibration state and avoiding resets of other
devices on the shared bus. This cannot recover a physically disconnected sensor
or a driver that failed device initialization at boot. Recovery return codes and
attempt/success/exhaustion totals are reported over UART. A zero bus recovery
return does not itself prove the sensor has recovered; the measurement does.

Without USB, battery voltage and policy are checked whenever the application
processes an existing wake: normally before each scheduled sample (five minutes
by default), or on a sensor retry or PMIC event. There is no independent battery
check deadline, including in the low state. Brief RTC bookkeeping interrupts
do not themselves run an application battery check. With USB connected, policy
checks remain every 30 seconds, with voltage also refreshed for UART reports.

Critical state pauses sensor sampling. The application then wakes on PMIC
events or at the ten-minute watchdog maintenance deadline, checking battery
recovery on that wake. Two-check critical confirmation follows actual wake
checks, rather than requesting a second wake after 30 seconds:

| Condition, without USB | Action |
|---|---|
| At or below 3400 mV | Latch a low-battery warning; sampling interval stays unchanged |
| At or below 3200 mV on two consecutive valid checks | Pause sensor sampling and recovery; attempt sensor sleep |
| At or above 3500 mV | Clear low/critical state and resume sampling |
| USB detected | Resume sampling using USB power regardless of battery voltage |
| Invalid/failed voltage read | Clear pending confirmation count; retain any existing warning/critical state |

Thresholds are adjustable constants in `src/monitor.h`, chosen as initial
development values, not calibrated cell limits. No percentage or fuel-gauge
model controls this policy. Critical state is a reduced-activity mode, not a
hardware battery cutoff: MCU, PMIC and sensor supplies remain on, with USB interrupts
and battery checks continuing. Battery protection must still be provided by the
hardware/cell. D6 keeps built-in charger/error behaviour; D7 stays off.

Battery state and thresholds use matching names: `BATTERY_NORMAL` /
`BATTERY_NORMAL_MV` (3500 mV recovery), `BATTERY_LOW` / `BATTERY_LOW_MV`
(3400 mV entry), and `BATTERY_CRITICAL` / `BATTERY_CRITICAL_MV` (3200 mV,
two consecutive checks). Normal is a recovery threshold, so the 3400–3500 mV
band retains the previous state instead of toggling between normal and low.
One `battery_status` struct holds fresh PMIC readings plus the persistent level,
critical-check count and validity of the last policy voltage check. `power_read()`
preserves those policy fields while refreshing measurements. UART-only refreshes
therefore cannot erase a latched low/critical state or advance confirmation.
On USB insertion critical state is cleared before the UART report, so the current
policy report can be normal even if sampling had paused while on battery.

The nRF52832 hardware watchdog times out after 630 seconds (10.5 minutes) without a feed and
resets the MCU. Only the completed main-loop iteration feeds it; an ISR/background
thread cannot hide a main-loop hang. It continues running in CPU idle sleep and
pauses while a debugger halts the CPU. Reset reporting already decodes watchdog
resets. Setup/feed errors are exposed in UART diagnostics. On nRF52832 the running
watchdog cannot be stopped without a reset. This timeout covers the maximum
ten-minute sampling interval plus 30 seconds of processing margin. Normal
sampling feeds it without additional wake-ups; critical state, with sampling
paused, bounds idle to ten minutes to keep it fed. It replaces the earlier 30-second
timeout; a stalled main loop can now take up to 10.5 minutes to reset.

Zephyr's tickless idle lets the CPU enter System ON idle sleep while the main
thread waits, including during parts of measurement/UART operation. The main
loop waits for its next sample, recovery, battery or USB report deadline, and
wakes early for PMIC/UART events. UART is suspended without USB and the I2C controller
uses runtime PM to suspend between transactions. No System OFF/deep shutdown is
used. Actual whole-board current still needs measurement.

## PMIC wake signals and external crystal

The schematic connects nPM1300 GPIO0 (`GPO_IRQ`) to MCU P0.30, and GPIO1
(`GPO_PLW`) to P0.31. The native MFD driver configures GPIO0 as an active-high
interrupt output and handles/clears VBUS detected/removed and charger
complete/error events in deferred work. Callbacks wake the main thread through
a semaphore; normal operation has no one-second USB polling timer. If IRQ setup
or USB status access fails, a one-second degraded polling fallback remains, with
setup errors reported over UART. Registered callbacks come before the initial
USB status read, so a cable already present at boot is handled too.

GPIO1 is configured as the PMIC power-loss-warning output. `POFCONFIG` enables
active-high warning while preserving its voltage threshold (reset default
2.8 V VSYS). GPIO interrupts for both host pins use PORT/SENSE rather than
dedicated GPIOTE input channels. A live warning suppresses new measurements,
I2C and UART activity while waiting for power to recover/reset. It is an imminent
VSYS failure signal, distinct from the earlier battery-voltage warning; the PMIC
may disconnect VSYS about 30 ms after detection. The GPIO ISR only signals an
event: it cannot guarantee the main thread reacts before power disappears,
especially during a blocking measurement. No emergency EEPROM writes are made.

The external 32.768 kHz crystal is selected explicitly as the LFCLK source.
The tickless kernel uses RTC1. Application `Kconfig` selects the full 24-bit RTC
counter; the SDK's nRF52832 default uses a short 15-bit span. This removes its
one-second custom wrap, though the timer driver still needs occasional clock
maintenance interrupts (its half-span scheduling limit is about 256 seconds,
and full counter wrap about 512 seconds). Consequently, five-minute sampling
does not promise zero CPU wakes for the entire five minutes.

System ON low-power sleep retains RAM and allows RTC and GPIO wake-up. System
OFF stops LFCLK/RTC, so the MCU cannot time its own next sample in that mode.
Using PMIC hibernate would power-cycle rails and sensor state, a different
architecture. Reference: [nRF52832 clock control](https://docs.nordicsemi.com/r/bundle/ps_nrf52832/page/clock.html),
[RTC](https://docs.nordicsemi.com/r/bundle/ps_nrf52832/page/rtc.html), and
[nPM1300 power-fail warning](https://docs.nordicsemi.com/r/bundle/ps_npm1300/page/chapters/core_components/plw/doc/frontpage.html).

## Unused pins and supplies

At boot, P0.02/09/10/23/24/25/28/29 are explicitly configured with
`GPIO_DISCONNECTED`: input buffers and output drivers disconnected, pulls and
GPIO sensing disabled. NFC pin use is disabled so P0.09/10 are ordinary GPIOs.
Link 1 (P0.27/JP3) and Link 2 (P0.26/JP4) have internal pull-ups and are active-low
inputs. A fitted link to ground draws current through its pull-up.

nPM1300 GPIO3/4 are unconnected and configured as fixed low outputs, without
pulls or debounce. BUCK1/VOUT1, unused LSIN1/LSOUT1 (tied to ground), and
LSOUT2/EINK_3V are explicitly switched off;
their regulator nodes use `regulator-boot-off`, including after MCU-only resets.
BUCK2 stays on at 3.0 V. LSIN2 remains connected to that rail; only its switched
output is disabled. The unused outputs have active discharge disabled.

`epaper_init()` calls `epaper_power_set(true)` before explicitly initializing
the deferred SPI/DBI/panel devices. The first display implementation keeps
LSOUT2 enabled afterwards; it does not yet deep-sleep or power-cycle the panel.
The native full-refresh sequence disables the analog circuitry and controller
clock after refreshing. SPI uses runtime PM. Before implementing rail-off sleep,
add correct panel reset/reinitialization and disconnect panel-facing signal pins.

Startup UART `[io]` reports MCU pin setup and PMIC idle setup return codes;
`buck1=off`, `ldsw1=off` and `epaper_supply=manual` describe the requested startup policy. A nonzero
setup return code means that policy was not confirmed. Check these codes,
measure LSOUT2 voltage and idle current, and verify link levels on hardware.

## Hardware acceptance checks

Once the board arrives, confirm USB insertion/removal gates UART output, compare
battery voltage against a multimeter, verify BUCK2 at 3.0 V, and check error
reporting with devices disconnected. Test the actual CH340 serial connection.
Verify charging current, termination and thermal behaviour with the actual cell.
Verify P0.30 wakes the MCU on USB insertion/removal while UART is suspended,
charger events are cleared without an IRQ storm, and both pins have correct
voltage/polarity. Verify P0.31 under controlled supply droop and confirm normal
operation after recovery. Compare five-minute timing against an external clock
and measure sleeping MCU/board current with SWD/debugger disconnected.
Check commands with CR/LF/CRLF, invalid intervals (`4`, `601`, negative, or
non-numeric), oversized lines, and input sent during conversion. Confirm failed
measurements retain a stale last-good reading and that sleep errors are separate.
Verify manual sampling resets the countdown and refuses intervals below 5 seconds.
Verify reset reporting after an external reset and an MCU software reset.
Inject transient sensor faults and confirm no more than two five-second retries,
successful recovery ends retries, and exhaustion returns to the normal cadence.
Check warning/hysteresis and two-check critical confirmation using a controlled
battery-voltage source; confirm USB insertion resumes sampling. Measure current
with USB removed, then verify I2C and UART function after repeated suspend/resume.
To validate watchdog resets, use a test firmware that intentionally stops feeding
without halting through a debugger (the debugger halt intentionally pauses it).

The normal configuration compiles with SDK v3.4.1. UART/USB gating, PMIC settings,
and voltage accuracy have not been tested on the actual board yet.
