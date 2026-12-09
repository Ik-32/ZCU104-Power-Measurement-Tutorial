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
