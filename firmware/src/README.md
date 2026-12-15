# Application structure

The application has one coordinator thread. Interrupts and deferred callbacks
notify it through an event semaphore. Each module owns its API, configuration
constants and state types; `monitor.h` contains only the shared sensor reading.

| Module | Responsibility |
| --- | --- |
| `main.c` | Application initialization and process/wait loop |
| `app.c` / `app.h` | Power events, sampling, maintenance commands, display requests and deadlines |
| `sensors.c` / `sensors.h` | STCC4/SHT41 acquisition, sleep, self-test, conditioning and commissioning |
| `sampling.c` / `sampling.h` | Runtime interval, last-good readings, freshness and bounded recovery |
| `power.c` / `power.h` | PMIC configuration, USB/battery readings, percentage estimate and critical pause |
| `diagnostics.c` / `diagnostics.h` | USB-gated UART reports, command parser and reset information |
| `epaper.c` / `epaper.h` | Panel initialization, rendering and refresh handling |
| `epaper_layout.h` | Screen coordinates, font dimensions and CO₂ thresholds |
| `epaper_font.c` | Generated flash-resident glyphs |
| `board_io.c` / `board_io.h` | Boot links, unused pins, button, status RGB and debug test point |
| `watchdog.c` / `watchdog.h` | Hardware watchdog setup and main-loop feed |
| `events.c` / `events.h` | Semaphore notification and deadline waits |

Sensor operations are serialized. Ordinary conversions block for approximately
500 ms; button conditioning uses deadlines so the main loop remains responsive.
UART factory reset performs its initial reset/conditioning/startup sequence
synchronously before returning to normal event processing.

Failed samples retain the last valid reading. UART and epaper share
`sampling_reading_stale()`, avoiding separate age/error rules. Battery policy
and UART reporting share one measurement snapshot per application iteration.

Normal deadlines are five minutes for sampling and five seconds for USB
diagnostics. Without USB, battery checks occur on existing application wakes.
There is no independent battery timer. Critical battery state pauses sensing
and retains a watchdog maintenance deadline.

D7 status RGB and TP3 debug output have dormant APIs. RGB starts off; TP3 remains
disconnected until enabled. BLE and EEPROM storage are not implemented.

[Sampling](../SAMPLING.md) · [Power and diagnostics](../POWER_AND_DIAGNOSTICS.md) ·
[Epaper](../EPAPER.md)
