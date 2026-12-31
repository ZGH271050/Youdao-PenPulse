#define _GNU_SOURCE
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <time.h>
#include <fcntl.h>
#include <dirent.h>
#include <errno.h>
#include <unistd.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <sys/prctl.h>
#include "draw.h"
#include "control.h"

#include "layer.h"
#include "motion.h"
#include "cadence.h"
#include "sensors.h"
#include "drag.h"

static uint64_t boot_us(void) {
    struct timespec ts;
    clock_gettime(CLOCK_BOOTTIME,&ts);
    return (uint64_t)ts.tv_sec*1000000+ts.tv_nsec/1000;
}

static Overlay overlay;
static volatile sig_atomic_t stop=0;
static void on_exit_signal(int sig) { (void)sig; stop=1; }

static void detach_files(void) {
    DIR *d=opendir("/proc/self/fd");
    if (d) {
        struct dirent *e;
        while ((e=readdir(d))) {
            int n=atoi(e->d_name);
            if (n>=3 && n!=dirfd(d)) close(n);
        }
        closedir(d);
    }
    int nullfd=open("/dev/null",O_RDWR);
    if (nullfd>=0) {
        for (int i=0;i<3;i++) dup2(nullfd,i);
        if (nullfd>2) close(nullfd);
    }
    chdir("/");
}

static int backlight_off(void) {
    char s[16]={0};
    int f=open("/sys/class/backlight/backlight/actual_brightness",O_RDONLY);
    if (f<0) return 0;
    ssize_t n=read(f,s,sizeof s-1);
    close(f);
    return n>0 && atoi(s)==0;
}

static int contact_device(void) {
    int fd=open("/dev/input/event2",O_RDONLY|O_NONBLOCK|O_CLOEXEC);
    char name[64]={0};
    if (fd>=0 && (ioctl(fd,EVIOCGNAME(sizeof name),name)<0 || strcmp(name,"axs_ts"))) {
        close(fd);
        return -1;
    }
    return fd;
}

static int contact_down(int fd) {
    unsigned char keys[BTN_TOUCH/8+1]={0};
    return fd>=0 && ioctl(fd,EVIOCGKEY(sizeof keys),keys)>=0 &&
           (keys[BTN_TOUCH/8] & (1u<<(BTN_TOUCH%8)));
}

static int slot0(int fd,int code) {
    int values[2]={code,-1};
    return ioctl(fd,EVIOCGMTSLOTS(sizeof values),values)<0?-1:values[1];
}
static void poll_drag(int fd,Drag *d,uint32_t now,Control *c) {
    if (fd<0 || now-d->polled<(d->phase==2?16u:24u)) return;
    d->polled=now;
    int id=slot0(fd,ABS_MT_TRACKING_ID);
    int x=0,y=0;
    if (id>=0 && (d->phase!=-1 || id!=d->id)) {
        // axs_ts reports the actual landscape coordinates even though
        // its declared ABS maxima are swapped. Never grab the device.
        x=slot0(fd,ABS_MT_POSITION_X);
        y=slot0(fd,ABS_MT_POSITION_Y);
        if ((unsigned)x>=W || (unsigned)y>=H) {d->phase=-1;d->id=id;return;}
    }
    if (drag_step(d,&overlay,now,id,x,y))
        c->position=1u+((unsigned)overlay.y<<16)+(unsigned)overlay.x;
}

