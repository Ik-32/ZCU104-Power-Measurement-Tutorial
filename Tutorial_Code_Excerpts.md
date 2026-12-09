# 튜토리얼 v1.0에서 이동한 코드 블록

아래는 기존 문서에서 제거된 모든 소스/설정/명령 블록이다. 원본 전체 파일은 README의 목록을 사용한다. 일부는 설명을 위한 발췌로 직접 컴파일하지 않는다.

## BSP 매크로 예시

```c
#define XPAR_PSU_I2C_1_DEVICE_ID 0
#define XPAR_PSU_I2C_1_BASEADDR 0xFF030000
#define XPAR_XIICPS_NUM_INSTANCES 1
#define XPAR_XIICPS_0_DEVICE_ID XPAR_PSU_I2C_1_DEVICE_ID
```

## 단독 센서 main

```c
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
```

## INA226 드라이버 상수

```c
#define POWER_I2C_DEVICE_ID  XPAR_PSU_I2C_1_DEVICE_ID
#define POWER_I2C_SCLK_HZ    100000U
#define TCA9548A_ADDR         0x74U
#define TCA9548A_CH3          0x08U
#define INA226_ADDR           0x40U
#define INA226_REG_SHUNT      0x01U
#define INA226_REG_BUS        0x02U
```

## INA226 측정 함수 발췌

```c
int power_monitor_read(power_sample_t *s)
{
    u16 shunt;
    if (!s || ina226_read_u16(INA226_REG_BUS, &s->bus_raw) != XST_SUCCESS ||
        ina226_read_u16(INA226_REG_SHUNT, &shunt) != XST_SUCCESS)
        return XST_FAILURE;
    s->shunt_raw = (s16)shunt;
    s->bus_uv = (u32)s->bus_raw * 1250U;
    s->current_ua = (s32)s->shunt_raw * 500;
    s->power_pw = (s64)s->bus_uv * s->current_ua;
    return XST_SUCCESS;
}
```

## Memcopy HLS Tcl

```tcl
set src [file dirname [file normalize [info script]]]
open_project [file join $src build_zcu104]
set_top memcopy_accel
add_files [file join $src memcopy_accel.cpp]
add_files -tb [file join $src memcopy_accel_test.cpp]
add_files -tb [file join $src memcopy_accel_tb_data.h]
open_solution solution1 -flow_target vivado
set_part {xczu7ev-ffvc1156-2-e}
create_clock -period 10 -name default
config_interface -m_axi_addr64=true
```

## Memcopy HLS 전체 코드

```cpp
#include <stdint.h>

#define BURST_LEN 32  // number of 32-bit words per burst

void memcopy_accel(
    uint32_t* src,   // AXI4 Master port for source DDR
    uint32_t* dst,   // AXI4 Master port for destination DDR
    uint32_t len     // Number of bytes to copy
) {
#pragma HLS INTERFACE m_axi     port=src offset=slave bundle=AXI_SRC depth=1024
#pragma HLS INTERFACE m_axi     port=dst offset=slave bundle=AXI_DST depth=1024
#pragma HLS INTERFACE s_axilite port=src       bundle=CTRL_BUS
#pragma HLS INTERFACE s_axilite port=dst       bundle=CTRL_BUS
#pragma HLS INTERFACE s_axilite port=len       bundle=CTRL_BUS
#pragma HLS INTERFACE s_axilite port=return    bundle=CTRL_BUS

    uint32_t num_words = len >> 2;  // divide by 4
    uint32_t buffer[BURST_LEN];
#pragma HLS ARRAY_PARTITION variable=buffer complete dim=1

copy_loop:
    for (uint32_t i = 0; i < num_words; i += BURST_LEN) {
#pragma HLS LOOP_TRIPCOUNT min=1 max=1024
#pragma HLS PIPELINE II=1

        //uint32_t chunk = (i + BURST_LEN <= num_words) ? BURST_LEN : (num_words - i);
        //remove the conditional (branch) replacing the line above
        //***Branchless Equivalent (HLS-safe)
        uint32_t diff = num_words - i;
        uint32_t mask = (diff >= BURST_LEN); // 1 if full burst, 0 otherwise
        mask = -mask; // 0xFFFFFFFF if true, 0x0 if false
        uint32_t chunk = (mask & BURST_LEN) | (~mask & diff);
       //****Branchless Equivalent (HLS-safe) end


    read_loop:
        for (uint32_t j = 0; j < BURST_LEN; j++) {
#pragma HLS UNROLL
            bool valid = (j < chunk);
            buffer[j] = valid ? src[i + j] : 0U;
        }

    write_loop:
        for (uint32_t j = 0; j < BURST_LEN; j++) {
#pragma HLS UNROLL
            bool valid = (j < chunk);
            if (valid) dst[i + j] = buffer[j];
        }
    }
}
```

