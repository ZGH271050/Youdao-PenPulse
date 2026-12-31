#include "draw.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    uint32_t code, offset;
    uint8_t w,h;
    int8_t left,top,advance;
} Glyph;

#ifdef PANEL_ONLY
#include "panel_font.h"
#else
#include "screen_font.h"
#endif

uint32_t mix(uint32_t a, uint32_t b, unsigned alpha) {
    if (alpha>=255) return 0xff000000u | b;
    unsigned beta=256-alpha;
    return 0xff000000u | ((((a&0xff00ff)*beta+(b&0xff00ff)*alpha)>>8)&0xff00ff)
                      | ((((a&0x00ff00)*beta+(b&0x00ff00)*alpha)>>8)&0x00ff00);
}

void alpha_pixel(Surface s,int x,int y,uint32_t color,unsigned alpha) {
    if (alpha && (unsigned)x<(unsigned)s.w && (unsigned)y<(unsigned)s.h) {
        uint32_t *p=&s.data[y*s.w+x];
        *p=mix(*p,color,alpha);
    }
}

static void shade(Surface s,int x,int y,float distance,float r,uint32_t color) {
    if (distance<r+.5f) {
        float k=r+.5f-distance;
        alpha_pixel(s,x,y,color,k>=1?255:(unsigned)(255*k));
    }
}

void box(Surface s,int x,int y,int w,int h,int radius,uint32_t color) {
    if (w<=0 || h<=0) return;
    if (radius>w/2) radius=w/2;
    if (radius>h/2) radius=h/2;
    for (int j=0;j<h;j++) {
        if ((unsigned)(y+j)>=(unsigned)s.h) continue;
        int edge=j<radius || j>=h-radius?radius:0;
        for (int i=edge;i<w-edge;i++)
            if ((unsigned)(x+i)<(unsigned)s.w) s.data[(y+j)*s.w+x+i]=0xff000000u|color;
        if (!edge) continue;
        float dy=(j<radius?radius-j:j-h+radius+1)-.5f;
        for(int i=0;i<radius;i++) {
            float dx=radius-i-.5f;
            float d=sqrtf(dx*dx+dy*dy);
            shade(s,x+i,y+j,d,radius,color);
            shade(s,x+w-1-i,y+j,d,radius,color);
        }
    }
}

void dot(Surface s,float x,float y,float radius,uint32_t color) {
    for (int j=(int)(y-radius-1);j<=y+radius+1;j++)
        for (int i=(int)(x-radius-1);i<=x+radius+1;i++)
            shade(s,i,j,sqrtf((i-x)*(i-x)+(j-y)*(j-y)),radius,color);
}

void line(Surface s,float ax,float ay,float bx,float by,float thickness,uint32_t color) {
    float dx=bx-ax,dy=by-ay,n=dx*dx+dy*dy;
    float r=thickness/2;
    if (n<.001f) {dot(s,ax,ay,r,color);return;}
    for(int j=(int)((ay<by?ay:by)-r-1);j<=(ay>by?ay:by)+r+1;j++)
        for(int i=(int)((ax<bx?ax:bx)-r-1);i<=(ax>bx?ax:bx)+r+1;i++) {
            float t=((i-ax)*dx+(j-ay)*dy)/n;
            t=t<0?0:(t>1?1:t);
            float x=i-ax-dx*t,y=j-ay-dy*t;
            shade(s,i,j,sqrtf(x*x+y*y),r,color);
        }
}

static const Glyph *lookup(int size,const char **str) {
    const unsigned char *p=(const unsigned char *)*str;
    unsigned u=*p++;
    if (u>=0xc0) {
        int n=u<0xe0?1:2;
        u &= n==1?31:15;
        while (n-- && (*p&0xc0)==0x80) u=(u<<6)|(*p++&63);
    }
    *str=(const char *)p;
    uint32_t code=size*65536u+u;
    int lo=0,hi=sizeof glyphs/sizeof*glyphs;
    while (lo<hi) {
        int m=(lo+hi)/2;
        if (glyphs[m].code==code) return glyphs+m;
        if (glyphs[m].code<code) lo=m+1;
        else hi=m;
    }
    return NULL;
}

int width(int size,const char *str) {
    int w=0;
    while (*str) {
        const Glyph *g=lookup(size,&str);
        if (g) w+=g->advance;
    }
    return w;
}

