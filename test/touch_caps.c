#include <linux/input.h>
#include <stdio.h>
#include <fcntl.h>
#include <sys/ioctl.h>
int main(void) {
    int fd=open("/dev/input/event2",O_RDONLY|O_NONBLOCK);
    if(fd<0) return 1;
    for(int i=ABS_MT_POSITION_X;i<=ABS_MT_POSITION_Y;i++) {
        struct input_absinfo a;
        int v[2]={i,0};
        if(ioctl(fd,EVIOCGABS(i),&a)<0) return 2;
        printf("axis=%d min=%d max=%d slotQuery=%d\n",i,a.minimum,a.maximum,ioctl(fd,EVIOCGMTSLOTS(sizeof v),v));
    }
    return 0;
}
