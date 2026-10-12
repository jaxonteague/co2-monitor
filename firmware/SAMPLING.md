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
monitor_sampling_set_interval_ms(5U * 60U * 1000U);
/* Example future idle policy: ten minutes. */
monitor_sampling_set_interval_ms(10U * 60U * 1000U);
uint32_t current_ms = monitor_sampling_interval_ms();
```

The setter is atomic and returns 0 on success or -EINVAL outside 5000..600000 ms.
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
last good reading, flagged stale. USB insertion/removal wakes the MCU via the
nPM1300 interrupt. The MCU uses System ON low-power sleep and the external
32.768 kHz crystal for RTC deadlines, with occasional kernel timer maintenance
interrupts. Full board current still needs hardware measurement.

Recoverable measurement/sleep errors permit two recovery retries at least five
seconds apart, with I2C recovery and wake/sleep re-synchronization. No reset clears
sensor calibration state. Critical battery voltage pauses sampling and recovery
until USB is inserted or voltage recovers. See `POWER_AND_DIAGNOSTICS.md` for the
thresholds, watchdog behaviour and MCU idle sleep details.

## Calibration and hardware validation

The datasheet's single-shot accuracy conditions use a 10-second interval.
Sparse sampling increases elapsed time for measurement-count-based warm-up
and ASC state saving. First-use conditioning/burn-in and regular fresh-air
exposure should be planned; sleep does not replace those requirements. We have
not validated five-minute measurement accuracy or sleep current on hardware.

Reference: https://sensirion.com/resource/datasheet/STCC4
Sections 1.1, 2.2 and 3.4.6..3.4.9.
