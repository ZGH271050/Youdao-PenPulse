// Read-only test. Compare which page is active with the time a small
// patch on that page changes. Prints event times and counts, no pixels.
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <fcntl.h>
#include <time.h>
#include <unistd.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <sys/mman.h>
#include <sys/ioctl.h>

static long long us(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC,&t);
    return (long long)t.tv_sec*1000000+t.tv_nsec/1000;
}
int main(int argc,char **argv){
    int compact=argc>1 && !strcmp(argv[1],"compact");
    int fd=open("/dev/fb0",O_RDONLY);
    int touch=open("/dev/input/event2",O_RDONLY|O_NONBLOCK);
    struct fb_var_screeninfo v;
    if(fd<0 || ioctl(fd,FBIOGET_VSCREENINFO,&v)<0 || v.yres_virtual!=1120 || v.xres_virtual!=172) return 2;
    volatile uint32_t *fb=mmap(NULL,770560,PROT_READ,MAP_SHARED,fd,0);
    if(fb==MAP_FAILED)return 3;
    uint64_t prev[2][2]={{0}};
    int lead=0,was=-1,pressed=-1,visible=-1;
    long long began=us();
    while (us()-began<5200000) {
        unsigned char keys[64]={0};
        int down=ioctl(touch,EVIOCGKEY(sizeof keys),keys)<0?-1:!!(keys[BTN_TOUCH/8]&(1u<<(BTN_TOUCH%8)));
        ioctl(fd,FBIOGET_VSCREENINFO,&v);
        unsigned mask=0;
        for(int p=0;p<=1;p++)for(int side=0;side<=1;side++){
            uint64_t hash=0;
            for(int i=0;i<10;i++){
                int x=side?554-i*23:6+i*23;
                int y=20+i*13;
                hash=hash*31+fb[(559-x+p*560)*172+y];
            }
            if(hash!=prev[p][side]) mask|=1<<(p*2+side);
            prev[p][side]=hash;
        }
        int page=!!v.yoffset;
        // Bottom right compact panel: two solid strips above/below the text.
        // Detailed panel: the divider. Record only counts, never content.
        int marks=0;
        if (compact) {
            for (int x=400;x<544;x+=12) {
                if ((fb[(559-x+page*560)*172+126]&0xffffff)==0x0c1621) marks++;
                if ((fb[(559-x+page*560)*172+161]&0xffffff)==0x0c1621) marks++;
            }
        } else {
            for (int x=336;x<545;x+=19)
                if ((fb[(559-x+page*560)*172+139]&0xffffff)==0x263545) marks++;
        }
        int shown=marks>=(compact?20:8);
        if (mask || page!=was || pressed!=down || visible!=shown) {
            printf("%lld %d %d %d %d\n",us()-began,page,mask,down,shown);
            visible=shown;
            was=page;pressed=down;
            if (++lead>3500)break;
        }
        usleep(350);
    }
    return 0;
}
