#pragma once
#include "metrics.h"

enum { POWER_NONE, POWER_DIRECT, POWER_CURRENT, POWER_RUNTIME, POWER_DROP, POWER_MODEL };
typedef struct {
    int mhz, estimated, load100, tasks, runnable, cached_kib, brightness;
    int64_t read_bps, write_bps;
    int capacity_mah, empty_sec, online, mw, ma, source, average_mw, from_drop;
} Sensors;

typedef struct {
    uint32_t drop_at, last_at;
    int last_pct, drop_ma;
    int load_q8, bias_q8, interval_load, interval_bias;
} PowerState;

typedef struct {
    uint64_t read_sectors, write_sectors;
    uint32_t io_at, measured_at;
    int mhz;
    PowerState power;
} SensorState;

void estimate_power(Sensors *s,SensorState *state,const Reading *r,uint32_t now);
void read_power(Sensors *s,SensorState *state,Reading *r,uint32_t now);
void read_sensors(Sensors *s,SensorState *state,Reading *r,uint32_t now);
