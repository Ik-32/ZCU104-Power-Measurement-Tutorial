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
