#include <stdio.h>
#include "memcopy_workload.h"
#include "power_benchmark.h"

int main(void)
{
    int failed = workload_init() || single_benchmark();
#if APP_MODE == APP_MODE_POWER_BENCHMARK
    if (!failed)
        failed = power_benchmark();
    else
        puts("POWER BENCHMARK RESULT: INVALID (baseline failed)");
#elif APP_MODE != APP_MODE_SINGLE_BENCHMARK
#error "Unknown APP_MODE"
#endif
    printf("APPLICATION RESULT: %s\r\n", failed ? "FAIL" : "PASS");
    return failed;
}
