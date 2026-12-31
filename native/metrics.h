#pragma once
#include <stdint.h>

typedef struct {
    uint64_t total, idle, rx, tx;
    int64_t at;
    int net_ok;
} Counters;

typedef struct {
    // Temperatures in tenths of a degree, rate in bytes/s, RAM in KiB.
    int cpu, memory, soc, battery, voltage_mv, battery_temp, charging;
    int ram_total, ram_available, disk_mib, free_mib, wifi_dbm, uptime;
    int64_t down, up;
    int capacity_mah, empty_sec, power_mw, current_ma, power_est, external;
} Reading;

// Match the panel's displayed tenths, so sub-digit changes do not redraw it.
static inline int panel_tenths(int mw) { return mw<0?-1:(mw+50)/100; }
static inline int panel_watts_changed(const Reading *a,const Reading *b) {
    return a->external!=b->external || panel_tenths(a->power_mw)!=panel_tenths(b->power_mw);
}

int64_t monotonic_ms(void);
enum { SAMPLE_COMPACT=-1, SAMPLE_DETAIL=0, SAMPLE_FULL=1 };
void sample(Reading *r, Counters *previous, int detail);
int cpu_percent(const Counters *now, const Counters *before);
int64_t byte_rate(uint64_t now, uint64_t before, int64_t elapsed);
