#include <stdint.h>
#include <string.h>
#include <math.h>
#include <jsmodules/JSCModuleExtension.h>
#include "screen.h"

static Screen ui;
static Counters counters;
static SensorState sensors;
static Control *control;
static uint32_t opening;
static uint32_t process_time;
static int initialized;

static void state_init(void) {
    if (initialized) return;
    initialized=1;
    control=open_control(NULL);
    ui.options=control?control->options:PP_DEFAULTS;
    if (control && !alive(control->worker,ticks())) control->options&=~PP_ON;
    if (control) ui.options=control->options;
}
static void sync_panel(uint32_t now) {
    if (!control) return;
    control->foreground=now;
    if (control->error) {
        ui.error=control->error;
        control->error=0;
    }
    if (control->options&PP_ON) {
        if (alive(control->worker,now)) opening=0;
        else if (!alive(opening,now)) {
            control->options&=~PP_ON;
            ui.error=1;
        }
    }
    ui.options=control->options;
    ui.position=control->position;
}

static void update_options(int action) {
    if (!control) {
        ui.options&=~PP_ON;
        ui.error=1;
        return;
    }
    if (!ui.position) control->position=0;
    control->options=ui.options;
    if (action!=TOGGLE) return;
    if (ui.options&PP_ON) {
        opening=ticks();
        int rc=start_panel(control);
        if (rc) {
            opening=0;
            ui.error=rc;
            control->options&=~PP_ON;
            ui.options=control->options;
        }
    } else opening=0;
}

static JSValue render(JSContext *ctx,JSValueConst self,int argc,JSValueConst *args) {
    (void)self;
    int command=0,x=0,y=0;
    if (argc<2 || JS_ToInt32(ctx,&command,args[1])) return JS_EXCEPTION;
    state_init();
    if (command==2) {
        if (control) control->foreground=0;
        counters=(Counters){0};
        sensors=(SensorState){0};
        return JS_UNDEFINED;
    }
    size_t size=0;
    uint8_t *buf=JS_GetArrayBuffer(ctx,&size,args[0]);
    if (!buf || size<W*H*4) return JS_ThrowTypeError(ctx,"Invalid 560x170 image");
    uint32_t now=ticks();
    Reading was=ui.value;
    int old_error=ui.error;
    unsigned previous_options=ui.options;
    sync_panel(now);
    int old_tab=ui.tab;
    int old_offset=ui.offset;
    if (command==5 && argc>=4) {
        if (JS_ToInt32(ctx,&x,args[2]) || JS_ToInt32(ctx,&y,args[3])) return JS_EXCEPTION;
        if (!scroll_at(&ui,x,y)) return JS_NewInt32(ctx,2|((ui.options&PP_SLOW)?4:0));
    }
    if (command==1 && argc>=4) {
        if (JS_ToInt32(ctx,&x,args[2]) || JS_ToInt32(ctx,&y,args[3])) return JS_EXCEPTION;
        int action=tap_at(&ui,x,y);
        if (action==LEAVE) return JS_NewInt32(ctx,1);
        if (action==CHANGE_OPTIONS || action==TOGGLE) update_options(action);
    } else if (command==4 && argc>=3) {
        if (JS_ToInt32(ctx,&x,args[2])) return JS_EXCEPTION;
        int t=ui.tab+(x<0?1:-1);
        if (t>=0 && t<TAB_COUNT) ui.tab=t;
    } else if (command==3) {
        ui.offset=ui.section=0;
        ui.tab=ui.error?PREFERENCES:OVERVIEW;
        counters=(Counters){0};
        if (control) import_history(&ui,control,now);
    }
    if (!counters.at || (command==0 && now-ui.now>=250)) {
        Reading r;
        sample(&r,&counters,SAMPLE_FULL);
        read_sensors(&ui.sensors,&sensors,&r,now);
        if (command==3 && r.cpu<0 && ui.count && now-ui.now<2400) {
            // Show the last valid CPU while waiting for a second /proc/stat
            // sample, but do not count it twice in the recent history.
            r.cpu=ui.value.cpu;
            ui.value=r;
        } else push_sample(&ui,r,now);
    }
    int skip=0;
    if (ui.tab==PROCESSES) {
        if (old_tab!=ui.tab) {
            ui.offset=0;
            ui.procs=(ProcessList){0};
        }
        // Freeze the snapshot below the first row so rankings cannot jump
        // mid-gesture. Rebase CPU deltas on return to live mode.
        if (ui.offset) skip=1;
        else if (old_tab!=ui.tab || old_offset || (command==0 && now-process_time>=350)) {
            read_processes(&ui.procs);
            process_time=now;
        }
        if (!ui.offset) order_processes(&ui.procs,ui.by_memory);
    } else if (ui.tab==PREFERENCES) {
        skip=!panel_watts_changed(&was,&ui.value) &&
            was.power_est==ui.value.power_est && was.cpu==ui.value.cpu && was.memory==ui.value.memory && was.soc==ui.value.soc &&
            (!(ui.options&PP_DETAIL) || (was.down==ui.value.down && was.up==ui.value.up && was.battery==ui.value.battery));
    }
    // Bit 2 tells the page to use the same period as the floating panel.
    int period=(ui.options&PP_SLOW)?4:0;
    if (command==0 && skip && ui.options==previous_options && old_error==ui.error)
        return JS_NewInt32(ctx,period|2);
    draw_screen((Surface){(uint32_t *)buf,W,H},&ui);
    return JS_NewInt32(ctx,period|(ui.tab==PROCESSES?8:ui.tab==SYSTEM_PAGE?16:0));
}

static int init_module(JSContext *ctx,JSModuleDef *m) {
    return JS_SetModuleExport(ctx,m,"default",JS_NewCFunction(ctx,render,"render",4));
}
static JSModuleDef *load_module(JSContext *ctx,const char *name) {
    JSModuleDef *m=JS_NewCModule(ctx,name,init_module);
    if (m) JS_AddModuleExport(ctx,m,"default");
    return m;
}
__attribute__((visibility("default"))) void custom_init_jsapis(void) {
    registerCModuleLoader("penpulse",load_module);
}
