#include "monitor.h"

#include <errno.h>
#include <zephyr/device.h>
#include <zephyr/drivers/watchdog.h>

static const struct device *const watchdog = DEVICE_DT_GET(DT_NODELABEL(wdt0));
static int channel = -1;
static bool started;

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

int monitor_watchdog_feed(void)
{
    if (!started) { return -ENODEV; }
    return wdt_feed(watchdog, channel);
}
