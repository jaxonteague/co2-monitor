# STCC4 low-power sampling

Default sampling is once every five minutes (300000 ms), with an immediate
first reading after boot. The prior implementation sampled every five seconds
in single-shot mode but left the device idle between samples.

The application now wakes STCC4 using byte 0x00, waits 5 ms, uses the native
Zephyr driver for its ~500 ms single-shot measurement and readout, then sends
sleep command 0x3650 and waits 1 ms. Sleep is attempted after failed reads too;
measurement and sleep errors are reported separately. Valid acquired data is retained
even if its subsequent sleep command fails. A mutex serializes these operations.
Only this module should access the STCC4 device, since the SDK driver does not
know about the application's sleep sequencing.

Sleep preserves compensation and automatic self-calibration (ASC) state. The
sensor supply remains on. SHT41 is accessed by STCC4 during measurement, not
polled separately by the MCU. The datasheet quotes typical STCC4 idle current
of 55 uA and sleep current of 1 uA; those are sensor figures, not whole-board
power consumption, and must be measured on this PCB.

## Future adaptive sampling

```c
/* Default active policy: five minutes. */
sampling_set_interval_ms(5U * 60U * 1000U);
/* Example future idle policy: ten minutes. */
sampling_set_interval_ms(10U * 60U * 1000U);
uint32_t current_ms = sampling_interval_ms();
```

The setter returns 0 on success, -EINVAL outside 5000..600000 ms, or -EBUSY
during commissioning. Call it from the application thread.
Rejected values leave the previous interval intact. This follows Sensirion's
recommended 5..600 s single-shot interval for ASC. Longer idle periods need
a deliberate calibration/conditioning policy before widening the range.

Changes notify the sleeping main loop and are evaluated when it next runs,
after any blocking work, relative
to the last sample's start. Shortening an interval already exceeded triggers
the next sample promptly; extending it delays the next sample. A change does
not interrupt a measurement already in progress. The value resets to five
minutes after reboot; no idle-detection policy or persistence is implemented.

UART diagnostics remain every five seconds on USB, reusing the latest reading
and displaying `interval_ms`, `next_ms`, and `age_ms`. Automatic diagnostics never
trigger extra STCC4 samples; the `sample` UART command explicitly requests one
and starts a new interval, with a five-second minimum. Failed reads retain the
last good reading, flagged stale. UART and epaper use the same freshness check
in `sampling_reading_stale()`: invalid data, the latest measurement failing, or
reading age >= the sampling interval. A sleep-command failure alone does not
invalidate a successfully acquired reading. USB insertion/removal wakes the MCU via the
nPM1300 interrupt. The MCU uses System ON low-power sleep and the external
32.768 kHz crystal for RTC deadlines, with occasional kernel timer maintenance
interrupts. Full board current still needs hardware measurement.

Recoverable measurement/sleep errors permit two recovery retries at least five
seconds apart, with I2C recovery and wake/sleep re-synchronization. No reset clears
sensor calibration state. Critical battery voltage pauses sampling and recovery
until USB is inserted or voltage recovers. See `POWER_AND_DIAGNOSTICS.md` for the
thresholds, watchdog behaviour and MCU idle sleep details.

## Calibration and hardware validation

### UART factory reset and first-use commissioning

Connect USB UART and send `factory_reset`. JP4 no longer selects commissioning;
both solder links are still read once for diagnostics and then disconnected.
Normal single-shot operation is always selected at MCU boot.

The command wakes the STCC4, sends its dedicated factory-reset command 0x3632,
waits 90 ms and checks the response word and CRC. Only a CRC-valid zero response
permits commissioning to start. This clears learned ASC/FRC history while retaining
the original factory calibration. No general-call reset is sent on the shared bus.
It then runs conditioning (22 seconds execution plus two seconds settling),
followed by **12 uninterrupted hours of continuous 1 Hz
measurement inside the STCC4**. The MCU reads the latest result every five
minutes and sleeps between application events. The display, once activated
using `display`, refreshes at most once every five minutes. USB diagnostics
continue every five seconds without taking extra sensor readings, after an initial
approximately 25-second pause while reset/conditioning/startup completes.

