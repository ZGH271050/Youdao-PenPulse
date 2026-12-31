// Read-only timings of a panel sized patch on the S6 Pro. No framebuffer writes.
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <arm_neon.h>
#include <time.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
static uint32_t dst[232*48] __attribute__((aligned(64)));
static int64_t ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC,&ts);
    return (int64_t)ts.tv_sec*1000000000+ts.tv_nsec;
}
static __attribute__((noinline)) void read_rows(uint32_t *fb,int how,int h) {
    for (int x=0;x<232;x++) {
        uint32_t *s=fb+172*x,*d=dst+h*x;
        switch(how) {
        case 0:
            for (int i=0;i<h;i++) d[i]=((volatile uint32_t *)s)[i];
            break;
        case 1:
            memcpy(d,s,h*4);
            break;
        case 2:
            for(int i=0;i<h;i+=4) vst1q_u32(d+i,vld1q_u32(s+i));
            break;
        case 3:
            for(int i=0;i<h;i+=8) {
                uint32x4_t a=vld1q_u32(s+i);
                uint32x4_t b=vld1q_u32(s+i+4);
                vst1q_u32(d+i,a);vst1q_u32(d+i+4,b);
            }
            break;
        case 4:
            for(int i=0;i<h;i+=16) {
                uint32x4_t a=vld1q_u32(s+i);
                uint32x4_t b=vld1q_u32(s+i+4);
                uint32x4_t c=vld1q_u32(s+i+8);
                uint32x4_t e=vld1q_u32(s+i+12);
                vst1q_u32(d+i,a);vst1q_u32(d+i+4,b);vst1q_u32(d+i+8,c);vst1q_u32(d+i+12,e);
            }
            break;
        case 5:
            for (int i=0;i<h;i++) d[i]=s[i];
            break;
        case 6:
            for (int i=0;i<h;i+=16) {
                asm volatile("vldmia %0, {d0-d7}\n\tvstmia %1, {d0-d7}"::"r"(s+i),"r"(d+i):"d0","d1","d2","d3","d4","d5","d6","d7","memory");
            }
            break;
        }
    }
}
int main(void) {
    int fd=open("/dev/fb0",O_RDONLY);
    if (fd<0) return 1;
    uint32_t *s=mmap(NULL,770560,PROT_READ,MAP_SHARED,fd,0);
    if (s==MAP_FAILED) return 2;
    for (int round=0;round<2;round++) {
        for (int how=0;how<=6;how++) {
            int h=how==1?47:48;
            int64_t start=ns();
            uint32_t checksum=0;
            for(int n=0;n<30;n++) {
                read_rows(s+(round?119:4),how,h);
                checksum+=dst[n*127];
            }
            printf("offset=%3d impl=%d us=%.1f check=%x\n",round?119:4,how,(ns()-start)/30000.,checksum);
        }
    }
    munmap(s,770560);close(fd);
    return 0;
}
