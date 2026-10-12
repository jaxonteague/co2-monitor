#include "monitor.h"

#include <errno.h>
#include <zephyr/device.h>

int monitor_display_init(void)
{
#if defined(CONFIG_DISPLAY) && DT_NODE_HAS_STATUS(DT_NODELABEL(epaper), okay)
    const struct device *display = DEVICE_DT_GET(DT_NODELABEL(epaper));
    return device_is_ready(display) ? 0 : -ENODEV;
#else
    return -ENOTSUP;
#endif
}

int monitor_display_update(const struct monitor_reading *reading,
                           const struct battery_status *battery)
{
    if (reading == NULL || battery == NULL) {
        return -EINVAL;
    }
    /* TODO: allocate/init the character framebuffer, format readings,
     * draw battery bars and send a full refresh. Decide refresh cadence
     * separately from sampling; don't refresh e-ink every measurement.
     * Validate panel OTP settings before adding partial refresh.
     */
    return -ENOTSUP;
}
