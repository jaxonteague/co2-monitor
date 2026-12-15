# Power and diagnostics

The nPM1300 manages charging, the 3.0 V supply, battery-voltage measurement
and USB presence detection. The CH340K UART bridge is powered from USB only.

## USB UART

UART runs at 115200 baud, 8N1, without hardware flow control. Diagnostic
reports are generated approximately every five seconds while USB power is
present. UART is suspended when USB is absent or its status is unknown.

USB presence is detected through the PMIC, rather than the serial terminal.
A wall charger therefore enables UART too. Each transmitted line rechecks VBUS;
failed PMIC queries suppress output. Firmware console output and SDK logging
are disabled.

The receive interrupt buffers up to 128 bytes. Commands accept CR, LF or CRLF.
Lines over 47 characters and malformed input are discarded. Overflow flushes
the queue and discards the partial line through the next newline. There is no
firmware character echo.

| Command | Effect |
| --- | --- |
| `status` | Immediate diagnostic report |
| `sample` | Manual sample, with a five-second minimum gap; unavailable during commissioning |
| `selftest` | CRC-checked STCC4 internal self-test and decoded fault flags |
| `factory_reset` | Verified STCC4 factory reset followed by 12-hour continuous commissioning |
| `display` | Display activation and refresh request |
| `interval <seconds>` | RAM-only sampling interval, 5–600 seconds; locked during commissioning |
| `help` | Command summary |

Factory reset is rejected during an active run or conditioning, and on critical
battery. Reset/conditioning/startup takes about 25 seconds before reporting resumes.
The detailed sequence is recorded in [SAMPLING.md](SAMPLING.md).

Reports cover reset causes, initialization results, sample age and health,
recovery counters, commissioning progress, PMIC wake events, watchdog state,
display state, battery voltage and charger status. Failed samples retain the last
good reading. Measurement and sleep errors remain separate.

Battery policy and reporting share one PMIC measurement snapshot per application
iteration. Live USB checks remain separate. Charger events are processed without
forcing extra reports; USB insertion/removal can trigger reporting.

## Battery and charger

The design uses a 1200 mAh 14500 Li-ion cell, 3.7 V nominal and 4.2 V fully charged.
The supplied manufacturer data identifies the cell as PYTES INR14500-120.

| Setting | Value |
| --- | --- |
| Charge voltage | 4.20 V |
| Maximum charge current | 240 mA, approximately 0.2C |
| Termination current | 10% of charge current, 24 mA |
| Startup USB input limit | 100 mA |
| Default USB source input limit | 500 mA |
| Source advertising at least 1.5 A | 1 A input limit |
| Battery discharge limit | 1 A |
| Main rail | BUCK2, 3.0 V |

Actual charge current depends on input capability, system load, thermal
regulation and constant-voltage taper. No battery NTC is fitted; battery
temperature is not measured and temperature-based charge protection is absent.
PMIC die and ambient sensor temperatures are not battery temperatures.

The manufacturer sheet specifies 240 mA charging at 0–15°C and standard 600 mA
charging at 25±2°C. Firmware does not enforce those temperature limits.
Its 24 mA termination setting is higher than the sheet's 12 mA value.

D6 uses the PMIC's built-in LED modes: green for charging, red for error, and
blue explicitly off. There is no separate fully-charged indication. D7 status
RGB is controlled by the MCU and remains off during normal operation.

## Battery percentage

Battery voltage is converted through the 21-point `battery_voltage_curve` in
`src/power.c`, with integer linear interpolation. The display range is
0% at 3300 mV through 100% at 4200 mV.

The intermediate points use generic rested-cell OCV data from
[Analog Devices, Table 1](https://www.analog.com/en/resources/design-notes/characterizing-a-lithiumion-li-cell-for-use-with-an-opencircuitvoltage-ocv-based-fuel-gauge.html).
The curve is not characterized for the fitted cell. Charging and load transients
can bias the estimate. Model-based fuel gauging is not enabled.

Readings outside 2500–4450 mV invalidate the percentage. This check is not
battery-presence detection: the PMIC may report voltage with no cell fitted.
Charging policy and critical-voltage protection are independent of the estimate.

## Critical voltage and recovery

On battery, voltage is checked on existing application wakes, normally before
the scheduled sample. There is no independent battery polling timer. Kernel RTC
bookkeeping does not itself run battery policy. With USB present, policy runs
every 30 seconds and diagnostic reports refresh voltage more frequently.

| Condition | Action |
| --- | --- |
| At or below 3200 mV on two valid consecutive checks, without USB | Pause sampling and recovery; attempt sensor sleep |
| At or above 3500 mV | Clear critical pause |
| USB detected | Clear critical pause and resume sampling |
| Invalid or failed voltage read | Clear pending confirmation count; retain an existing pause |

These thresholds are development values. Critical state reduces activity;
it does not disconnect the battery or replace cell protection.

Recoverable sensor errors permit two retries at least five seconds apart.
Recovery uses I2C bus recovery and sensor mode synchronization without clearing
calibration history. Unavailable devices are not repeatedly retried.
Commissioning recovery restarts its timer without another factory reset.

## Sleep, wake and watchdog

The MCU uses tickless System ON sleep with RAM retained. RTC1 runs from the
external 32.768 kHz crystal. The full 24-bit timer configuration permits long
deadlines, with kernel timer maintenance approximately every 256 seconds.
Application sleep is therefore not a guarantee of uninterrupted CPU idle.

PMIC GPIO0 drives IRQ on P0.30. Deferred callbacks clear VBUS and charger
events and wake the main loop. One-second USB polling is a degraded fallback
when IRQ setup or USB status reads fail.

PMIC GPIO1 drives the power-loss warning on P0.31. A live warning suppresses
new application I2C, sampling and UART work. It indicates imminent VSYS loss;
software handling is not guaranteed to finish before power disappears.
No emergency EEPROM write is attempted.

The watchdog timeout is 630 seconds. It runs during sleep and pauses on a
debugger halt. The main loop feeds it; background work cannot hide a stalled
application. During critical battery pause, a maintenance deadline bounds
application sleep to ten minutes.

System OFF is unused because it stops the RTC timebase needed for scheduled
sampling. I2C and SPI use runtime power management; UART is suspended without USB.

## Unused hardware

Unused MCU GPIOs are disconnected. Boot links are sampled once and then
disconnected. Neither link selects commissioning.

nPM1300 GPIO3/4 are fixed low without pulls. BUCK1, LSOUT1 and the epaper
LSOUT2 supply start disabled. BUCK2 remains enabled. After display activation,
LSOUT2 stays on; full rail-off display operation is deferred.

## Validation notes

UART communication, sensor self-test, conditioning, factory-reset verification
and the start of continuous commissioning have been observed on hardware.
A passing self-test establishes internal functionality, not CO₂ accuracy.

Self-test output decodes supply, SHT connection, memory and vendor diagnostic
flags. The sensor accepts 0x0000 or 0x0010 as an internal pass; 0x0010 also
indicates no attached SHT4x, which is unexpected on this board.

Remaining measurements include charge current and termination, battery-voltage
accuracy, whole-board sleep current, critical-voltage handling, controlled supply
loss and watchdog fault injection. The full commissioning outcome and CO₂
accuracy remain under evaluation.

References: [nPM1300 specification](../datasheets/nPM1300_PS_v1.3.pdf) ·
[Battery sheet 1](../datasheets/battery%20datasheet%201.avif) ·
[Battery sheet 2](../datasheets/battery%20datasheet%202.avif)
