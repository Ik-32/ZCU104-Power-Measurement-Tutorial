/* Tutorial example. BOARD NOT TESTED.
 * Build with the power_monitor.c/.h in Source/Common.
 */
#include "power_monitor.h"
#include "sleep.h"
#include <stdio.h>

int main(void)
{
    power_config_t config;
    power_sample_t sample;

    if (power_monitor_init() != XST_SUCCESS ||
        power_monitor_check_id() != XST_SUCCESS ||
        power_monitor_config(&config) != XST_SUCCESS) {
        puts("INA226 setup failed");
        return XST_FAILURE;
    }

    printf("INA226 CONFIG 0x%04x mode=%u update=%lu us\n",
           (unsigned)config.raw, (unsigned)config.mode,
           (unsigned long)config.period_us);
    if (config.mode != 7U) {
        puts("Require continuous bus+shunt conversion");
        return XST_FAILURE;
    }

    for (;;) {
        if (power_monitor_read(&sample) == XST_SUCCESS) {
            printf("VBUS=%.3f V CURRENT=%.6f A POWER=%.6f W\n",
                   sample.bus_uv / 1e6, sample.current_ua / 1e6,
                   sample.power_pw / 1e12);
        } else {
            puts("INA226 read failed");
        }
        sleep(1);
    }
}