void text(Surface s,int x,int mid,int size,uint32_t color,const char *str) {
    int baseline=mid+(size*37+50)/100;
    while (*str) {
        const Glyph *g=lookup(size,&str);
        if (!g) continue;
        const uint8_t *m=glyph_data+g->offset;
        for (int j=0;j<g->h;j++) for (int i=0;i<g->w;i++)
            alpha_pixel(s,x+g->left+i,baseline+g->top+j,color,*m++);
        x+=g->advance;
    }
}
void center(Surface s,int x,int mid,int size,uint32_t color,const char *str) {
    text(s,x-width(size,str)/2,mid,size,color,str);
}
void right(Surface s,int x,int mid,int size,uint32_t color,const char *str) {
    text(s,x-width(size,str),mid,size,color,str);
}

void format_rate(char *dest,int64_t bytes) {
    if (bytes<0) strcpy(dest,"--");
    else if (bytes<1024) snprintf(dest,24,"%d B/s",(int)bytes);
    else if (bytes<1024*1024) snprintf(dest,24,"%.1f KB/s",bytes/1024.0);
    else snprintf(dest,24,"%.1f MB/s",bytes/1048576.0);
}

int panel_width(int detail) {return detail?PANEL_W:168;}
int panel_height(int detail) {return detail?PANEL_H:40;}

static void arrow(Surface s,int x,int y,int down,uint32_t color) {
    int v=down?1:-1;
    line(s,x,y-5*v,x,y+5*v,1.6f,color);
    line(s,x-3,y+2*v,x,y+5*v,1.6f,color);
    line(s,x+3,y+2*v,x,y+5*v,1.6f,color);
}

void panel(Surface s,int x,int y,const Reading *r,int detail) {
    char b[32];
    int w=panel_width(detail), h=panel_height(detail);
    box(s,x,y,w,h,8,0x425769);
    box(s,x+1,y+1,w-2,h-2,7,0x0c1621);
    const char *names[]={"CPU","RAM","温度","功耗"};
    const uint32_t accents[]={MINT,BLUE,GOLD,LILAC};
    int values[]={r->cpu,r->memory,r->soc,r->power_mw};
    if (!detail) {
        box(s,x+84,y+5,1,30,0,TRACK);
        box(s,x+7,y+20,w-14,1,0,TRACK);
    }
    const int edges[]={1,66,134,177,231};
    for (int i=0;i<4;i++) {
        int a=x+(detail?edges[i]+4:7+84*(i%2));
        int end=x+(detail?edges[i+1]-4:77+84*(i%2));
        int mid=y+(detail?12:11+19*(i/2));
        int v=values[i];
        if (i==3 && r->external==1) strcpy(b,"外接");
        else if (v<0) strcpy(b,"--");
        else if (i<2) snprintf(b,sizeof b,"%d%%",v);
        else if (i==2) snprintf(b,sizeof b,"%d°C",(v+5)/10);
        else snprintf(b,sizeof b,"%s%u.%uW",r->power_est?"~":"",
                      (unsigned)panel_tenths(v)/10,(unsigned)panel_tenths(v)%10);
        if (i<2 || !detail) {
            text(s,a,mid,12,accents[i],names[i]);
            right(s,end,mid,12,WHITE,b);
        } else center(s,(a+end)/2,mid,12,accents[i],b);
        if (detail && i<3) box(s,end+4,y+6,1,12,0,TRACK);
    }
    if (detail) {
        box(s,x+8,y+23,w-16,1,0,TRACK);
        arrow(s,x+12,y+34,1,MINT);
        format_rate(b,r->down);
        text(s,x+20,y+34,12,WHITE,b);
        arrow(s,x+95,y+34,0,BLUE);
        format_rate(b,r->up);
        text(s,x+103,y+34,12,WHITE,b);
        if (r->battery>=0) snprintf(b,sizeof b,"%d%%",r->battery);
        else strcpy(b,"--");
        right(s,x+w-8,y+34,12,LILAC,b);
        box(s,x+174,y+30,12,9,2,LILAC);
        box(s,x+187,y+32,2,5,1,LILAC);
        box(s,x+176,y+32,8,5,1,0x0c1621);
        if(r->battery>0) box(s,x+176,y+32,(r->battery*8+99)/100,5,0,LILAC);
    }
}
