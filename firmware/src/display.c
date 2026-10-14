/**
 * @file display.c
 * @brief Reserve the display interface and readiness check for deferred e-paper implementation.
 */

#include "monitor.h"

#include <errno.h>
#include <zephyr/device.h>

/**
 * @brief Check display readiness if the deferred display driver is enabled.
 *
 * @return 0 if the display is ready, -ENODEV if not ready, or -ENOTSUP while display support is
 * disabled.
 */
int monitor_display_init(void)
{
#if defined(CONFIG_DISPLAY) && DT_NODE_HAS_STATUS(DT_NODELABEL(epaper), okay)
    const struct device *display = DEVICE_DT_GET(DT_NODELABEL(epaper));
    return device_is_ready(display) ? 0 : -ENODEV;
#else
    return -ENOTSUP;
#endif
}

/**
 * @brief Validate display inputs and reserve the future drawing/refresh interface.
 *
 * @param reading Last valid sensor reading to report or display.
 * @param battery Latest battery and USB measurement snapshot.
 *
 * @return -EINVAL for null inputs, otherwise -ENOTSUP until display drawing is implemented.
 */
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
