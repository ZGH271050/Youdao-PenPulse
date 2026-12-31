// Compact lower-right panel, both pages. No pan ioctl or output in the sample loop.
#define _GNU_SOURCE
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

enum { PAGE=172*560, LENGTH=5200000, CAP=16384 };
#ifndef PROBE_DELAY_US
#define PROBE_DELAY_US 350
#endif
static struct { unsigned at, bits; } changes[CAP];

static int64_t us(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC,&t);
    return (int64_t)t.tv_sec*1000000+t.tv_nsec/1000;
}

static int marked(const volatile uint32_t *p) {
    int n=0;
    for (int x=400;x<544;x+=12) {
        const volatile uint32_t *row=p+(559-x)*172;
        n+=(row[126]&0xffffff)==0x0c1621;
        n+=(row[161]&0xffffff)==0x0c1621;
    }
    return n>=20;
}

int main(void) {
    int fd=open("/dev/fb0",O_RDONLY), touch=open("/dev/input/event2",O_RDONLY|O_NONBLOCK);
    struct fb_var_screeninfo v;
    struct fb_fix_screeninfo f;
    if (fd<0 || touch<0 || ioctl(fd,FBIOGET_VSCREENINFO,&v)<0 ||
        ioctl(fd,FBIOGET_FSCREENINFO,&f)<0 || v.xres_virtual!=172 ||
        v.yres_virtual!=1120 || v.bits_per_pixel!=32 || f.line_length!=688 ||
        f.smem_len<PAGE*8) return 2;
    const volatile uint32_t *fb=mmap(NULL,PAGE*8,PROT_READ,MAP_SHARED,fd,0);
    if (fb==MAP_FAILED) return 3;
    unsigned n=0,prev=0,samples=0,worst=0;
    int64_t start=us();
    for (;;) {
        unsigned char keys[BTN_TOUCH/8+1]={0};
        if (ioctl(touch,EVIOCGKEY(sizeof keys),keys)<0) return 4;
        unsigned down=!!(keys[BTN_TOUCH/8]&(1u<<(BTN_TOUCH%8)));
        unsigned bits=marked(fb)|(marked(fb+PAGE)<<1)|(down<<2);
        unsigned at=(unsigned)(us()-start);
        if (samples && at-prev>worst) worst=at-prev;
        prev=at;
        samples++;
        if (!n || changes[n-1].bits!=bits || at>=LENGTH) {
            if (n>=CAP) return 5;
            changes[n].at=at;
            changes[n++].bits=bits;
        }
        if (at>=LENGTH) break;
        usleep(PROBE_DELAY_US);
    }
    printf("# samples=%u max_step_us=%u delay_us=%d  us page0 page1 down\n",samples,worst,PROBE_DELAY_US);
    for (unsigned i=0;i<n;i++) {
        unsigned b=changes[i].bits;
        printf("%u %u %u %u\n",changes[i].at,b&1,(b>>1)&1,b>>2);
    }
    return 0;
}
