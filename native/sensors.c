#include "sensors.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <fcntl.h>
#include <unistd.h>

static int clamp(int n,int lo,int hi) { return n<lo?lo:n>hi?hi:n; }

// S6 Pro screen-on gauge estimates, not a current sensor. See test/calibration.py.
// 4% CPU: 763 mW. Full: midpoint of 871 mW (drop) and 905 mW (runtime).
// The separate brightness sweep showed no repeatable positive slope.
static int profile_ma(int cpu,int mv) {
    int mw=763+((cpu-4)*125+48)/96;
    return (mw*1000+mv/2)/mv;
}

void estimate_power(Sensors *s,SensorState *state,const Reading *r,uint32_t now) {
    PowerState *st=&state->power;
    s->average_mw=-1;
    s->from_drop=0;
    int mv=r->voltage_mv;
    int valid_v=mv>=2000 && mv<=5500;
    if (r->charging!=0 || s->online==1 || s->mw>=0 || s->ma>=0 ||
        r->battery<=0 || r->battery>100 || s->capacity_mah<=0 || s->capacity_mah>5000)
        *st=(PowerState){0};
    // Battery terminal power cannot describe the system load on USB.
    if (r->charging!=0 || s->online==1) {
        s->mw=s->ma=s->empty_sec=-1;
        s->source=POWER_NONE;
        return;
    }
    if (s->mw>=0) { s->source=POWER_DIRECT; return; }
    if (s->ma>=0) s->source=POWER_CURRENT;
    else {
        s->source=POWER_NONE;
        if (r->battery<=0 || r->battery>100 || s->capacity_mah<=0 || s->capacity_mah>5000) return;
        uint32_t elapsed=now-st->last_at;
        if (!st->last_at || elapsed>6000 || r->battery>st->last_pct ||
            st->last_pct-r->battery>1) {
            *st=(PowerState){0};
            elapsed=0;
        }
        int model=s->capacity_mah==1020 && mv>=3000 && mv<=4500 && (unsigned)r->cpu<=100;
        int load=model?profile_ma(r->cpu,mv):0;
        // Elapsed time belongs to the CPU delta ending at this sample.
        // Discard interrupted intervals rather than treating sleep as idle.
        if (st->drop_at) {
            if (now-st->drop_at>3600000) st->drop_at=0;
            else if (!model) st->interval_load=-1;
            else if (st->interval_load>=0) st->interval_load+=load*(int)elapsed;
        }
        if (st->last_at && r->battery<st->last_pct) {
            uint32_t dt=now-st->drop_at;
            if (st->drop_at && dt>=15000 && dt<=3600000) {
                int ma=(int)(((int64_t)s->capacity_mah*36000+dt/2)/dt);
                st->drop_ma=ma>0 && ma<=3500?ma:0;
                // Only the error over the *same* interval can adjust the
                // profile. A fast drop must not add full CPU power twice.
                if (model && (st->interval_load<=0 || dt<45000 ||
                    ma<60 || ma>600)) st->drop_ma=0;
                if (st->drop_ma && st->interval_load>0)
                    st->interval_bias=ma-(st->interval_load+(int)dt/2)/(int)dt;
            } else st->drop_ma=0;
            st->drop_at=now;
            st->interval_load=0;
        }
        st->last_pct=r->battery;
        st->last_at=now;
        int runtime=-1;
        if (s->empty_sec>0 && s->empty_sec<604800) {
            int ma=(int)(((int64_t)s->capacity_mah*r->battery*36+s->empty_sec/2)/s->empty_sec);
            if (ma>0 && ma<=3500) runtime=ma;
        }
        if (st->drop_ma && st->drop_at && now-st->drop_at<600000) {
            s->ma=st->drop_ma;
            s->source=POWER_DROP;
            s->from_drop=1;
        } else if (runtime>0) {
            s->ma=runtime;
            s->source=POWER_RUNTIME;
        }
        if (model && s->ma>0) {
            s->average_mw=(s->ma*mv+500)/1000;
            // Q8 filters, no extra polling. Use a slow, bounded correction
            // because the time-to-empty estimate lags load transitions.
            // TTE stayed elevated for minutes after the load stopped.
            int target=256*(s->from_drop?clamp(st->interval_bias,-45,45):
                                         clamp((runtime-load)/5,-12,12));
            int ms=(int)elapsed;
            st->bias_q8+=(target-st->bias_q8)*ms/(30000+ms);
            if (!st->load_q8) st->load_q8=load*256;
            else st->load_q8+=(load*256-st->load_q8)*ms/(350+ms);
            s->ma=(st->load_q8+st->bias_q8+128)/256;
            s->source=POWER_MODEL;
        } else st->load_q8=0;
    }
    if (s->ma>=0 && valid_v) s->mw=(s->ma*mv+500)/1000;
}

