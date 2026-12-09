#include "power_benchmark.h"
#include "power_monitor.h"
#include "memcopy_workload.h"
#include "xttcps.h"
#include "xparameters.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#if !POWER_SAMPLE_INTERVAL_MS || !POWER_ACTIVE_DURATION_MS || !POWER_IDLE_DURATION_MS || !POWER_BENCH_RUNS
#error "Use nonzero sampling, idle, active and run settings"
#endif

enum phase { IDLE, CPU, FPGA, COOLDOWN };
static const char *const names[] = {"IDLE","CPU","FPGA","COOLDOWN"};
enum { CAPACITY = (POWER_IDLE_DURATION_MS + POWER_ACTIVE_DURATION_MS +
                   POWER_COOLDOWN_MS) / POWER_SAMPLE_INTERVAL_MS + 6 };

typedef struct {
    power_sample_t s;
    XTime at, read;
    unsigned long long copies;
} sample_row;

typedef struct {
    enum phase phase;
    unsigned first, count, failed, dropped;
    unsigned long long copies;
    XTime wall, i2c;
    double mw, uj, rate, latency;
} measurement;

static sample_row rows[CAPACITY];
static unsigned used;
static XTime sample_period;
static XTtcPs idle_timer;
static volatile unsigned idle_irqs;

static XTime ticks(void)
{
    XTime t;
    XTime_GetTime(&t);
    return t;
}

static double microseconds(XTime t)
{
    return (double)t * 1e6 / COUNTS_PER_SECOND;
}

static XTime milliseconds(unsigned ms)
{
    return ((XTime)COUNTS_PER_SECOND * ms + 999) / 1000;
}

/* Periodic wake only during IDLE/COOLDOWN. Check delivery before using WFI. */
static void wake_irq(void *ctx)
{
    if (XTtcPs_GetInterruptStatus((XTtcPs *)ctx) & XTTCPS_IXR_INTERVAL_MASK)
        ++idle_irqs;
}

static int setup_idle_timer(void)
{
    XTtcPs_Config *cfg = XTtcPs_LookupConfig(XPAR_XTTCPS_0_DEVICE_ID);
    XInterval interval;
    u8 prescale;
    if (!cfg || XTtcPs_CfgInitialize(&idle_timer, cfg, cfg->BaseAddress) != XST_SUCCESS)
        return -1;
    XTtcPs_Stop(&idle_timer);
    if (XTtcPs_SetOptions(&idle_timer, XTTCPS_OPTION_INTERVAL_MODE |
                         XTTCPS_OPTION_WAVE_DISABLE) != XST_SUCCESS) return -1;
    XTtcPs_CalcIntervalFromFreq(&idle_timer, 100, &interval, &prescale);
    if (!interval) return -1;
    XTtcPs_SetInterval(&idle_timer, interval);
    XTtcPs_SetPrescaler(&idle_timer, prescale);
    if (XScuGic_Connect(workload_gic(), XPAR_XTTCPS_0_INTR, wake_irq, &idle_timer)
        != XST_SUCCESS) return -1;
    XScuGic_Enable(workload_gic(), XPAR_XTTCPS_0_INTR);
    XTtcPs_EnableInterrupts(&idle_timer, XTTCPS_IXR_INTERVAL_MASK);
    XTtcPs_Start(&idle_timer);
    XTime start = ticks();
    while (!idle_irqs && ticks() - start < milliseconds(100)) {}
    XTtcPs_Stop(&idle_timer);
    return idle_irqs ? 0 : -1;
}

static int copy_once(enum phase phase)
{
    if (phase == FPGA) return copy_fpga(NULL, NULL);
    copy_cpu();
    return 0;
}

static int warmup(enum phase phase)
{
    XTime start = ticks();
    while (ticks() - start < milliseconds(POWER_WARMUP_MS))
        if (copy_once(phase)) return -1;
    return 0;
}

