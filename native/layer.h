#pragma once
#include "draw.h"

// Two physical pages are rotated clockwise for the user. Cache the rotated
// patch, keeping the pixel rows consecutive just as they are in video RAM.
enum { STRIDE=172, PAGE=STRIDE*W, MAX_PIXELS=PANEL_W*PANEL_H };
typedef struct {
    int active,dirty;
    unsigned probe;
    uint32_t under[MAX_PIXELS];
    uint32_t last[MAX_PIXELS];
} Layer;

typedef struct {
    uint32_t *fb;
    int x,y,w,h;
    Layer layers[2];
    uint32_t stamp[MAX_PIXELS];
    uint32_t temp[MAX_PIXELS];
    uint8_t first[PANEL_W], count[PANEL_W];
} Overlay;

void place(Overlay *o,int corner,int detail);
void prepare(Overlay *o,const Reading *r,int detail);
int layer_changed(Overlay *o,int page);
void paint(Overlay *o,int page,int changed);
int sync_pages(Overlay *o);
int probe_pages(Overlay *o,int full);
void erase(Overlay *o);
