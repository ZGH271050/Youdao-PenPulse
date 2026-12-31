#pragma once
#include <stdint.h>
#include "metrics.h"

#define W 560
#define H 170
#define PANEL_W 232
#define PANEL_H 48
#define BG     0x0b111a
#define CARD   0x151f2c
#define TRACK  0x263545
#define MUTED  0x97aabd
#define SOFT   0xc2d0de
#define WHITE  0xf3f7fc
#define MINT   0x4de5ba
#define BLUE   0x75b7ff
#define GOLD   0xffb565
#define LILAC  0xc6a2ff
#define BAD    0xff8079

typedef struct {
    uint32_t *data;
    int w, h;
} Surface;

void box(Surface s,int x,int y,int w,int h,int radius,uint32_t color);
void dot(Surface s,float x,float y,float radius,uint32_t color);
void line(Surface s,float ax,float ay,float bx,float by,float thickness,uint32_t color);
void text(Surface s,int x,int mid,int size,uint32_t color,const char *str);
int width(int size,const char *str);
void center(Surface s,int x,int mid,int size,uint32_t color,const char *str);
void right(Surface s,int x,int mid,int size,uint32_t color,const char *str);
uint32_t mix(uint32_t a,uint32_t b,unsigned alpha);
void alpha_pixel(Surface s,int x,int y,uint32_t color,unsigned alpha);
void format_rate(char *dest,int64_t bytes);
int panel_width(int detail);
int panel_height(int detail);
void panel(Surface s,int x,int y,const Reading *r,int detail);
