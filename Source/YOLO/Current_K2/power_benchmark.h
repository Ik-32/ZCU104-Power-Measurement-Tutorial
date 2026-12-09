#ifndef YOLO_POWER_BENCHMARK_H
#define YOLO_POWER_BENCHMARK_H
#ifndef YOLO_POWER_BENCHMARK_ENABLE
#define YOLO_POWER_BENCHMARK_ENABLE 1
#endif
#ifndef YOLO_POWER_SAMPLING_ENABLE
#define YOLO_POWER_SAMPLING_ENABLE 1
#endif
#ifndef POWER_RAW_CSV_ENABLE
#define POWER_RAW_CSV_ENABLE 0
#endif
#ifndef POWER_EVENT_LOG_ENABLE
#define POWER_EVENT_LOG_ENABLE 0
#endif
#ifndef CONV_DETAIL_LOG_ENABLE
#define CONV_DETAIL_LOG_ENABLE 0
#endif
#ifndef POWER_SUMMARY_ENABLE
#define POWER_SUMMARY_ENABLE 1
#endif
#define POWER_SAMPLE_INTERVAL_MS 100U
#define POWER_IDLE_DURATION_MS 10000U
#define POWER_COOLDOWN_MS 10000U
#define POWER_BENCH_RUNS 1U

typedef struct { double wall, watts, joules; int complete, valid; } YpResult;
#if YOLO_POWER_BENCHMARK_ENABLE
typedef struct {
    double min_w, max_w, read_s, max_gap_s;
    unsigned valid, failed, dropped, missed;
} YpStats;
YpStats yp_stats(int slot);
int yp_init(void);
void yp_begin(int slot, const char *mode, const char *scope);
void yp_tag(const char *phase, int layer);
YpResult yp_end(int complete);
YpResult yp_rest(int slot, unsigned ms, const char *mode, const char *scope);
void yp_report(unsigned run, int image, int slot, double idle_watts, const char *target_mode);
int yp_active(void);
#else
#define yp_active() 0
#define yp_tag(p,l) ((void)0)
#endif
#if YOLO_POWER_BENCHMARK_ENABLE && YOLO_POWER_SAMPLING_ENABLE
void yp_due(const char *backend);
#define YP_CHUNK(i,b) do { if (((i)&4095)==0) yp_due(b); } while(0)
#else
#define yp_due(b) ((void)0)
#define YP_CHUNK(i,b) ((void)0)
#endif
#endif
