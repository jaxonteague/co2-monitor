/**
 * @file watchdog.c
 * @brief Configure and feed the hardware watchdog while allowing normal timed sleep and debugger
 * halts.
 */

#include "monitor.h"

#include <errno.h>
#include <zephyr/device.h>
#include <zephyr/drivers/watchdog.h>

static const struct device *const watchdog = DEVICE_DT_GET(DT_NODELABEL(wdt0));
static int channel = -1;
static bool started;

/**
 * @brief Install and start the hardware watchdog, running through sleep and pausing on debugger
 * halt.
 *
 * @return 0 on successful setup, or a negative device or watchdog-driver error.
 */
int monitor_watchdog_init(void)
{
    if (!device_is_ready(watchdog)) { return -ENODEV; }
    const struct wdt_timeout_cfg timeout = {
        .window = {.min = 0, .max = MONITOR_WATCHDOG_TIMEOUT_MS},
        .flags = WDT_FLAG_RESET_SOC,
    };
    channel = wdt_install_timeout(watchdog, &timeout);
    if (channel < 0) { return channel; }
    /* Run in CPU idle sleep; pause only while the debugger halts the CPU. */
    int ret = wdt_setup(watchdog, WDT_OPT_PAUSE_HALTED_BY_DBG);
    started = ret == 0;
    return ret;
}

/**
 * @brief Feed the configured watchdog from the main loop so other threads cannot hide a
 * main-loop stall.
 *
 * @return 0 on success, or a negative error if setup failed or feeding fails.
 */
int monitor_watchdog_feed(void)
{
    if (!started) { return -ENODEV; }
    return wdt_feed(watchdog, channel);
}
