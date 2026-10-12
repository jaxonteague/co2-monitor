# Application structure

- `main.c`: initializes modules and runs the sampling loop.
- `monitor.h`: shared readings with explicit validity flags and module APIs.
- `sensors.c`: native STCC4 readout, including temperature/humidity from SHT41.
- `display.c`: display readiness check and placeholder for screen layout/refresh.
- `power.c`: PMIC USB detection, battery voltage, rough percentage and charger status.
- `diagnostics.c`: periodic UART reports gated by USB power presence.
- `sampling.c`: runtime-adjustable five-minute sensor sampling interval.
- `rgb.c`: unused D7 RGB control template. Startup sets red P0.05, green P0.04,
  and blue P0.03 inactive. Q4/Q3/Q2 make these active-high signals despite the
  LED's common anode. Future code can call `monitor_rgb_set(red, green, blue)`
  with boolean channels (all false turns it off); check the returned error.
  No blinking, PWM, automatic status policy, or BLE integration is enabled.

All application code is C. No BLE implementation or configuration is included.
A future communication module can consume `monitor_reading` without coupling
the sensor driver to a radio stack.

Unsupported/unimplemented functions return `-ENOTSUP`. Hardware failures return
their driver error. Readings are cleared before an attempted fetch and only
marked valid after all channels have been read successfully.

The loop uses five-minute measurement and five-second diagnostic deadlines and polls USB about
once per second. Blocking STCC4 conversions and I2C/UART transfers can add timing
jitter. Later work can move these tasks onto separate work queues if necessary.
See `../SAMPLING.md` for sleep sequencing and the adaptive sampling API.
