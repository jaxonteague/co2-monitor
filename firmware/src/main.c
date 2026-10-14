/**
 * @file main.c
 * @brief Start the application and alternate scheduled work with event-driven sleep.
 */
#include "app.h"

/**
 * @brief Initialize the application and run its processing/wait loop.
 * @return Does not return during normal operation.
 */
int main(void)
{
    app_init();
    while (1) {
        app_process();
        app_wait();
    }
    return 0;
}
