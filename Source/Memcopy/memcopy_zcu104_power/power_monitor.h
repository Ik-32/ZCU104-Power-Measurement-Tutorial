#ifndef POWER_MONITOR_H
#define POWER_MONITOR_H
#include "xil_types.h"
#include "xstatus.h"

typedef struct {
    u16 bus_raw;
    s16 shunt_raw;
    u32 bus_uv;
    s32 current_ua;
    s64 power_pw;
} power_sample_t;

typedef struct {
    u16 raw, mode, bus_us, shunt_us, avg;
    u32 period_us;
} power_config_t;

int power_monitor_init(void);
int power_monitor_check_id(void);
int power_monitor_config(power_config_t *cfg);
int power_monitor_read(power_sample_t *s);
#endif