static void take_sample(measurement *m, XTime start)
{
    power_sample_t s;
    XTime before = ticks();
    int status = power_monitor_read(&s);
    XTime read = ticks() - before;
    m->i2c += read;
    if (status != XST_SUCCESS) {
        ++m->failed;
    } else if (used == CAPACITY) {
        ++m->dropped;
    } else {
        rows[used++] = (sample_row){s, before - start + read / 2, read, m->copies};
        ++m->count;
    }
}

/* A copy already in flight at the deadline is allowed to finish. */
static int measure(enum phase phase, unsigned duration, measurement *m)
{
    int active = phase == CPU || phase == FPGA;
    *m = (measurement){.phase = phase, .first = used};
    if (!active) XTtcPs_Start(&idle_timer);
    XTime start = ticks(), end = start + milliseconds(duration), next = start;
    XTime now;
    while ((now = ticks()) < end) {
        if (POWER_SAMPLING_ENABLED && now >= next) {
            take_sample(m, start);
            now = ticks();
            next += sample_period;
            while (next <= now && next < end) {
                ++m->dropped;
                next += sample_period;
            }
        } else if (active) {
            if (copy_once(phase)) {
                m->wall = ticks() - start;
                return -1;
            }
            ++m->copies;
        } else {
            __asm__ volatile ("wfi" ::: "memory");
        }
    }
    m->wall = now - start;
    if (!active) XTtcPs_Stop(&idle_timer);
    return 0;
}

static int report(unsigned run, enum phase target, measurement *m)
{
    const sample_row *r = rows + m->first;
    double wall = microseconds(m->wall);
    printf("\r\nRun %u %s / %s: Wall %.3f us, Completed Copies %llu\r\n",
           run, names[target], names[m->phase], wall, m->copies);
    if (wall <= 0) return 0;
    if (m->phase == CPU || m->phase == FPGA) {
        if (!m->copies) return 0;
        m->latency = wall / m->copies;
        m->rate = COPY_BYTES * 1e6 / m->latency;
        printf("Effective latency %.3f us/copy, throughput %.2f B/s (%.3f MiB/s)\r\n",
               m->latency, m->rate, m->rate / 1048576.0);
    }
    printf("Sampling time %.3f us, overhead %.3f%%, valid %u, failed %u, dropped %u\r\n",
           microseconds(m->i2c), 100.0 * m->i2c / m->wall, m->count, m->failed, m->dropped);
    if (!POWER_SAMPLING_ENABLED) return 1;
    puts("run_id,phase,target,timestamp_us,interval_us,bus_raw,shunt_raw,voltage_mv,current_ua,power_mw,read_time_us,completed_copies");
    for (unsigned i = 0; i < m->count; ++i)
        printf("%u,%s,%s,%.3f,%.3f,%u,%d,%.3f,%d,%.6f,%.3f,%llu\r\n",
               run,names[m->phase],names[target],microseconds(r[i].at), i ? microseconds(r[i].at-r[i-1].at) : 0.0,
               (unsigned)r[i].s.bus_raw,(int)r[i].s.shunt_raw,r[i].s.bus_uv/1000.0,
               (int)r[i].s.current_ua,r[i].s.power_pw/1e9,microseconds(r[i].read),r[i].copies);
    if (m->count < 2) return 0;
    unsigned last = m->count - 1;
    printf("Mean sample interval %.3f us\r\n", microseconds(r[last].at-r[0].at)/last);
    if (m->failed || m->dropped || r[0].at > 2*sample_period ||
        m->wall-r[last].at > 2*sample_period) return 0;

    /* Trapezoids: half the adjacent intervals belong to each measurement.
       Hold the first/last observation to the actual phase boundaries. */
    double volts_mv = 0, current_ua = 0, power_mw = 0;
    double min = r[0].s.power_pw/1e9, max = min;
    for (unsigned i = 0; i <= last; ++i) {
        if (i && (r[i].at <= r[i-1].at || r[i].at-r[i-1].at > 2*sample_period))
            return 0;
        double weight = (i ? (r[i].at-r[i-1].at)*0.5 : (double)r[i].at)
                      + (i < last ? (r[i+1].at-r[i].at)*0.5 : (double)(m->wall-r[i].at));
        weight /= m->wall;
        double mw = r[i].s.power_pw / 1e9;
        volts_mv += weight * r[i].s.bus_uv/1000.0;
        current_ua += weight * r[i].s.current_ua;
        power_mw += weight * mw;
        if (mw < min) min = mw;
        if (mw > max) max = mw;
    }
    m->mw = power_mw;
    printf("Average voltage %.3f mV, current %.3f uA, board power %.6f mW\r\n"
           "Minimum %.6f mW, maximum %.6f mW\r\n",volts_mv,current_ua,power_mw,min,max);
    if (m->mw <= 0) return 0; /* Unusable board input power for efficiency. */
    if (m->copies) {
        double joules = m->mw * wall * 1e-9;
        m->uj = joules * 1e6 / m->copies;
        printf("Total Energy %.9f J, Energy / Copy %.6f uJ\r\n",joules,m->uj);
    }
    return 1;
}

