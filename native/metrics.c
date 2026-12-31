#define _GNU_SOURCE
#include "metrics.h"
#include <fcntl.h>
#include <string.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#ifndef OFFLINE_TEST
#include <sys/statvfs.h>
#endif
#include <limits.h>

#ifndef FSROOT
#define FSROOT ""
#endif

#ifndef OFFLINE_TEST
int64_t monotonic_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_BOOTTIME, &t);
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static int read_text(const char *file, char *buf, size_t cap) {
    buf[0] = 0;
    int fd = open(file, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    ssize_t n = read(fd, buf, cap - 1);
    close(fd);
    if (n <= 0) return 0;
    buf[n] = 0;
    return 1;
}

static int field(const char *s, const char *label) {
    const char *start = strstr(s, label);
    if (!start) return -1;
    char *end;
    start += strlen(label);
    long v = strtol(start, &end, 10);
    return end == start || v < 0 || v > INT_MAX ? -1 : (int)v;
}
#endif

int cpu_percent(const Counters *now, const Counters *before) {
    if (!before->total || now->total <= before->total || now->idle < before->idle) return -1;
    uint64_t dt = now->total - before->total, idle = now->idle - before->idle;
    if (idle > dt) return -1;
    return (int)(((dt - idle) * 100 + dt/2) / dt);
}

int64_t byte_rate(uint64_t now, uint64_t before, int64_t elapsed) {
    if (now < before || elapsed <= 0 || now-before > INT64_MAX/1000) return -1;
    return (int64_t)(now-before)*1000/elapsed;
}

#ifndef OFFLINE_TEST
void sample(Reading *r, Counters *previous, int detail) {
    char s[2048];
    Counters now = {.at=monotonic_ms()};
    memset(r, 0xff, sizeof(*r));
    if (read_text(FSROOT "/proc/stat", s, sizeof s)) {
        unsigned long long c[8] = {0};
        // guest and guest_nice already contribute to user/nice.
        if (sscanf(s, "cpu %llu %llu %llu %llu %llu %llu %llu %llu",
                   c, c+1, c+2, c+3, c+4, c+5, c+6, c+7) >= 4) {
            for (int i=0; i<8; i++) now.total += c[i];
            now.idle = c[3] + c[4];
            r->cpu = cpu_percent(&now, previous);
        }
    }
    if (read_text(FSROOT "/proc/meminfo",s,sizeof s)) {
        r->ram_total = field(s,"MemTotal:");
        r->ram_available = field(s,"MemAvailable:");
        if (r->ram_total>0 && r->ram_available>=0 && r->ram_available<=r->ram_total)
            r->memory = (int)(((int64_t)(r->ram_total-r->ram_available)*100+r->ram_total/2)/r->ram_total);
    }
    if (read_text(FSROOT "/sys/class/thermal/thermal_zone0/temp",s,sizeof s)) {
        int v = field(s,"");
        if (v>=0 && v<=160000) r->soc=(v+50)/100;
    }
    if (read_text(FSROOT "/sys/class/power_supply/battery/uevent",s,sizeof s)) {
        int cap = field(s,"POWER_SUPPLY_CAPACITY=");
        if (cap<=100) r->battery=cap;
        int voltage=field(s,"POWER_SUPPLY_VOLTAGE_NOW=");
        if (voltage>0) r->voltage_mv=voltage/1000;
        // X-POWERS on this pen reports whole degrees in battery/uevent.
        int temp=field(s,"POWER_SUPPLY_TEMP=");
        if (temp>=0 && temp<=100) r->battery_temp=temp*10;
        if (strstr(s,"POWER_SUPPLY_STATUS=Charging")) r->charging=1;
        if (strstr(s,"POWER_SUPPLY_STATUS=Full")) r->charging=2;
        if (strstr(s,"POWER_SUPPLY_STATUS=Discharging")) r->charging=0;
        if (strstr(s,"POWER_SUPPLY_STATUS=Not charging")) r->charging=3;
        r->capacity_mah=field(s,"POWER_SUPPLY_ENERGY_FULL_DESIGN=");
        r->empty_sec=field(s,"POWER_SUPPLY_TIME_TO_EMPTY_NOW=");
        int uw=field(s,"POWER_SUPPLY_POWER_NOW=");
        if (uw>=0 && uw<=50000000) r->power_mw=(uw+500)/1000;
        const char *current=strstr(s,"POWER_SUPPLY_CURRENT_NOW=");
        if (current) {
            char *end;
            current+=strlen("POWER_SUPPLY_CURRENT_NOW=");
            long ua=strtol(current,&end,10);
            if (end!=current && ua>=-5000000 && ua<=5000000) r->current_ma=(abs((int)ua)+500)/1000;
        }
    }
    if (detail!=SAMPLE_COMPACT && read_text(FSROOT "/proc/net/dev",s,sizeof s)) {
        const char *p=strstr(s,"wlan0:");
        unsigned long long rx,tx;
        if (p && sscanf(p+6,"%llu %*u %*u %*u %*u %*u %*u %*u %llu",&rx,&tx)==2) {
            now.net_ok=1;
            now.rx=rx;
            now.tx=tx;
            if (previous->net_ok) {
                r->down=byte_rate(rx,previous->rx,now.at-previous->at);
                r->up=byte_rate(tx,previous->tx,now.at-previous->at);
            }
        }
    }
    *previous=now;
    if (detail!=SAMPLE_FULL) return;
    if (read_text(FSROOT "/proc/net/wireless",s,sizeof s)) {
        const char *p=strstr(s,"wlan0:");
        int level;
        if (p && sscanf(p+6,"%*s %*s %d",&level)==1 && level < -1 && level >= -125)
            r->wifi_dbm = level;
    }
    if (read_text(FSROOT "/proc/uptime",s,sizeof s)) r->uptime=field(s,"");
    struct statvfs v;
    if (!statvfs(FSROOT "/userdisk",&v)) {
        r->disk_mib=(int)((uint64_t)v.f_blocks*v.f_frsize/1048576);
        r->free_mib=(int)((uint64_t)v.f_bavail*v.f_frsize/1048576);
    }
}
#endif

#ifdef PROBE
int main(void) {
    Reading r;
    Counters prev={0};
    sample(&r,&prev,1);
    usleep(400000);
    sample(&r,&prev,1);
    printf("cpu=%d ram=%d%% %d/%dKiB soc=%d battery=%d %dmV temp=%d state=%d net=%lld/%lld signal=%ddBm uptime=%ds free=%d/%dMiB\n",
           r.cpu,r.memory,r.ram_available,r.ram_total,r.soc,r.battery,r.voltage_mv,r.battery_temp,r.charging,
           (long long)r.down,(long long)r.up,r.wifi_dbm,r.uptime,r.free_mib,r.disk_mib);
    return 0;
}
#endif
