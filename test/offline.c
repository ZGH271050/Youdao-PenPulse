#include "screen.h"
#include "layer.h"
#include "motion.h"
#include "cadence.h"
#include "drag.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <limits.h>

static void test_metrics(void) {
    Counters a={.total=500,.idle=250}, b={.total=600,.idle=315};
    assert(cpu_percent(&b,&a)==35);
    assert(cpu_percent(&a,&b)==-1);
    assert(cpu_percent(&a,&a)==-1);
    b.idle=250;assert(cpu_percent(&b,&a)==100);
    b.idle=350;assert(cpu_percent(&b,&a)==0);
    b.idle=480;assert(cpu_percent(&b,&a)==-1);
    assert(byte_rate(1000000001250ULL,1000000000000ULL,500)==2500);
    assert(byte_rate(2,3,1000)==-1);
    assert(byte_rate(200,2,0)==-1);
    char bps[24];
    format_rate(bps,1048575);assert(width(12,bps)<=69);
    format_rate(bps,0);assert(!strcmp(bps,"0 B/s"));
    format_rate(bps,-1);assert(!strcmp(bps,"--"));
    Process p;
    assert(parse_stat("34 (my ) task) S 1 2 3 4 5 6 7 8 9 10 41 39 0 0 0 0 0 0 5456 100000 24 0",&p,4));
    assert(!strcmp(p.name,"my ) task") && p.pid==34 && p.ticks==80 && p.start==5456 && p.rss_kib==96);
    assert(!parse_stat("1 (test", &p,4));
    assert(!parse_stat("34 (task) R 1 0 0", &p,4));
    ProcessList l={.n=2,.items={{.pid=5,.cpu=11,.rss_kib=1000},{.pid=6,.cpu=5,.rss_kib=2000}}};
    order_processes(&l,1);assert(l.items[0].pid==6);
    order_processes(&l,0);assert(l.items[0].pid==5);
}

