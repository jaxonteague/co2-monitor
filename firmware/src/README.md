# Application structure

- `main.c`: starts the application and alternates processing with event-driven sleep.
- `app.c` / `app.h`: application coordinator, with separate functions for power
  warnings, USB changes, battery checks, due samples, UART reports and sleep deadlines.
- `monitor.h`: shared readings with explicit validity flags and module APIs.
- `sensors.c`: native STCC4 readout, including temperature/humidity from SHT41.
- `epaper.c`: manually activated SSD1681/CFB display, procedural frame and live values.
  `epaper_layout.h` holds editable coordinates and full-refresh timing.
  `epaper_font.c` stores the generated fixed-size CO2 digit font in flash.
  See `../EPAPER.md` for graphics design and initial hardware bring-up.
- `power.c`: PMIC USB detection, battery voltage, rough percentage, charger status
  and battery-read error/failure bookkeeping.
- `diagnostics.c`: USB-gated UART reports, reset/configuration summary, decoded
  charger status/faults and interrupt-buffered commands.
- `sampling.c`: runtime-adjustable five-minute sensor sampling interval, measurement
  attempts, last-good readings and bounded recovery bookkeeping.
- `battery_policy.c`: voltage warning, confirmed critical pause and recovery hysteresis.
- `watchdog.c`: 10.5-minute hardware watchdog, fed only from the main loop.
- `events.c`: semaphore wake-up for PMIC and UART events or RTC deadlines.
- `board_io.c`: disconnects unused MCU GPIOs, reads Link 1/2 once at boot and
  disconnects them afterwards. Also contains dormant user-button and debug test
  point templates, plus D7 RGB control. The button uses its external pull-up;
  button and test point remain disconnected until explicitly enabled.
  Startup sets red P0.05, green P0.04,
  and blue P0.03 inactive. Future code can call `status_rgb_set(red, green, blue)`
  with boolean channels (all false turns it off); check the returned error.
  No blinking, PWM, automatic status policy, or BLE integration is enabled.

All application code is C. No BLE implementation or configuration is included.
A future communication module can consume `monitor_reading` without coupling
the sensor driver to a radio stack.

Unsupported/unimplemented functions return `-ENOTSUP`. Hardware failures return
their driver error. A candidate reading is cleared before each fetch and marked
valid after all channels succeed. The main loop retains the previous good reading
if a fetch fails and diagnostics mark it stale; sleep failures are tracked separately.

The loop uses five-minute measurement and five-second diagnostic deadlines,
with PMIC interrupt-based USB detection. Blocking STCC4 conversions and I2C/UART transfers can add timing
jitter. UART RX interrupts buffer input during conversions while USB is connected;
UART is suspended without USB and I2C uses runtime power management.
Bounded sensor retries run at five-second spacing after recoverable errors.
Without USB, battery voltage and policy update on existing application wakes,
without a separate battery timer. Critical state pauses sampling and checks
recovery on PMIC events or the ten-minute watchdog wake. USB policy checks
run every 30 seconds. Display calls are
deferred. Later work can move these tasks onto separate work queues if necessary.
See `../SAMPLING.md` for sleep sequencing and the adaptive sampling API.
