#define _GNU_SOURCE
#include <fcntl.h>
#include <errno.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <unistd.h>
#include "control.h"
#include "metrics.h"

Control *open_control(int *fd) {
    struct stat st;
    if (mkdir(PP_DIR,0700)<0 && errno!=EEXIST) return NULL;
    if (lstat(PP_DIR,&st)<0 || !S_ISDIR(st.st_mode) || st.st_uid!=geteuid() || (st.st_mode&0077)) return NULL;
    int f=open(PP_STATE,O_CREAT|O_RDWR|O_CLOEXEC|O_NOFOLLOW,0600);
    if (f<0) return NULL;
    if (fstat(f,&st)<0 || !S_ISREG(st.st_mode) || ftruncate(f,sizeof(Control))) {
        close(f);
        return NULL;
    }
    Control *c=mmap(NULL,sizeof(Control),PROT_READ|PROT_WRITE,MAP_SHARED,f,0);
    if (c==MAP_FAILED) {close(f);return NULL;}
    if (c->magic!=PP_MAGIC) *c=(Control){.magic=PP_MAGIC,.options=PP_DEFAULTS};
    if (fd) *fd=f;
    else close(f);
    return c;
}
uint32_t ticks(void) {return (uint32_t)monotonic_ms();}
int alive(uint32_t stamp,uint32_t now) {
    int32_t age=(int32_t)(now-stamp);
    return stamp && age>=-50 && age<2800;
}

#ifndef PANEL_ONLY
#include <dlfcn.h>
#include <string.h>
#include <stdio.h>
#include <sys/wait.h>
#include <signal.h>
#include <limits.h>

// Executed only after the user turns the panel on. The helper lives in the
// package. Using the system's dynamic loader works on non-executable assets.
int start_panel(Control *c) {
    if (!c) return -1;
    if (alive(c->worker,ticks())) return 0;
    Dl_info info;
    char binary[PATH_MAX];
    if (!dladdr((void *)start_panel,&info) || !info.dli_fname) return -2;
    const char *p=strstr(info.dli_fname,"/libs/");
    if (!p || p-info.dli_fname>(int)sizeof(binary)-32) return -3;
    snprintf(binary,sizeof binary,"%.*s/assets/penpulse",(int)(p-info.dli_fname),info.dli_fname);
    if (access(binary,R_OK)) return -4;
    c->error=0;
    pid_t pid=fork();
    if (pid<0) return -5;
    if (!pid) {
        if (setsid()<0) _exit(1);
        pid_t detached=fork();
        if (detached<0) _exit(1);
        if (detached) _exit(0);
        char *argv[]={"/lib/ld-linux-armhf.so.3",binary,NULL};
        char *env[]={"LANG=C","PATH=/bin:/usr/bin",NULL};
        execve(argv[0],argv,env);
        _exit(127);
    }
    int status=0;
    while (waitpid(pid,&status,0)<0 && errno==EINTR) {}
    return status==0?0:-6;
}
#endif