static int setup_sensor(void)
{
    power_config_t cfg;
    if (power_monitor_init() != XST_SUCCESS) {
        puts("INA226 INIT: FAIL");
        return -1;
    }
    puts("INA226 INIT: PASS");
    if (power_monitor_check_id() != XST_SUCCESS) {
        puts("INA226 ID CHECK: FAIL");
        return -1;
    }
    puts("INA226 ID CHECK: PASS");
    if (power_monitor_config(&cfg) != XST_SUCCESS) {
        puts("Configuration read failed");
        return -1;
    }
    printf("CONFIG=0x%04x mode=%u (%s), bus=%u us, shunt=%u us, avg=%u, nominal period=%u us\r\n",
           (unsigned)cfg.raw,(unsigned)cfg.mode,cfg.mode == 7 ? "bus+shunt continuous" : "unsupported",
           (unsigned)cfg.bus_us,(unsigned)cfg.shunt_us,(unsigned)cfg.avg,(unsigned)cfg.period_us);
    if (cfg.mode != 7) return -1;
    XTime sensor_ticks = ((XTime)cfg.period_us * COUNTS_PER_SECOND + 999999) / 1000000;
    if (sensor_ticks > sample_period) sample_period = sensor_ticks;
    return 0;
}

typedef struct {
    measurement active[2]; /* CPU, FPGA */
    double idle_mw[2];
} run_result;

static run_result good[POWER_BENCH_RUNS];

