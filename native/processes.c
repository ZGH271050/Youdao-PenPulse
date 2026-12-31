#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <dirent.h>
#include <fcntl.h>
#include "processes.h"

// stat field 2 is wrapped in parentheses and may itself contain ')' or spaces.
int parse_stat(const char *line,Process *out,int page_kib) {
    const char *begin=strchr(line,'('),*end=strrchr(line,')');
    if (!begin || !end || begin>=end || end[1]!=' ') return 0;
    *out=(Process){.pid=(uint32_t)strtoul(line,NULL,10),.cpu=-1};
    if (!out->pid || page_kib<=0) return 0;
    unsigned n=(unsigned)(end-begin-1);
    if (n>=sizeof(out->name)) n=sizeof(out->name)-1;
    for(unsigned i=0;i<n;i++) {
        unsigned char c=begin[1+i];
        out->name[i]=(c>=32 && c<127)?(char)c:'?';
    }
    const char *p=end+2;
    for(int field=3;field<=24;field++) {
        while (*p==' ') p++;
        if (!*p || *p=='\n') return 0;
        if (field==3) out->state=*p;
        if (field==14 || field==15 || field==20 || field==22 || field==24) {
            char *tail;
            unsigned long long v=strtoull(p,&tail,10);
            if (tail==p || (*tail && *tail!=' ' && *tail!='\n') || *p=='-') return 0;
            if (field==20) out->threads=(unsigned)v;
            else if (field==22) out->start=v;
            else if (field==24) out->rss_kib=(uint32_t)(v*page_kib);
            else out->ticks+=v;
        }
        if (field!=24) {
            p=strchr(p,' ');
            if (!p) return 0;
        }
    }
    return 1;
}

static int by_cpu(const void *a,const void *b) {
    const Process *x=a,*y=b;
    if (x->cpu!=y->cpu) return y->cpu-x->cpu;
    if (x->rss_kib!=y->rss_kib) return x->rss_kib>y->rss_kib?-1:1;
    return (int)x->pid-(int)y->pid;
}
static int by_ram(const void *a,const void *b) {
    const Process *x=a,*y=b;
    if (x->rss_kib!=y->rss_kib) return x->rss_kib>y->rss_kib?-1:1;
    return by_cpu(a,b);
}
void order_processes(ProcessList *out,int memory) {
    qsort(out->items,(size_t)out->n,sizeof(Process),memory?by_ram:by_cpu);
}

#ifndef OFFLINE_TEST
static int load(const char *path,char *s,size_t sz) {
    int f=open(path,O_RDONLY|O_CLOEXEC);
    if (f<0) return 0;
    ssize_t n=read(f,s,sz-1);
    close(f);
    if (n<=0) return 0;
    s[n]=0;
    return 1;
}
void read_processes(ProcessList *out) {
    ProcessList next={0};
    char b[1024],path[64];
    unsigned long long t[8];
    if (!load("/proc/stat",b,sizeof b) ||
        sscanf(b,"cpu %llu %llu %llu %llu %llu %llu %llu %llu",
               t,t+1,t+2,t+3,t+4,t+5,t+6,t+7)!=8) {*out=next;return;}
    for(int i=0;i<8;i++) next.total+=t[i];
    DIR *d=opendir("/proc");
    if (!d) {*out=(ProcessList){0};return;}
    next.valid=out->total>0 && next.total>out->total;
    int page_kib=(int)sysconf(_SC_PAGESIZE)/1024;
    struct dirent *e;
    while (next.n<NPROC && (e=readdir(d))) {
        if (e->d_name[0]<'0' || e->d_name[0]>'9') continue;
        snprintf(path,sizeof path,"/proc/%.12s/stat",e->d_name);
        Process *p=&next.items[next.n];
        if (!load(path,b,sizeof b) || !parse_stat(b,p,page_kib)) continue;
        if (next.valid) {
            for(int i=0;i<out->n;i++) {
                const Process *q=&out->items[i];
                if (p->pid!=q->pid || p->start!=q->start || p->ticks<q->ticks) continue;
                uint64_t elapsed=next.total-out->total;
                uint64_t pct=((p->ticks-q->ticks)*100+elapsed/2)/elapsed;
                p->cpu=pct>100?100:(int)pct;
                break;
            }
        }
        next.n++;
    }
    closedir(d);
    *out=next;
}
#endif
