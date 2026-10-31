# Application structure

- `main.c`: starts the application and alternates processing with event-driven sleep.
- `app.c` / `app.h`: application coordinator, with separate functions for power
  warnings, USB changes, battery checks, due samples, UART reports and sleep deadlines.
- `monitor.h`: shared sensor reading only. Each module declares its own API,
  settings and state types in its matching header (`sensors.h`, `power.h`,
  `sampling.h`, `diagnostics.h`, `epaper.h`, `board_io.h`, `events.h`, `watchdog.h`).
- `sensors.c` / `sensors.h`: STCC4/SHT41 readout and UART factory-reset/commissioning.
  `sensor_init()` establishes the boot state; `sensor_sleep()` explicitly stops
  continuous operation and sleeps for critical battery/power recovery handling.
  `factory_reset` verifies the sensor reset, conditions it and starts the 12-hour
  run. Boot links have no commissioning role and a reboot never erases calibration.
- `epaper.c`: manually activated SSD1681/CFB display, procedural frame and live values.
  `epaper_layout.h` holds editable coordinates and full-refresh timing.
  `epaper_font.c` stores the generated fixed-size CO2 digit font in flash.
  See `../EPAPER.md` for graphics design and initial hardware bring-up.
- `power.c`: PMIC USB detection, battery voltage, rough percentage, charger status
  and confirmed critical-voltage sampling pause/recovery.
- `diagnostics.c`: USB-gated UART reports, reset/configuration summary, decoded
  charger status/faults, decoded STCC4 `selftest`, and interrupt-buffered commands.
- `sampling.c`: runtime-adjustable five-minute sensor sampling interval, measurement
  attempts, last-good readings and bounded recovery bookkeeping.
- `watchdog.c`: 10.5-minute hardware watchdog, fed only from the main loop.
- `events.c`: semaphore wake-up for PMIC and UART events or RTC deadlines.
- `board_io.c`: disconnects unused MCU GPIOs, reads Link 1/2 once at boot and
  disconnects them afterwards. Also handles debounced 10-second user-button
  holds for conditioning, plus dormant debug test-point and D7 RGB controls.
  The button uses its external pull-up and low-power PORT/SENSE wake; the test
  point remains disconnected until explicitly enabled.
  Startup sets red P0.05, green P0.04,
  and blue P0.03 inactive. Future code can call `status_rgb_set(red, green, blue)`
  with boolean channels (all false turns it off); check the returned error.
  No blinking, PWM, automatic status policy, or BLE integration is enabled.

All application code is C. No BLE implementation or configuration is included.
A future communication module can consume `monitor_reading` without coupling
the sensor driver to a radio stack.

Hardware failures return their driver error. The single hardware build requires
the STCC4 and nPM1300 drivers; there is no sensorless fallback build.
A candidate reading is cleared before each fetch and marked
valid after all channels succeed. The main loop retains the previous good reading
if a fetch fails; sleep failures are tracked separately. Both UART and epaper
use `sampling_reading_stale()`: missing data, the latest measurement failing,
or a reading age at least one sampling interval marks data stale. No extra
wake or panel refresh is added merely to change a stale label.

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

Within each application iteration, battery policy and UART reporting share one
PMIC measurement snapshot. A failed attempt is reused too and is retried on the
next normal wake. Live VBUS checks before UART lines remain independent.

Button conditioning uses a nonblocking sensor command plus execution/settling
and notice deadlines; UART reporting continues while the CALIBRATING screen is
shown. See `../SAMPLING.md` for behaviour and hardware checks.
