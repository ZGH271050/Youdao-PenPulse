#include <stdio.h>
#include <unistd.h>
#include "sensors.h"
int main(void) {
    Counters c={0};
    SensorState st={0};
    for(int i=0;i<4;i++){
        Reading r;
        Sensors s;
        sample(&r,&c,SAMPLE_FULL);
        st.measured_at=0;
        read_sensors(&s,&st,&r,(uint32_t)monotonic_ms());
        printf("MHz %d estimated %d, battery %d%% %dmV, online %d, mW %d, capacity %d, cached %d, load %d, tasks %d, io %lld %lld\n",
          s.mhz,s.estimated,r.battery,r.voltage_mv,s.online,s.mw,s.capacity_mah,s.cached_kib,s.load100,s.tasks,(long long)s.read_bps,(long long)s.write_bps);
        usleep(260000);
    }
    return 0;
}