## Memcopy Testbench

```cpp
#include <stdio.h>
#include "memcopy_accel_tb_data.h"

void memcopy_accel(uint32_t* src, uint32_t* dst, uint32_t len);

int main() {
    const unsigned SIZE = 1024;  // Matches m_axi co-simulation depth
    uint32_t src[SIZE], dst[SIZE];
    const unsigned lengths[] = {0, 1, 31, 32, 33, 64, 1023, 1024};
    for (unsigned k = 0; k < sizeof(lengths) / sizeof(lengths[0]); ++k) {
        const unsigned words = lengths[k];
        for (unsigned i = 0; i < SIZE; ++i) {
            src[i] = i + 1;
            dst[i] = 0xdeadbeefU;
        }
        memcopy_accel(src, dst, words * sizeof(src[0]));
        for (unsigned i = 0; i < SIZE; ++i) {
            if (dst[i] != (i < words ? src[i] : 0xdeadbeefU)) {
                fprintf(stderr, "Mismatch: words=%u index=%u\n", words, i);
                return 1;
            }
        }
    }
    puts("Test passed!");
    return 0;
}
```

## Memcopy Testbench header

```cpp
#pragma once
#include <stdint.h>

// Optional external test data file (if needed later)
// For now, it's empty. You can define static arrays here for complex tests.
```

## Memcopy Bare-metal header

```c
#ifndef MEMCOPY_ACCEL_H_
#define MEMCOPY_ACCEL_H_
#include "xil_types.h"

void memcopy_accel_init(UINTPTR baseaddr);
void memcopy_accel_configure(UINTPTR src, UINTPTR dst, u32 len);
void memcopy_accel_start(void);
void memcopy_accel_interrupt_enable(void);
void memcopy_accel_interrupt_disable(void);
u32 memcopy_accel_interrupt_clear(void);
#endif
```

## Memcopy Bare-metal driver

```c
#include "memcopy_accel.h"
#include "xil_io.h"
#include "xmemcopy_accel_hw.h"  /* Generated from the exported CTRL_BUS interface. */

#if XMEMCOPY_ACCEL_CTRL_BUS_BITS_SRC_DATA != 64 || XMEMCOPY_ACCEL_CTRL_BUS_BITS_DST_DATA != 64
#error "Check the exported SRC/DST register widths and CTRL_BUS macro names."
#endif

static UINTPTR base_addr;

void memcopy_accel_init(UINTPTR baseaddr)
{
    base_addr = baseaddr;
}

void memcopy_accel_configure(UINTPTR src, UINTPTR dst, u32 len)
{
    Xil_Out32(base_addr + XMEMCOPY_ACCEL_CTRL_BUS_ADDR_SRC_DATA, (u32)src);
    Xil_Out32(base_addr + XMEMCOPY_ACCEL_CTRL_BUS_ADDR_SRC_DATA + 4, (u32)((u64)src >> 32));
    Xil_Out32(base_addr + XMEMCOPY_ACCEL_CTRL_BUS_ADDR_DST_DATA, (u32)dst);
    Xil_Out32(base_addr + XMEMCOPY_ACCEL_CTRL_BUS_ADDR_DST_DATA + 4, (u32)((u64)dst >> 32));
    Xil_Out32(base_addr + XMEMCOPY_ACCEL_CTRL_BUS_ADDR_LEN_DATA, len);
}

void memcopy_accel_start(void)
{
    Xil_Out32(base_addr + XMEMCOPY_ACCEL_CTRL_BUS_ADDR_AP_CTRL, 1U);
}

void memcopy_accel_interrupt_enable(void)
{
    Xil_Out32(base_addr + XMEMCOPY_ACCEL_CTRL_BUS_ADDR_IER, 1U);  /* ap_done */
    Xil_Out32(base_addr + XMEMCOPY_ACCEL_CTRL_BUS_ADDR_GIE, 1U);
}

void memcopy_accel_interrupt_disable(void)
{
    Xil_Out32(base_addr + XMEMCOPY_ACCEL_CTRL_BUS_ADDR_GIE, 0U);
    Xil_Out32(base_addr + XMEMCOPY_ACCEL_CTRL_BUS_ADDR_IER, 0U);
}

u32 memcopy_accel_interrupt_clear(void)
{
    UINTPTR isr = base_addr + XMEMCOPY_ACCEL_CTRL_BUS_ADDR_ISR;
    u32 pending = Xil_In32(isr) & 3U;
    if (pending) {
        Xil_Out32(isr, pending);  /* Toggle only bits that were set. */
        (void)Xil_In32(isr);
    }
    return pending;
}
```

## Memcopy main 1/3

