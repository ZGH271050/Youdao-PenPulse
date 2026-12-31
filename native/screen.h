#pragma once
#include "draw.h"
#include "control.h"
#include "processes.h"
#include "sensors.h"
#define CAPACITY 64
enum { OVERVIEW, HISTORY, PROCESSES, SYSTEM_PAGE, PREFERENCES, TAB_COUNT };
typedef struct {
    Reading r;
    uint32_t at;
} Point;
typedef struct {int min,max,count,avg;} Stats;
typedef struct {
    int tab, metric, count, head;
    Point points[CAPACITY];
    Reading value;
    unsigned options,position;
    int error;
    uint32_t now;
    ProcessList procs;
    Sensors sensors;
    int by_memory,offset,section;
} Screen;
void push_sample(Screen *ui,Reading r,uint32_t when);
void import_history(Screen *ui,const Control *c,uint32_t now);
Stats stats(const Screen *ui,int metric,unsigned ms);
void draw_screen(Surface s,const Screen *ui);
enum { NO_ACTION, LEAVE, CHANGE_OPTIONS, TOGGLE };
int tap_at(Screen *ui,int x,int y);
int scroll_at(Screen *ui,int rows,int position);