#ifndef OFFLINE_TEST
static int readfile(const char *path,char *b,size_t n) {
    int fd=open(path,O_RDONLY|O_CLOEXEC);
    if (fd<0) return 0;
    ssize_t got=read(fd,b,n-1);
    close(fd);
    if (got<=0) return 0;
    b[got]=0;
    return 1;
}
static int number(const char *path) {
    char b[64],*end;
    if (!readfile(path,b,sizeof b)) return -1;
    long n=strtol(b,&end,10);
    return end==b || n<0 || n>100000000?-1:(int)n;
}

void read_power(Sensors *s,SensorState *st,Reading *r,uint32_t now) {
    s->capacity_mah=r->capacity_mah;
    s->online=r->charging==1?1:number("/sys/class/power_supply/usb/online");
    s->empty_sec=r->empty_sec;
    s->mw=r->power_mw;
    s->ma=r->current_ma;
    estimate_power(s,st,r,now);
    r->power_mw=s->mw;
    r->power_est=s->source==POWER_RUNTIME || s->source==POWER_DROP || s->source==POWER_MODEL;
    r->external=s->online==1;
}
#ifndef PANEL_ONLY
#if defined(__arm__)
static int64_t ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC,&t);
    return (int64_t)t.tv_sec*1000000000+t.tv_nsec;
}
#endif
static int estimate_clock(void) {
#if defined(__arm__)
    // S6 Pro Cortex-A53. A chain of dependent integer additions estimates
    // the effective clock assuming one cycle per addition. Ignore stalls.
    int64_t best=1000000;
    for(int k=0;k<4;k++) {
        int n=512,x=0;
        int64_t begin=ns();
        __asm__ volatile("1:\n\t.rept 128\n\tadd %0,%0,#1\n\t.endr\n\t"
                         "subs %1,%1,#1\n\tbne 1b"
                         : "+&r"(x),"+&r"(n) :: "cc","memory");
        int64_t dt=ns()-begin;
        if (x==65536 && dt>20000 && dt<best) best=dt;
    }
    if (best<450000) return (int)((6553600+best/2)/best)*10;
#endif
    return -1;
}
void read_sensors(Sensors *s,SensorState *st,Reading *r,uint32_t now) {
    char b[1024];
    memset(s,0xff,sizeof *s);
    int khz=number("/sys/devices/system/cpu/cpu0/cpufreq/cpuinfo_cur_freq");
    if (khz<=0) khz=number("/sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq");
    s->estimated=khz<=0;
    if (s->estimated && (!st->measured_at || now-st->measured_at>=5000)) {
        st->mhz=estimate_clock();
        st->measured_at=now;
    }
    s->mhz=s->estimated?st->mhz:(khz+500)/1000;
    if (readfile("/proc/loadavg",b,sizeof b)) {
        int a,d,x,y;
        if (sscanf(b,"%d.%2d %*s %*s %d/%d",&a,&d,&x,&y)==4) {
            s->load100=a*100+d;
            s->runnable=x;s->tasks=y;
        }
    }
    if (readfile("/proc/meminfo",b,sizeof b)) {
        const char *p=strstr(b,"\nCached:");
        if (p) sscanf(p+8,"%d",&s->cached_kib);
    }
    int light=number("/sys/class/backlight/backlight/actual_brightness");
    int limit=number("/sys/class/backlight/backlight/max_brightness");
    if (light>=0 && limit>=light && limit>0) s->brightness=(int)(((int64_t)light*100+limit/2)/limit);
    if (readfile("/sys/class/block/mmcblk0/stat",b,sizeof b)) {
        unsigned long long rd,wr;
        if (sscanf(b,"%*s %*s %llu %*s %*s %*s %llu",&rd,&wr)==2) {
            if (st->io_at && now-st->io_at<6000) {
                s->read_bps=byte_rate(rd*512,st->read_sectors*512,now-st->io_at);
                s->write_bps=byte_rate(wr*512,st->write_sectors*512,now-st->io_at);
            }
            st->io_at=now;st->read_sectors=rd;st->write_sectors=wr;
        }
    }
    read_power(s,st,r,now);
}
#endif
#endif