```c
#include <stdio.h>
#include <stdint.h>
#include "xparameters.h"
#include "xil_cache.h"
#include "xil_exception.h"
#include "xscugic.h"
#include "xtime_l.h"
#include "memcopy_accel.h"

#if defined(XPAR_MEMCOPY_ACCEL_0_S_AXI_CTRL_BUS_BASEADDR)
#define MEMCOPY_BASE XPAR_MEMCOPY_ACCEL_0_S_AXI_CTRL_BUS_BASEADDR
#elif defined(XPAR_MEMCOPY_ACCEL_0_BASEADDR)
#define MEMCOPY_BASE XPAR_MEMCOPY_ACCEL_0_BASEADDR
#else
#error "Select the memcopy CTRL_BUS base from the ZCU104 BSP."
#endif

#define INTC_DEVICE_ID XPAR_SCUGIC_SINGLE_DEVICE_ID
#define MEMCOPY_ACCEL_INTR_ID XPAR_FABRIC_MEMCOPY_ACCEL_0_INTERRUPT_INTR

enum { NUM_WORDS = 8192, BYTE_LEN = NUM_WORDS * sizeof(uint32_t) };
static uint32_t src_buf[NUM_WORDS] __attribute__((aligned(64)));
static uint32_t dst_buf[NUM_WORDS] __attribute__((aligned(64)));
static uint32_t dst_buf_cpu[NUM_WORDS] __attribute__((aligned(64)));
static XScuGic Intc;
static volatile int memcopy_done;
static volatile XTime completion_tick;

static void cpu_memcopy(uint32_t* src, uint32_t* dst, uint32_t len_bytes)
{
    for (uint32_t i = 0; i < len_bytes / 4; i++)
        dst[i] = src[i];
}

static void memcopy_isr(void *ref)
{
    (void)ref;
    XTime tick;
    XTime_GetTime(&tick);
    if (memcopy_accel_interrupt_clear() & 1U) {
        completion_tick = tick;
        memcopy_done = 1;
    }
```

## Memcopy main 2/3

```c
}

static int setup_interrupt_system(void)
{
    XScuGic_Config *cfg = XScuGic_LookupConfig(INTC_DEVICE_ID);
    if (!cfg || XScuGic_CfgInitialize(&Intc, cfg, cfg->CpuBaseAddress) != XST_SUCCESS)
        return XST_FAILURE;

    Xil_ExceptionInit();
    Xil_ExceptionRegisterHandler(XIL_EXCEPTION_ID_INT,
                                (Xil_ExceptionHandler)XScuGic_InterruptHandler, &Intc);
    XScuGic_SetPriorityTriggerType(&Intc, MEMCOPY_ACCEL_INTR_ID, 0xA0, 0x01);
    if (XScuGic_Connect(&Intc, MEMCOPY_ACCEL_INTR_ID, memcopy_isr, NULL) != XST_SUCCESS)
        return XST_FAILURE;
    XScuGic_Enable(&Intc, MEMCOPY_ACCEL_INTR_ID);
    Xil_ExceptionEnable();
    return XST_SUCCESS;
}

static double us(XTime ticks)
{
    return (double)ticks * 1e6 / COUNTS_PER_SECOND;
}

int main(void)
{
    XTime total_start, start, now, total_end, cpu_start, cpu_end;
    int cpu_ok = 1, fpga_ok = 1, same = 1;
    printf("\r\nZCU104 Memcopy | Copied Bytes (requested): %u\r\n", (unsigned)BYTE_LEN);
    memcopy_accel_init(MEMCOPY_BASE);
    memcopy_accel_interrupt_disable();
    (void)memcopy_accel_interrupt_clear();
    if (setup_interrupt_system() != XST_SUCCESS) {
        printf("GIC setup failed\r\nSpeedup: N/A\r\nApplication Result: FAIL\r\n");
        return 1;
    }
    for (unsigned i = 0; i < NUM_WORDS; ++i) {
        src_buf[i] = 0xA5A50000u | i;
        dst_buf[i] = dst_buf_cpu[i] = 0;
    }

    XTime_GetTime(&total_start);
    Xil_DCacheFlushRange((UINTPTR)src_buf, BYTE_LEN);
```

## Memcopy main 3/3