static int compare_double(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

static void statistics(unsigned n)
{
    if (!n) return;
    double rates[2] = {0}, ratios = 0;
    static double energy[POWER_BENCH_RUNS];
    for (unsigned k = 0; k < 2; ++k) {
        double mean = 0, m2 = 0;
        for (unsigned i = 0; i < n; ++i) {
            measurement *a = &good[i].active[k];
            rates[k] += a->rate / n;
            double delta = a->mw - mean;
            mean += delta/(i+1);
            m2 += delta*(a->mw-mean);
            energy[i] = a->uj;
        }
        printf("%s mean throughput %.3f MiB/s\r\n", k ? "FPGA":"CPU", rates[k]/1048576.0);
        if (POWER_SAMPLING_ENABLED) {
            qsort(energy,n,sizeof(*energy),compare_double);
            printf("Mean power %.6f mW, median energy/copy %.6f uJ, ",
                   mean,(energy[n/2]+energy[(n-1)/2])*0.5);
            if (n > 1) printf("sample SD %.6f mW\r\n",sqrt(m2/(n-1)));
            else puts("sample SD N/A");
        }
    }
    printf("Mean throughput FPGA/CPU %.6fx\r\n",rates[1]/rates[0]);
    if (POWER_SAMPLING_ENABLED) {
        for (unsigned i = 0; i < n; ++i)
            ratios += good[i].active[0].uj / good[i].active[1].uj;
        printf("Mean CPU/FPGA energy per copy ratio %.6fx\r\n", ratios/n);
    }
}

int power_benchmark(void)
{
    unsigned n = 0, failed = 0, attempted = 0;
    int fatal = 0;
    sample_period = milliseconds(POWER_SAMPLE_INTERVAL_MS);
    puts("ZCU104 MEMCOPY POWER BENCHMARK");
    if ((POWER_SAMPLING_ENABLED && setup_sensor()) || setup_idle_timer()) {
        puts("Setup failed; check sensor mode/ID and TTC0 wake IRQ. POWER BENCHMARK RESULT: INVALID");
        return 1;
    }
    printf("COPY BYTES %u, ACTIVE DURATION %u ms, SAMPLE INTERVAL %.3f ms, sampling %s\r\n",
           COPY_BYTES,POWER_ACTIVE_DURATION_MS,microseconds(sample_period)/1000,
           POWER_SAMPLING_ENABLED ? "ON":"OFF");
    for (unsigned run = 1; run <= POWER_BENCH_RUNS && !fatal; ++run) {
        run_result result = {0};
        int valid = 1;
        ++attempted;
        for (unsigned leg = 0; leg < 2; ++leg) {
            unsigned k = (leg + run - 1) % 2;
            enum phase target = k ? FPGA : CPU;
            measurement cool, idle, *active = &result.active[k];
            used = 0;
            int cooldown = run > 1 || leg;
            if (cooldown) measure(COOLDOWN, POWER_COOLDOWN_MS, &cool);
            measure(IDLE, POWER_IDLE_DURATION_MS, &idle);
            clear_output(k);
            if (warmup(target)) {
                fatal = 1;
                puts("FPGA warmup timeout; reset before retry");
                break;
            }
            int before = correct_output(k);
            clear_output(k); /* A stale warmup result cannot pass the active check. */
            if (measure(target, POWER_ACTIVE_DURATION_MS, active)) {
                fatal = 1;
                printf("FPGA timeout, completed %llu; phase INVALID; reset before retry\r\n",
                       active->copies);
                break;
            }
            int after = correct_output(k);
            printf("Run %u %s correctness before/after: %s/%s\r\n",run,names[target],
                   before ? "PASS":"FAIL",after ? "PASS":"FAIL");
            valid &= before && after;
            if (cooldown) valid &= report(run,target,&cool);
            valid &= report(run,target,&idle);
            valid &= report(run,target,active);
            result.idle_mw[k] = idle.mw;
        }
        int same = !fatal && outputs_match();
        valid &= same;
        printf("Run %u CPU/FPGA consistency: %s\r\n",run,fatal ? "INVALID" : same ? "PASS":"FAIL");
        if (valid) {
            good[n++] = result;
            printf("Speedup (FPGA/CPU logical throughput) %.6fx\r\n",
                   result.active[1].rate/result.active[0].rate);
            if (POWER_SAMPLING_ENABLED) {
                for (unsigned k = 0; k < 2; ++k)
                    printf("%s dynamic power %.6f mW, energy/copy %.6f uJ\r\n",
                           k ? "FPGA":"CPU",result.active[k].mw-result.idle_mw[k],result.active[k].uj);
                printf("Energy Efficiency Ratio (CPU/FPGA uJ/copy) %.6fx\r\n",
                       result.active[0].uj/result.active[1].uj);
            }
        } else {
            ++failed;
        }
        printf("Run %u result: %s\r\n",run,valid ? "PASS":"INVALID");
    }
    statistics(n);
    printf("Valid runs %u, failed runs %u, unattempted %u\r\n",
           n,failed,POWER_BENCH_RUNS-attempted);
    printf("POWER BENCHMARK RESULT: %s\r\n",failed ? "INVALID" :
           POWER_SAMPLING_ENABLED ? "PASS":"N/A (throughput-only)");
    return failed != 0;
}
