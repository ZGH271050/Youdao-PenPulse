#include <stdio.h>
#include <stdlib.h>
#include "screen.h"
static uint32_t rgb[W*H];
int main(void) {
    Screen ui={.options=PP_POS(1)};
    Surface s={rgb,W,H};
    Reading r={.soc=342,.battery=78,.charging=0,.battery_temp=220,.ram_available=225104,.ram_total=359524,
        .memory=37,.voltage_mv=4084,.disk_mib=25893,.free_mib=4792,.wifi_dbm=-47,.uptime=19221,
        .up=600000,.down=1124324,.power_mw=785,.power_est=1};
    for (int i=0;i<61;i++) {
        r.cpu=6+rand()%25+(i%8==0?40:0);
        r.soc+=rand()%9-4;
        push_sample(&ui,r,i*1000);
    }
    ui.sensors=(Sensors){.mhz=990,.estimated=1,.load100=281,.tasks=213,.runnable=2,.brightness=20,
        .cached_kib=216664,.read_bps=1089000,.write_bps=13500,.capacity_mah=1020,
        .empty_sec=14900,.mw=785,.ma=192,.average_mw=768,.from_drop=1,.source=POWER_MODEL};
    ui.procs.n=128;ui.procs.valid=1;
    for (int k=0;k<4;k++) {
        ui.procs.items[k]=(Process){.pid=25000+k,.cpu=100-29*k,.rss_kib=120000-33000*k,.name="example_task",.threads=12,.state=k?'S':'R'};
    }
    for (int i=0;i<8;i++) {
        ui.tab=i>=6?SYSTEM_PAGE:i==5?4:i;
        if (i>=6) ui.section=i-5;
        if (i==5) ui.options|=PP_ON|PP_DETAIL;
        draw_screen(s,&ui);
        char file[64];
        snprintf(file,sizeof file,"build/ui%d.bgra",i);
        FILE *f=fopen(file,"wb");
        if (!f) return 1;
        fwrite(rgb,1,sizeof rgb,f);
        fclose(f);
    }
    return 0;
}