```c
    Xil_DCacheFlushRange((UINTPTR)dst_buf, BYTE_LEN);
    memcopy_done = 0;
    memcopy_accel_interrupt_enable();
    memcopy_accel_configure((UINTPTR)src_buf, (UINTPTR)dst_buf, BYTE_LEN);
    XTime_GetTime(&start);
    memcopy_accel_start();
    while (!memcopy_done) {
        XTime_GetTime(&now);
        if (now - start >= (XTime)COUNTS_PER_SECOND && !memcopy_done) {
            memcopy_accel_interrupt_disable();
            XScuGic_Disable(&Intc, MEMCOPY_ACCEL_INTR_ID);
            printf("FPGA IRQ timeout; reset PL/PS before retry\r\nSpeedup: N/A\r\nApplication Result: FAIL\r\n");
            return 1;
        }
    }
    memcopy_accel_interrupt_disable();
    Xil_DCacheInvalidateRange((UINTPTR)dst_buf, BYTE_LEN);
    XTime_GetTime(&total_end);

    XTime_GetTime(&cpu_start);
    cpu_memcopy(src_buf, dst_buf_cpu, BYTE_LEN);
    __asm__ volatile ("" : : "m"(dst_buf_cpu) : "memory");
    XTime_GetTime(&cpu_end);
    for (unsigned i = 0; i < NUM_WORDS; ++i) {
        cpu_ok &= dst_buf_cpu[i] == src_buf[i];
        fpga_ok &= dst_buf[i] == src_buf[i];
        same &= dst_buf_cpu[i] == dst_buf[i];
    }
    printf("CPU Memcopy Correctness: %s\r\nFPGA Memcopy Correctness: %s\r\n"
           "CPU/FPGA Output Consistency: %s\r\n", cpu_ok ? "PASS" : "FAIL",
           fpga_ok ? "PASS" : "FAIL", same ? "PASS" : "FAIL");
    XTime cpu = cpu_end - cpu_start, irq = completion_tick - start, total = total_end - total_start;
    printf("CPU Execution Time: %.3f us\r\nFPGA Start to ISR: %.3f us\r\n"
           "FPGA End-to-end: %.3f us\r\n", us(cpu), us(irq), us(total));
    int valid = cpu_ok && fpga_ok && same && cpu && irq && total && irq <= total;
    if (valid)
        printf("Speedup (CPU / FPGA end-to-end): %.3fx\r\n", (double)cpu / total);
    else
        printf("Speedup: N/A\r\n");
    printf("Application Result: %s\r\n", valid ? "PASS" : "FAIL");
    return valid ? 0 : 1;
}
```

## Memcopy power main

```c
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
```

## Memcopy power benchmark header

```c
#ifndef POWER_BENCHMARK_H
#define POWER_BENCHMARK_H
#define APP_MODE_SINGLE_BENCHMARK 0
#define APP_MODE_POWER_BENCHMARK  1
#define APP_MODE APP_MODE_POWER_BENCHMARK
#define POWER_IDLE_DURATION_MS   10000U
#define POWER_ACTIVE_DURATION_MS 30000U
#define POWER_SAMPLE_INTERVAL_MS   100U
#define POWER_COOLDOWN_MS        10000U
#define POWER_WARMUP_MS           2000U
#define POWER_BENCH_RUNS             3U
#define POWER_SAMPLING_ENABLED       1
int power_benchmark(void);
#endif
```

## YOLO 측정 경계 예시

```c
yp_rest(0,POWER_COOLDOWN_MS,"COOLDOWN",scope);
YpResult idle=yp_rest(1,POWER_IDLE_DURATION_MS,"IDLE",scope);
yp_begin(2,mode,scope);
int status=power_backbone(im,fpga), count=0;
/* existing route, Neck/Head, Decode/NMS */
/* update status if any stage fails */
pair[fpga]=yp_end(status==XST_SUCCESS);
yp_report(run,im,0,0,mode);
yp_report(run,im,1,0,mode);
yp_report(run,im,2,idle.valid?idle.watts:0,mode);
```

## YOLO sampling hook 예시

```c
/* Existing CPU loop */
YP_CHUNK(i, "ARM_CPU");
/* Existing FPGA done-poll loop */
yp_due("FPGA_CONV");
/* Stage / layer label */
yp_tag("ROUTE", -1);
```

## YOLO 계측 설정 발췌

```c
#define YOLO_POWER_BENCHMARK_ENABLE 1
#define YOLO_POWER_SAMPLING_ENABLE 1
#define POWER_RAW_CSV_ENABLE 0
#define POWER_EVENT_LOG_ENABLE 0
#define CONV_DETAIL_LOG_ENABLE 0
#define POWER_SUMMARY_ENABLE 1
#define POWER_SAMPLE_INTERVAL_MS 100U
#define POWER_IDLE_DURATION_MS 10000U
#define POWER_COOLDOWN_MS 10000U
#define POWER_BENCH_RUNS 1U
```

## Python 실행 명령

```powershell
python Python/analyze_yolo_power.py `
  Results/YOLO/YOLO_PRE_NECK_HEAD_FPGA_POWER_BASELINE_2026-12-03_UART.txt `
  --out ./yolo_analysis --csv-only
```