static uint32_t rgb[W*H+2],memory[2*PAGE+2],previous[2*PAGE+2];
static Overlay o;
static Screen ui;
static void test_cadence(void) {
    Cadence c={0};
    uint64_t t=4294967295ULL;
    assert(next_probe(&c,t)>10000);
    assert(full_probe(&c,t,1));
    note_repair(&c,t);
    assert(!c.rapid && next_probe(&c,t)<300);
    assert(full_probe(&c,t+270,0));
    note_repair(&c,t+600);
    assert(!c.rapid && c.changed==t);
    note_repair(&c,t+16667);
    assert(c.rapid && full_probe(&c,t+17000,0));
    assert(!full_probe(&c,t+17800,0));
    assert(next_probe(&c,t+18000)>=3000);
    assert(next_probe(&c,t+27000)<1000);
    assert(next_probe(&c,t+32000)<200);
    assert(next_probe(&c,t+400000)>10000);
    assert(next_probe(&c,t+480000)<1500);
    assert(next_probe(&c,t+580000)>10000);
    note_repair(&c,t+500000);
    assert(!c.rapid);
}
static void test_strips(void) {
    Reading r={.memory=37,.cpu=13,.soc=306};
    o=(Overlay){.fb=memory+1};
    for (int style=0;style<2;style++) {
        place(&o,3,style);
        prepare(&o,&r,style);
        sync_pages(&o);
        for (int p=0;p<2;p++) for (int side=0;side<2;side++) {
            for (int d=0;d<4;d++) {
                int y=side?o.h-1-d:d;
                for (int x=8;x<o.w-8;x++)
                    o.fb[p*PAGE+(W-1-o.x-x)*STRIDE+o.y+y]=0xff683421;
                int seen=0;
                for (int k=0;k<4;k++) seen|=sync_pages(&o);
                assert(seen==(1<<p));
                for (int x=8;x<o.w-8;x++)
                    assert(o.fb[p*PAGE+(W-1-o.x-x)*STRIDE+o.y+y]==o.stamp[x*o.h+y]);
            }
            int x=side?o.w-1:0;
            o.fb[p*PAGE+(W-1-o.x-x)*STRIDE+o.y+o.h/2]=0xff134253;
            assert(sync_pages(&o)==(1<<p));
            assert(!sync_pages(&o));
        }
        erase(&o);
    }
}
static void test_fling(void) {
    o=(Overlay){.fb=memory+1};
    Reading r={.memory=40,.cpu=28,.soc=348,.battery=65,.up=1210,.down=15};
    for (int style=0;style<2;style++) for (int pos=0;pos<4;pos++) {
        place(&o,pos,style);
        prepare(&o,&r,style);
        sync_pages(&o);
        for (int frame=0;frame<120;frame++) {
            // Render a new back page, like both the drag and coast phases.
            // No input state or pan call is needed to prepare it.
            int page=frame&1;
            uint32_t bg=0xff311000u+frame;
            for (int i=0;i<PAGE;i++) o.fb[page*PAGE+i]=bg;
            if (!(frame%47)) {
                r.cpu=(r.cpu+19)%100;
                prepare(&o,&r,style);
            }
            assert(probe_pages(&o,frame%3==0)==(1<<page));
            assert(!sync_pages(&o));
            for (int p=0;p<=1;p++) for (int x=0;x<o.w;x++) for(int y=0;y<o.h;y++) {
                uint32_t expected=o.stamp[x*o.h+y];
                if (expected) assert(o.fb[p*PAGE+(W-1-o.x-x)*STRIDE+o.y+y]==expected);
            }
        }
        erase(&o);
        for (int i=0;i<2*PAGE;i++) assert(o.fb[i]==0xff311000u+118+i/PAGE);
    }
}
static void test_layer(void) {
    Reading r={.cpu=100,.memory=100,.soc=1092,.battery=100,.down=1048575,.up=1048575};
    o.fb=memory+1;
    for(int i=0;i<2*PAGE+2;i++) memory[i]=0xff700000+i;
    memcpy(previous,memory,sizeof memory);
    for(int style=0;style<=1;style++) for(int pos=0;pos<4;pos++) {
        r.cpu=100;
        place(&o,pos,style);
        assert(o.x>=4 && o.y>=4 && o.x+o.w<=W-4 && o.y+o.h<=H-4);
        prepare(&o,&r,style);
        for(int p=0;p<2;p++) {
            paint(&o,p,1);
            paint(&o,p,0);
            for(int x=0;x<W;x++) for(int y=0;y<STRIDE;y++) {
                int k=1+p*PAGE+(W-1-x)*STRIDE+y;
                if (x<o.x || x>=o.x+o.w || y<o.y || y>=o.y+o.h)
                    assert(memory[k]==previous[k]);
                else {
                    uint32_t pixel=o.stamp[(x-o.x)*o.h+y-o.y];
                    assert(memory[k]==(pixel?pixel:previous[k]));
                }
            }
        }
        r.cpu=7;
        prepare(&o,&r,style);
        paint(&o,1,1);
        paint(&o,0,0);
        for (int p=0;p<2;p++) for (int k=0;k<o.w*o.h;k++) {
            if (o.stamp[k]) assert(o.layers[p].last[k]==o.stamp[k]);
        }
        int i=1+(W-o.x-13)*STRIDE+o.y+8;
        memory[i]=0xffABCDEF;
        erase(&o);
        assert(memory[i]==0xffABCDEF);
        memory[i]=previous[i];
        assert(!memcmp(memory,previous,sizeof previous));
    }
    // Both pages can contain the same copied stamp during a launcher transition.
    place(&o,0,1);prepare(&o,&r,1);paint(&o,0,1);
    memcpy(o.fb+PAGE,o.fb,PAGE*4);
    paint(&o,1,1);
    erase(&o);
    assert(!memcmp(o.fb,o.fb+PAGE,PAGE*4));
}
static void test_ui(void) {
    for(int y=0;y<H;y++) for(int x=0;x<W;x++) for(int t=0;t<TAB_COUNT;t++) {
        ui.tab=t;ui.options=PP_ON;
        tap_at(&ui,x,y);
        assert(ui.tab>=0 && ui.tab<TAB_COUNT && ui.metric>=0 && ui.metric<4);
        assert((ui.options&~127)==0);
    }
    ui=(Screen){0};
    assert(tap_at(&ui,520,20)==TOGGLE && ui.tab==PREFERENCES && ui.options&PP_ON);
    assert(tap_at(&ui,49,143)==CHANGE_OPTIONS && (ui.options&PP_DRAG));
    assert(tap_at(&ui,49,143)==CHANGE_OPTIONS && !(ui.options&PP_DRAG));
    assert(tap_at(&ui,481,153)==CHANGE_OPTIONS && (ui.options&PP_ALWAYS));
    assert(tap_at(&ui,346,153)==CHANGE_OPTIONS && !(ui.options&PP_ALWAYS));
    assert(tap_at(&ui,175,140)==LEAVE);
    assert(tap_at(&ui,18,18)==NO_ACTION && ui.tab==OVERVIEW);
    for(int i=0;i<4;i++) {
        ui.tab=0;tap_at(&ui,65+137*i,85);
        assert(ui.tab==HISTORY && ui.metric==i);
    }
    Control c={.written=89};
    for(int k=0;k<89;k++) c.history[k%PP_HISTORY]=(Record){(uint32_t)(k*1000),k,70,333,87};
    import_history(&ui,&c,89000);
    assert(ui.value.cpu==88 && ui.count==60);
    import_history(&ui,&c,89000);assert(ui.count==60);
    Screen series={0};
    push_sample(&series,(Reading){.cpu=-1},1000);
    push_sample(&series,(Reading){.cpu=30},2000);
    push_sample(&series,(Reading){.cpu=90},4000);
    assert(stats(&series,0,60000).avg==70);
    assert(stats(&series,0,1500).avg==90);
    push_sample(&series,(Reading){.cpu=0},20000);
    assert(stats(&series,0,60000).avg==70);
    Reading r={.cpu=100,.memory=100,.battery=100,.soc=1312,.voltage_mv=4389,.battery_temp=990,
       .charging=1,.ram_total=359524,.ram_available=0,.uptime=180000,.wifi_dbm=-118,
       .disk_mib=26000,.free_mib=12345,.down=1048575,.up=1048575};
    for(int i=0;i<66;i++) push_sample(&ui,r,90000+i*1000);
    rgb[0]=rgb[W*H+1]=123456;
    for (int t=0;t<TAB_COUNT;t++) for (int m=0;m<4;m++) {
        ui.tab=t;ui.metric=m;
        draw_screen((Surface){rgb+1,W,H},&ui);
        assert(rgb[0]==123456 && rgb[W*H+1]==123456);
    }
}
static void test_sensors(void) {
    SensorState st={0};
    Reading r={.battery=50,.voltage_mv=4000,.charging=0,.cpu=-1};
    Sensors empty={.mw=-1,.ma=-1,.empty_sec=7200,.capacity_mah=1020};
    Sensors v=empty;
    estimate_power(&v,&st,&r,1000);
    assert(v.source==POWER_RUNTIME && v.ma==255 && v.mw==1020);
    for (int t=2000;t<=182000;t+=2000) {
        v=empty;
        r.battery=t==182000?48:49;
        estimate_power(&v,&st,&r,t);
    }
    assert(v.source==POWER_DROP && v.ma==204 && v.mw==816);
    v=empty;v.online=1;
    estimate_power(&v,&st,&r,184000);
    assert(v.mw<0 && v.ma<0 && v.empty_sec<0 && !st.power.drop_at);
    v=empty; v.empty_sec=-1;
    estimate_power(&v,&st,&r,186000);
    assert(v.source==POWER_NONE && v.mw<0 && v.ma<0);
    v.ma=200;
    estimate_power(&v,&st,&r,188000);
    assert(v.mw==800 && v.source==POWER_CURRENT);
    r.charging=1;
    estimate_power(&v,&st,&r,190000);
    assert(v.mw<0 && v.source==POWER_NONE);
}
static void test_power_model(void) {
    SensorState st={0};
    Reading r={.battery=98,.voltage_mv=4276,.charging=0,.cpu=4};
    Sensors input={.mw=-1,.ma=-1,.empty_sec=20160,.capacity_mah=1020,.brightness=20};
    Sensors s=input;
    estimate_power(&s,&st,&r,1000);
    int idle=s.mw;
    assert(s.source==POWER_MODEL && idle>680 && idle<820 && s.average_mw==765);
    r.cpu=100;
    s=input;
    estimate_power(&s,&st,&r,2000);
    assert(s.mw>idle+50 && s.average_mw==765 && s.mw<1200);
    int peak=s.mw;
    r.cpu=4;
    s=input;
    estimate_power(&s,&st,&r,3000);
    assert(s.mw<peak && s.mw>=idle-10);
    // No bias from a partial drop, even when the gauge is discontinuous.
    r.battery=97;
    for (int t=4000;t<=184000;t+=2000) {
        s=input;
        if (t==184000) r.battery=96;
        estimate_power(&s,&st,&r,t);
        assert(s.from_drop==(t==184000));
    }
    assert(s.average_mw==872 && s.mw<830);
    for (int t=186000;t<=300000;t+=2000) {
        s=input;
        estimate_power(&s,&st,&r,t);
    }
    assert(s.mw>idle && s.mw<=880);
    s=input;
    estimate_power(&s,&st,&r,400000);
    assert(!s.from_drop && s.mw==idle);
    s=input; s.online=1;
    estimate_power(&s,&st,&r,401000);
    assert(s.mw<0 && !st.power.load_q8 && !st.power.drop_at);
    s=input; s.mw=414;
    estimate_power(&s,&st,&r,402000);
    assert(s.source==POWER_DIRECT && s.mw==414);
    s=input; s.empty_sec=-1;
    estimate_power(&s,&st,&r,403000);
    assert(s.source==POWER_NONE && s.mw<0);
    s=input; r.voltage_mv=-1;
    estimate_power(&s,&st,&r,404000);
    assert(s.source==POWER_RUNTIME && s.mw<0);
    Reading a={.power_mw=750}, b={.power_mw=849};
    assert(!panel_watts_changed(&a,&b));
    b.power_mw=850;
    assert(panel_watts_changed(&a,&b));
    b.power_mw=-1;
    assert(panel_watts_changed(&a,&b));
}
static void test_drag(void) {
    Drag drag={0};
    o=(Overlay){.fb=memory+1};
    place(&o,0,0);
    assert(!drag_step(&drag,&o,30,1,11,18));
    assert(!drag_step(&drag,&o,100,1,31,18));
    assert(!drag_step(&drag,&o,700,1,102,18));
    assert(!drag_step(&drag,&o,800,2,12,12));
    assert(!drag_step(&drag,&o,1200,2,12,12));
    assert(drag_step(&drag,&o,1220,2,554,166));
    assert(o.x+o.w==W && o.y+o.h==H);
    assert(drag_step(&drag,&o,1250,2,1,1));
    assert(o.x==0 && o.y==0);
    assert(!drag_step(&drag,&o,1270,-1,0,0));
    assert(!drag_step(&drag,&o,1300,3,330,90));
    assert(!drag_step(&drag,&o,2000,3,33,23));
}
static void test_scroll(void) {
    ui=(Screen){.tab=PROCESSES};
    for(int n=0;n<=NPROC;n++) {
        ui.procs.n=n;
        int last=n>TOP_N?n-TOP_N:0;
        scroll_at(&ui,1000,-1);
        assert(ui.offset==last);
        scroll_at(&ui,-1000,-1);
        assert(!ui.offset);
        tap_at(&ui,540,162);
        assert(ui.offset==last);
        tap_at(&ui,50,53);
        assert(!ui.offset);
    }
    scroll_at(&ui,3,-1);
    assert(ui.offset==3);
    tap_at(&ui,487,53);
    assert(ui.by_memory && !ui.offset);
    ui.tab=SYSTEM_PAGE;
    assert(scroll_at(&ui,1,-1) && ui.section==1);
    assert(scroll_at(&ui,1,-1) && ui.section==2);
    assert(!scroll_at(&ui,1,-1));
    tap_at(&ui,46,55);
    assert(ui.section==0);
}
static void test_motion(void) {
    Motion m={0};
    for(int t=10;t<2000;t+=17) assert(!motion_hold(&m,t,0,1));
    assert(!motion_hold(&m,2000,1,0));
    assert(motion_hold(&m,2020,1,1));
    for(int t=2050;t<2950;t+=50) assert(motion_hold(&m,t,1,1));
    for(int t=2950;t<3250;t+=17) assert(motion_hold(&m,t,0,1));
    assert(motion_hold(&m,3300,0,0));
    assert(motion_hold(&m,3450,0,0));
    assert(motion_hold(&m,3770,0,1)); // late launcher flip after a pause
    assert(!motion_hold(&m,3900,0,0));
    assert(motion_hold(&m,4000,1,1));
    assert(motion_hold(&m,4050,0,0));
    assert(!motion_hold(&m,4250,0,0)); // a tap needs no long delay
    assert(motion_hold(&m,4500,1,1));
    for (int t=4550;t<5550;t+=17) assert(motion_hold(&m,t,0,1));
    assert(!motion_hold(&m,5700,0,1)); // video must not suppress indefinitely
}
int main(void) {
    test_cadence();
    test_motion();
    test_metrics();
    test_layer();
    test_fling();
    test_strips();
    test_ui();
    test_sensors();
    test_power_model();
    test_scroll();
    test_drag();
    puts("OK: rates, counters, /proc parsing, sorting, history, 476000 touch targets, two pages, 8 panel layouts and restoration");
    return 0;
}
