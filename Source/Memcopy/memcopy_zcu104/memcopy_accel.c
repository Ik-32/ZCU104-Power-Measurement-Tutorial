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
