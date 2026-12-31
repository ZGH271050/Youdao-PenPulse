// Replay real CPU counter and gauge traces through the shipping estimator.
#include "sensors.h"
#include <stdio.h>
#include <string.h>

static int replay(const char *name) {
    FILE *fp=fopen(name,"r");
    if (!fp) return 1;
    char line[180],phase[16],prev[16]="";
    SensorState state={0};
    Counters last={0};
    int count=0,idle_mw=0,last_mw=0,rises=0;
    if (!fgets(line,sizeof line,fp)) return 1;
    while (fgets(line,sizeof line,fp)) {
        double time;
        int busy,idle,uv,pct,seconds,level,temp;
        if (sscanf(line,"%15[^,],%lf,%d,%d,%d,%d,%d,%d,%d",phase,&time,&busy,&idle,
                   &uv,&pct,&seconds,&level,&temp)!=9) return 1;
        Counters now={.total=busy+idle,.idle=idle};
        Reading r={.charging=0,.voltage_mv=uv/1000,.battery=pct,.cpu=cpu_percent(&now,&last)};
        Sensors v={.ma=-1,.mw=-1,.empty_sec=seconds,.capacity_mah=1020,.brightness=(level*100+127)/255};
        estimate_power(&v,&state,&r,(uint32_t)(time*1000+0.5));
        last=now;
        if (count && (v.source!=POWER_MODEL || v.mw<400 || v.mw>1600)) return 1;
        if (strcmp(prev,phase)) {
            if (count) printf("%s %d mW\n",prev,last_mw);
            if (!strcmp(phase,"f51")) idle_mw=last_mw;
            strcpy(prev,phase);
        }
        last_mw=v.mw;
        if (idle_mw && !strcmp(phase,"f51") && r.cpu>95 && v.mw>idle_mw+50) {
            rises++;
            idle_mw=0;
        }
        count++;
    }
    fclose(fp);
    printf("%s %d mW (%d samples, %s)\n",prev,last_mw,count,name);
    return count<2 || (strstr(name,"steps") && rises!=2);
}
int main(int argc,char **argv) {
    for (int i=1;i<argc;i++) if (replay(argv[i])) return 1;
    return argc<2;
}
