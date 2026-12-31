#pragma once
#include "layer.h"

typedef struct {
    int phase, id, start_x, start_y, dx, dy;
    uint32_t since, polled;
} Drag;

static inline int clamp_pos(int n,int limit) {
    return n<0?0:n>limit?limit:n;
}
static inline void move_panel(Overlay *o,int x,int y) {
    x=clamp_pos(x,W-o->w);
    y=clamp_pos(y,H-o->h);
    if (x==o->x && y==o->y) return;
    erase(o);
    o->x=x;
    o->y=y;
}

// Only a single stationary contact that started inside the panel can arm it.
// Outside contacts and swipes are ignored until the next touch.
static inline int drag_step(Drag *d,Overlay *o,uint32_t now,int id,int x,int y) {
    if (id<0) {d->phase=0;return 0;}
    if (d->phase && d->id!=id) d->phase=0;
    if (!d->phase) {
        d->id=id;d->start_x=x;d->start_y=y;d->since=now;
        d->dx=x-o->x;d->dy=y-o->y;
        d->phase=d->dx>=0 && d->dx<o->w && d->dy>=0 && d->dy<o->h?1:-1;
    }
    if (d->phase==1) {
        if (now-d->since>=400) d->phase=2;
        else if (x-d->start_x>9 || d->start_x-x>9 ||
                 y-d->start_y>9 || d->start_y-y>9) d->phase=-1;
    }
    if (d->phase!=2) return 0;
    int ox=o->x,oy=o->y;
    move_panel(o,x-d->dx,y-d->dy);
    return ox!=o->x || oy!=o->y;
}
