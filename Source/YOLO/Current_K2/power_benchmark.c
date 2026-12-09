#include "power_benchmark.h"
#if YOLO_POWER_BENCHMARK_ENABLE
#include "power_monitor.h"
#include "xtime_l.h"
#include "sleep.h"
#include <stdio.h>
#include <string.h>

#if POWER_SAMPLE_INTERVAL_MS == 0 || POWER_BENCH_RUNS == 0
#error "Choose nonzero sampling interval and run count"
#endif
#define ACTIVE_ROWS 4096
#define REST_ROWS ((POWER_IDLE_DURATION_MS+POWER_COOLDOWN_MS)/POWER_SAMPLE_INTERVAL_MS+4)
typedef struct {
    power_sample_t raw;
    XTime at, read;
    const char *phase, *backend;
    int layer;
} Row;
typedef struct { XTime at; const char *phase; int layer; } Event;
typedef struct {
    Row *rows;
    unsigned cap, n, failed, dropped, missed, ne, lost_events;
    Event events[512];
    XTime start, wall, read, max_late;
    const char *mode, *scope, *phase;
    int layer;
    YpResult result;
    double min_w, max_w, shortest, longest, max_gap, covered;
} Window;
static Window windows[3], *cur;
static Row cooldown[REST_ROWS], idle[REST_ROWS], active[ACTIVE_ROWS];
static XTime next, period;

static XTime tick(void) { XTime t; XTime_GetTime(&t); return t; }
static double sec(XTime t) { return (double)t / COUNTS_PER_SECOND; }
int yp_active(void) { return cur != NULL; }

int yp_init(void)
{
    period = ((XTime)POWER_SAMPLE_INTERVAL_MS*COUNTS_PER_SECOND+999)/1000;
#if YOLO_POWER_SAMPLING_ENABLE
    power_config_t c;
    if (power_monitor_init()!=XST_SUCCESS) { puts("INA226 INIT: FAIL"); return -1; }
    puts("INA226 INIT: PASS");
    if (power_monitor_check_id()!=XST_SUCCESS) { puts("INA226 ID CHECK: FAIL"); return -1; }
    puts("INA226 ID CHECK: PASS");
    if (power_monitor_config(&c)!=XST_SUCCESS) { puts("INA226 CONFIG: READ FAIL"); return -1; }
    printf("INA226 CONFIG 0x%04x mode=%u bus=%u us shunt=%u us avg=%u update=%u us\n",
           (unsigned)c.raw,(unsigned)c.mode,(unsigned)c.bus_us,(unsigned)c.shunt_us,(unsigned)c.avg,(unsigned)c.period_us);
    if (c.mode!=7 || c.period_us>POWER_SAMPLE_INTERVAL_MS*1000U) {
        puts("Require continuous bus+shunt and sample interval >= nominal conversion period");
        return -1;
    }
#endif
    return 0;
}

#if YOLO_POWER_SAMPLING_ENABLE
void yp_due(const char *backend)
{
    if (!cur) return;
    XTime before=tick();
    if (before<next) return;
    if (before-next>cur->max_late) cur->max_late=before-next;
    power_sample_t s;
    int ok=power_monitor_read(&s)==XST_SUCCESS;
    XTime after=tick(), read=after-before;
    cur->read+=read;
    if (!ok) ++cur->failed;
    else if (cur->n==cur->cap) ++cur->dropped;
    else cur->rows[cur->n++]=(Row){s,before-cur->start+read/2,read,cur->phase,backend,cur->layer};
    XTime skipped=(after-next)/period;
    cur->missed+=(unsigned)skipped;
    next+=(skipped+1)*period;
}
#endif

void yp_tag(const char *phase,int layer)
{
    if (!cur) return;
    cur->phase=phase; cur->layer=layer;
    if (cur->ne<512) cur->events[cur->ne++]=(Event){tick()-cur->start,phase,layer};
    else ++cur->lost_events;
}

void yp_begin(int slot,const char *mode,const char *scope)
{
    cur=&windows[slot];
    memset(cur,0,sizeof *cur);
    cur->rows=slot==0?cooldown:slot==1?idle:active;
    cur->cap=slot==2?ACTIVE_ROWS:REST_ROWS;
    cur->mode=mode; cur->scope=scope; cur->phase=slot==2?scope:mode; cur->layer=-1;
    next=cur->start=tick();
    yp_due("BOUNDARY");
}

