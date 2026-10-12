#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

int main(void)
{
    printk("CO2 monitor: BMD-300 bring-up\n");
    while (1) {
        printk("Alive: %lld ms\n", (long long)k_uptime_get());
        k_sleep(K_SECONDS(5));
    }
    return 0;
}