`[factory_reset]` reports reset verification and the command return code.
`[commissioning]` reports the UART request, active/run_complete, elapsed/remaining
seconds, restart count and the last mode/read error. `run_complete=1` means
the timed run ended, not that accuracy or fresh-air exposure was verified.
Sensirion requires fresh-air exposure at approximately 400 ppm afterward;
use sheltered outdoor air away from breath/exhaust and avoid condensation.
No forced recalibration to an assumed CO2 concentration is performed.

At the first scheduled read after 12 hours, firmware stops continuous mode,
waits 1.2 seconds, and returns to normal single-shot/sleep operation. No extra
one-second MCU wake timer is needed. The native driver's devicetree mode stays
single-shot; commissioning uses explicit continuous commands and CRC-checked
raw readout because this SDK driver has no runtime mode-switch API.

While active, `sample` and interval changes are rejected, preserving the
five-minute readout/display cadence. A sensor recovery restarts the full run
conservatively. Critical battery pauses it; resumed operation starts a fresh
12-hour timer. Supply-warning recovery also invalidates the previous timer.
Factory-reset requests during conditioning or an active run return busy; a critical
battery rejects the request too. Recovery and critical-battery resume restart the
timer without issuing another factory reset.
Use USB for commissioning. No request/completion flag is saved in MCU flash:
an MCU reset cancels the run and boots into ordinary sampling without issuing
a factory reset. Starting another run requires the explicit UART command again.
After normal completion no reboot or link change is needed; ASC state is retained
in the sensor.

Build validation cannot verify the 12-hour physical sensor run or accuracy;
these require a hardware commissioning test and fresh-air exposure.

The datasheet's single-shot accuracy conditions use a 10-second interval.
Sparse sampling increases elapsed time for measurement-count-based warm-up
and ASC state saving. First-use conditioning/burn-in and regular fresh-air
exposure should be planned; sleep does not replace those requirements. We have
not validated five-minute measurement accuracy or sleep current on hardware.

Reference: https://sensirion.com/resource/datasheet/STCC4
Sections 1.1, 2.2 and 3.4.6..3.4.9.

## User-button conditioning

Hold S1 (P0.22) continuously for 10 seconds to request one conditioning cycle.
The button uses its external PCB pull-up, both-edge low-power PORT/SENSE wake,
30 ms software debounce, and a one-shot hold deadline. Short presses do nothing;
release and press again to rearm. No periodic button polling or RGB indication
is enabled. Requests during a cycle/notice are ignored, and critically low
battery rejects a new cycle.

The STCC4 conditioning command executes for 22 seconds, followed by two seconds
of settling. The firmware releases I2C and continues the event-driven main loop
and USB diagnostics during this wait. Normal sensor acquisition/recovery is
paused. When conditioning finishes it takes a fresh reading and resumes the
previous operating policy. If an unfinished UART commissioning run was interrupted,
its 12-hour continuous timer restarts. No factory reset or forced calibration
command is sent; ASC history is preserved.

A successful request also powers/initializes the display if necessary and shows
centered `CALIBRATING` using the existing footer font. The notice stays for 30
seconds from completion of its physical refresh, then the normal screen is
restored. These two explicit user-action refreshes bypass the automatic five-
minute cadence; normal display operation resumes afterward. Full-refresh flashes
are expected. UART `[conditioning]` reports active/cycles/rc/button_init_rc.

Conditioning improves settling after inactivity. It does not establish a known
CO2 concentration, guarantee a 400 ppm fresh-air result, or replace the first-use
12-hour run. `CALIBRATING` is the requested UI label, not a claim of completed
reference calibration. A persistent outdoor offset needs further diagnosis.

Hardware checks: a short press and a 9-second hold must do nothing; a 10-second
hold must trigger once even if held longer. Verify the notice remains about 30
seconds and is replaced by fresh data, UART reports continue during the wait,
and button wake works on battery without USB. Build checks cannot verify these
physical timings or sensor accuracy.