YpResult yp_end(int complete)
{
    Window *w=cur;
    yp_due("BOUNDARY");
    w->wall=tick()-w->start;
    cur=NULL;
    YpResult *r=&w->result;
    r->wall=sec(w->wall); r->complete=complete;
    if (!w->n || !w->wall) return *r;
    Row *a=w->rows;
    XTime last=a[w->n-1].at, head=a[0].at, tail=w->wall-last;
    XTime maxgap=head>tail?head:tail;
    double first=a[0].raw.power_pw*1e-12, prev=first;
    w->min_w=w->max_w=first;
    w->shortest=w->n>1?sec(w->wall):0;
    double energy=first*sec(head);
    for (unsigned i=1;i<w->n;++i) {
        XTime gap=a[i].at-a[i-1].at;
        double dt=sec(gap), p=a[i].raw.power_pw*1e-12;
        if (gap<=2*period) w->covered+=dt;
        if (gap>maxgap) maxgap=gap;
        if (dt<w->shortest) w->shortest=dt;
        if (dt>w->longest) w->longest=dt;
        if (p<w->min_w) w->min_w=p;
        if (p>w->max_w) w->max_w=p;
        energy+=0.5*(prev+p)*dt;
        prev=p;
    }
    w->max_gap=sec(maxgap);
    energy+=prev*sec(tail);
    r->valid=complete && w->n>=2 && !w->failed && !w->dropped && !w->missed &&
             maxgap<=2*period && energy>0;
    if (r->valid) { r->joules=energy; r->watts=energy/r->wall; }
    return *r;
}

YpResult yp_rest(int slot,unsigned ms,const char *mode,const char *scope)
{
    yp_begin(slot,mode,scope);
    XTime end=cur->start+(XTime)ms*COUNTS_PER_SECOND/1000;
    while (tick()<end) { usleep(1000); yp_due("PS_IDLE"); }
    return yp_end(1);
}

YpStats yp_stats(int slot)
{
    const Window *w=&windows[slot];
    return (YpStats){w->min_w,w->max_w,sec(w->read),w->n?w->max_gap:w->result.wall,
                     w->n,w->failed,w->dropped,w->missed};
}

void yp_report(unsigned run,int image,int slot,double base,const char *target_mode)
{
    Window *w=&windows[slot];
    YpResult r=w->result;
    const char *state=!r.complete?"INVALID":!YOLO_POWER_SAMPLING_ENABLE?"OFF":r.valid?"PASS":"PARTIAL";
    printf("WINDOW,%u,%d,%s,%s,%s\n",run,image,w->mode,w->scope,target_mode);
    Row *a=w->rows;
    if(POWER_RAW_CSV_ENABLE) {
        puts("run_id,image_id,mode,phase,layer_id,backend,timestamp_us,interval_us,bus_raw,shunt_raw,voltage_mv,current_ua,power_mw,read_time_us");
        for(unsigned i=0;i<w->n;++i)
            printf("%u,%d,%s,%s,%d,%s,%.3f,%.3f,%u,%d,%.3f,%d,%.6f,%.3f\n",run,image,w->mode,
                   a[i].phase,a[i].layer,a[i].backend,1e6*sec(a[i].at),i?1e6*sec(a[i].at-a[i-1].at):0.,
                   (unsigned)a[i].raw.bus_raw,(int)a[i].raw.shunt_raw,a[i].raw.bus_uv/1000.,
                   (int)a[i].raw.current_ua,a[i].raw.power_pw/1e9,1e6*sec(a[i].read));
    }
    if(POWER_EVENT_LOG_ENABLE) {
        for(unsigned i=0;i<w->ne;++i)
            printf("EVENT,%u,%d,%s,%s,%.3f,%s,%d\n",run,image,w->mode,w->scope,
                   1e6*sec(w->events[i].at),w->events[i].phase,w->events[i].layer);
    }
    if(!POWER_SUMMARY_ENABLE && r.valid)return;
    printf("sampling valid=%u failed=%u dropped=%u missed_slots=%u lost_events=%u read_ms=%.3f ratio_pct=%.3f "
           "interval_min_mean_max_ms=%.3f/%.3f/%.3f max_gap_ms=%.3f max_lateness_ms=%.3f observed_coverage_pct=%.2f\n",
           w->n,w->failed,w->dropped,w->missed,w->lost_events,1e3*sec(w->read),
           r.wall?100*sec(w->read)/r.wall:0.,1e3*w->shortest,w->n>1?1e3*sec(a[w->n-1].at-a[0].at)/(w->n-1):0.,
           1e3*w->longest,w->n?1e3*w->max_gap:1e3*r.wall,1e3*sec(w->max_late),r.wall?100*w->covered/r.wall:0.);
    printf("SUMMARY,%u,%d,%s,%s,%s,%d,%.9f,",run,image,w->mode,w->scope,state,
           slot==2?r.complete:0,r.wall);
    if(r.valid) printf("%.9f,%.9f,%.9f,%.9f,",r.watts,w->min_w,w->max_w,r.joules);
    else printf("NA,NA,NA,NA,");
    if (r.valid && base>0) printf("%.9f,%.9f,%.9f\n",base,r.watts-base,r.joules-base*r.wall);
    else puts("NA,NA,NA");
}
#endif