static int monitor(Control *c,const char *asset) {
    int fd=open("/dev/fb0",O_RDWR|O_CLOEXEC);
    if (fd<0) return 10;
    struct fb_fix_screeninfo fix;
    struct fb_var_screeninfo var;
    if (ioctl(fd,FBIOGET_FSCREENINFO,&fix)<0 || ioctl(fd,FBIOGET_VSCREENINFO,&var)<0 ||
        var.bits_per_pixel!=32 || var.xres_virtual!=STRIDE || var.yres!=W ||
        var.yres_virtual!=W*2 || var.xres<H || fix.line_length!=STRIDE*4 ||
        fix.smem_len<PAGE*8 || var.red.offset!=16 || var.blue.offset!=0 ||
        var.green.offset!=8 || var.xoffset) { close(fd);return 11; }
    overlay.fb=mmap(NULL,PAGE*8,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);
    if (overlay.fb==MAP_FAILED) {close(fd);return 12;}
    Counters prev={0};
    Reading r={0};
    uint32_t last=0, check=0, flags=0, flip=0;
    int was_visible=0, last_page=-1, asleep=0, failures=0, input=-1;
    Motion motion={0};
    int pending=0;
    Cadence cadence={0};
    Drag drag={0};
    SensorState power_state={0};
    Sensors power={0};
    while (!stop && c->magic==PP_MAGIC) {
        unsigned next=c->options;
        if (!(next&PP_ON)) {
            // Stop advertising a live worker before committing to shutdown.
            c->worker=0;
            __atomic_thread_fence(__ATOMIC_SEQ_CST);
            next=c->options;
            if (!(next&PP_ON)) break;
        }
        uint64_t us=boot_us();
        uint32_t now=(uint32_t)(us/1000);
        if (!c->worker || now-c->worker>=120) c->worker=now;
        if (!check || now-check>=900) {
            if (asset && access(asset,F_OK)) break;
            asleep=backlight_off();
            check=now;
        }
        int visible=!alive(c->foreground,now) && !asleep;
        if (!visible) {
            if (was_visible) {
                erase(&overlay);prev=(Counters){0};last=0;
                if (input>=0) close(input);
                input=-1;
                last_page=-1;
                motion=(Motion){0};
            }
            was_visible=0;
            usleep(asleep?280000:70000);
            continue;
        }
        int refresh=pending;
        if (!was_visible || flags!=next) {
            flags=next;
            cadence=(Cadence){0};
            pending=failures=0;
            last_page=-1;
            if (input>=0) close(input);
            input=((flags&PP_ALWAYS) && !(flags&PP_DRAG))?-1:contact_device();
            drag=(Drag){0};
            power_state=(SensorState){0};
            motion=(Motion){0};
            place(&overlay,PP_CORNER(flags),flags&PP_DETAIL);
            unsigned pos=c->position;
            if (pos) move_panel(&overlay,(pos-1)&65535,(pos-1)>>16);
            was_visible=1;
            refresh=1;
        }
        if (flags&PP_DRAG) poll_drag(input,&drag,now,c);
        uint32_t period=prev.at && prev.total && r.cpu<0?330:(flags&PP_SLOW?2000:1000);
        // Avoid reading sysfs near a predicted frame. Limit postponement
        // to 20 ms, even if the application keeps animating.
        uint64_t age=us-cadence.changed;
        int busy=cadence.rapid && age>=12000 && age<20000 && now-last<period+20;
        if (!last || (now-last>=period && !busy)) {
            Reading old=r;
            sample(&r,&prev,(flags&PP_DETAIL)?SAMPLE_DETAIL:SAMPLE_COMPACT);
            read_power(&power,&power_state,&r,now);
            if (r.cpu>=0) {
                uint32_t k=__atomic_load_n(&c->written,__ATOMIC_RELAXED);
                c->history[k%PP_HISTORY]=(Record){now,r.cpu,r.memory,r.soc,r.battery};
                __atomic_store_n(&c->written,k+1,__ATOMIC_RELEASE);
            }
            if (!last || panel_watts_changed(&old,&r) ||
                old.power_est!=r.power_est || old.cpu!=r.cpu || old.memory!=r.memory ||
                old.soc!=r.soc || ((flags&PP_DETAIL) && (old.down!=r.down ||
                old.up!=r.up || old.battery!=r.battery))) refresh=1;
            last=now;
            us=boot_us();
        }
        // An app renders into the next page before asking the display to
        // flip. Repair that page in advance. This path is independent of
        // the finger state and never hides the overlay during a gesture.
        if ((flags&PP_ALWAYS) || drag.phase==2) {
            if (drag.phase==2) {
                if (motion.hidden) refresh=1;
                motion=(Motion){0};
                last_page=-1;
            }
            if (refresh) prepare(&overlay,&r,flags&PP_DETAIL);
            int repaired=probe_pages(&overlay,full_probe(&cadence,us,refresh));
            if (repaired) note_repair(&cadence,us);
            usleep(next_probe(&cadence,us));
            continue;
        }
        if (ioctl(fd,FBIOGET_VSCREENINFO,&var)<0 || (var.yoffset && var.yoffset!=W)) {
            pending=refresh;
            if (++failures>10) break;
            usleep(60000);
            continue;
        }
        failures=pending=0;
        int page=var.yoffset?1:0;
        int flipped=last_page>=0 && page!=last_page;
        last_page=page;
        now=ticks();
        int hidden=motion.hidden;
        int changed=layer_changed(&overlay,page);
        if (motion_hold(&motion,now,contact_down(input),flipped||changed)) {
            if (!hidden) erase(&overlay);
            usleep(motion.down?21500:11500);
            continue;
        }
        if (hidden) refresh=1;
        if (refresh) prepare(&overlay,&r,flags&PP_DETAIL);
        paint(&overlay,page,changed);
        if (flipped || changed) flip=now;
        usleep(now-flip<300?4200:23000);
    }
    erase(&overlay);
    if (input>=0) close(input);
    munmap(overlay.fb,PAGE*8);
    close(fd);
    return failures>10?13:0;
}

#ifndef OVERLAY_TEST
int main(int argc,char **argv) {
    const char *asset=argc>0 && argv[0][0]=='/'?argv[0]:NULL;
    detach_files();
    prctl(PR_SET_NAME,"penpulse",0,0,0);
    signal(SIGTERM,on_exit_signal);
    signal(SIGINT,on_exit_signal);
    signal(SIGHUP,on_exit_signal);
    int lock;
    Control *c=open_control(&lock);
    if (!c) return 1;
    for (int attempts=0;flock(lock,LOCK_EX|LOCK_NB);attempts++) {
        if (attempts>=10 || errno!=EWOULDBLOCK) {close(lock);return 1;}
        usleep(10000);
    }
    c->worker=ticks();
    int err=monitor(c,asset);
    c->error=err;
    c->worker=0;
    if (err) c->options&=~PP_ON;
    close(lock);
    return err;
}
#endif
