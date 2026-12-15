# Sensor sampling

Normal operation takes a reading immediately after boot, then every five minutes.
The STCC4 supply remains on throughout.

## Single-shot sequence

1. Wake with payload 0x00 and wait 5 ms.
2. Acquire CO₂, temperature and humidity through the native Zephyr driver.
   Single-shot conversion takes approximately 500 ms.
3. Send sleep command 0x3650 and wait 1 ms.

Sleep retains compensation and automatic self-calibration (ASC) state.
The STCC4 reads its attached SHT41 during measurement; the MCU does not poll it
separately. A sensor mutex serializes acquisition and maintenance commands.

Measurement and sleep errors are tracked independently. A valid measurement
is retained even if the following sleep command fails. Failed measurements
retain the last good reading. UART and epaper share one stale-data rule:
missing data, a failed latest measurement, or age at least one sampling interval.

## Scheduling and recovery

`sampling_set_interval_ms()` accepts 5000–600000 ms. The interval is held in RAM
and returns to 300000 ms after an MCU reset. Changes are measured relative to
the last sample start and do not interrupt work already in progress.

The MCU waits on RTC deadlines and GPIO/UART events in System ON sleep.
The external 32.768 kHz crystal supplies LFCLK. Kernel timer maintenance can
wake the CPU between application deadlines.

Recoverable measurement or sleep failures permit two retries, at least five
seconds apart. Recovery attempts I2C bus recovery and sensor wake/sleep
synchronization. It preserves calibration history and avoids general-call
resets on the shared bus. Critical battery state pauses acquisition and recovery.

## Factory reset and commissioning

UART command `factory_reset` clears the STCC4's learned ASC/FRC history and
starts a 12-hour continuous run. The original factory calibration is retained.

The sequence is:

- Wake the sensor and send factory-reset command 0x3632.
- Wait 90 ms and verify a CRC-valid zero response.
- Run conditioning for 22 seconds plus 2 seconds settling.
- Start continuous measurement at 1 Hz.

A failed reset response prevents the continuous run. Reset, conditioning and
startup block the application thread for approximately 25 seconds. UART
reporting resumes afterward.

During the run, the sensor measures internally every second. MCU readout and
active display refresh remain at five-minute intervals. Manual sampling and
interval changes are rejected. Repeated factory-reset requests return busy.

At the first scheduled read after 12 hours, continuous mode stops and ordinary
single-shot/sleep operation resumes. Recovery or a conditioning interruption
restarts the full timer without another factory reset. Critical battery pauses
the run; recovery starts a fresh timer. An MCU reboot forgets the run request.

The native driver's devicetree mode remains single-shot. Continuous operation
uses explicit commands and CRC-checked raw readout because this SDK driver has
no runtime mode-switch API. Solder links have no commissioning role.

`run_complete=1` records the timed run ending. It does not establish measurement
accuracy or verify fresh-air exposure. The datasheet specifies fresh-air exposure
after initial operation. The reset response and start of a run have been observed
on hardware; the outcome of the latest complete 12-hour run is not recorded here.

## Button conditioning

A 10-second hold of S1 requests conditioning. The input uses an external
pull-up, low-power PORT/SENSE interrupts, 30 ms debounce and a one-shot hold
deadline. Release rearms the button. Short presses have no assigned action.

The 24-second execution/settling wait is nonblocking. Sensor acquisition pauses
while UART diagnostics continue. The display shows `CALIBRATING` for 30 seconds
from completion of its refresh, then returns to the normal view.

This action performs conditioning only. It does not apply a CO₂ reference,
clear ASC history or perform a factory reset. The display wording is a UI label.
Conditioning has been exercised on hardware.

## Accuracy and power limits

The datasheet's single-shot accuracy conditions use a 10-second interval.
Five-minute operation increases elapsed time for measurement-count-based
warm-up and ASC state saving. Five-minute accuracy and whole-board sleep current
remain uncharacterized.

Reference: [STCC4 datasheet](../datasheets/CD_DS_STCC4_D1.pdf), sections 1.1 and 3.4.
