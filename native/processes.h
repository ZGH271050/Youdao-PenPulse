#pragma once
#include <stdint.h>

#define NPROC 192
#define TOP_N 4
typedef struct {
    uint64_t ticks, start;
    uint32_t pid, rss_kib;
    int cpu;
    unsigned threads;
    char state;
    char name[24];
} Process;

typedef struct {
    Process items[NPROC];
    int n, valid;
    uint64_t total;
} ProcessList;
int parse_stat(const char *line,Process *out,int page_kib);
void read_processes(ProcessList *out);
void order_processes(ProcessList *out,int memory);
