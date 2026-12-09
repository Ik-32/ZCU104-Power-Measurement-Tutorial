/* Tutorial example. BOARD NOT TESTED.
 * Build this main with Source/Common/power_monitor.c/.h and
 * Source/YOLO/Current_K2/power_benchmark.c/.h.
 */
#include "power_benchmark.h"
#include "xstatus.h"
#include "xtime_l.h"
#include <stdint.h>
#include <stdio.h>

static volatile uint32_t demo_state = 1U;

static int run_workload(void)
{
    XTime start, now;
    XTime_GetTime(&start);
    unsigned iteration = 0;

    /* Replace this workload with the timed application body. */
    do {
        demo_state = demo_state * 1664525U + 1013904223U;
        YP_CHUNK(iteration, "ARM_CPU");
        ++iteration;
        XTime_GetTime(&now);
    } while (now - start < (XTime)COUNTS_PER_SECOND);
    return XST_SUCCESS;
}

int main(void)
{
    const char *scope = "PORTING_DEMO";
    const char *mode = "CPU_ONLY";

    if (yp_init() != 0) return XST_FAILURE;
    yp_rest(0, POWER_COOLDOWN_MS, "COOLDOWN", scope);
    YpResult idle = yp_rest(1, POWER_IDLE_DURATION_MS, "IDLE", scope);

    yp_begin(2, mode, scope);
    int status = run_workload();
    YpResult active = yp_end(status == XST_SUCCESS);

    yp_report(1, 0, 0, 0.0, mode);
    yp_report(1, 0, 1, 0.0, mode);
    yp_report(1, 0, 2, idle.valid ? idle.watts : 0.0, mode);

    if (!active.complete) return XST_FAILURE;
    if (YOLO_POWER_SAMPLING_ENABLE && (!idle.valid || !active.valid)) {
        puts("Power windows incomplete");
        return XST_FAILURE;
    }
    return XST_SUCCESS;
}
