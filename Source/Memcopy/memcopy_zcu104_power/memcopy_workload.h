#ifndef MEMCOPY_WORKLOAD_H
#define MEMCOPY_WORKLOAD_H
#include "xtime_l.h"
#include "xscugic.h"
#define COPY_BYTES 32768U
int workload_init(void);
XScuGic *workload_gic(void);
int single_benchmark(void);
int copy_fpga(XTime *irq, XTime *total);
void copy_cpu(void);
void clear_output(int fpga);
int correct_output(int fpga);
int outputs_match(void);
#endif
