// Build for the S6 Pro with native/sensors.c and -DOFFLINE_TEST.
// No sysfs access. Only benchmarks calculation and filtering, not panel I/O.
#include "sensors.h"
#include <stdio.h>
#include <time.h>
int main(void) {
    SensorState state={0};
    Reading r={.battery=98,.voltage_mv=4270,.charging=0};
    unsigned sum=0;
    const int n=500000;
    clock_t start=clock();
    for(int i=1;i<=n;i++) {
        Sensors s={.mw=-1,.ma=-1,.empty_sec=20160,.capacity_mah=1020,.brightness=20};
        r.cpu=i%101;
        estimate_power(&s,&state,&r,i*1000u);
        sum+=s.mw;
    }
    printf("%d calls, %.3f us/sample, checksum %u\n",n,
        (clock()-start)*1e6/CLOCKS_PER_SEC/n,sum);
    return 0;
}
