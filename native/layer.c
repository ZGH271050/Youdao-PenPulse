#include <string.h>
#include "layer.h"
#if defined(__arm__) && defined(__ARM_NEON)
#include <arm_neon.h>
#endif

static uint32_t *row_at(Overlay *o,int page,int x) {
    return o->fb+page*PAGE+(W-1-o->x-x)*STRIDE+o->y;
}

void place(Overlay *o,int corner,int detail) {
    erase(o);
    o->w=panel_width(detail);
    o->h=panel_height(detail);
    o->x=(corner&1)?W-o->w-4:4;
    o->y=(corner&2)?H-o->h-6:4;
}

void prepare(Overlay *o,const Reading *r,int detail) {
    int w=o->w,h=o->h;
    memset(o->temp,0,(size_t)w*h*4);
    panel((Surface){o->temp,w,h},0,0,r,detail);
    for (int x=0;x<w;x++) {
        uint32_t *s=o->stamp+x*h;
        for (int y=0;y<h;y++) s[y]=o->temp[y*w+x];
        // The rounded panel has one contiguous opaque span in each column.
        int a=0,b=h;
        while (a<b && !s[a]) a++;
        while (b>a && !s[b-1]) b--;
        o->first[x]=a;
        o->count[x]=b-a;
    }
    o->layers[0].dirty=o->layers[1].dirty=1;
}

// Measured on CV1826: the libc copy of a 47-pixel row uses very slow byte
// loads on the device mapping. Keep the two heights divisible by eight
// and use consecutive 64-byte transfers. The fallback supports host tests.
static inline void copy_row(uint32_t *d,const uint32_t *s,int height) {
#if defined(__arm__) && defined(__ARM_NEON)
    for (;height>=16;height-=16,d+=16,s+=16) {
        __asm__ volatile ("vldmia %0, {d0-d7}\n\tvstmia %1, {d0-d7}"
                          : : "r"(s),"r"(d)
                          : "d0","d1","d2","d3","d4","d5","d6","d7","memory");
    }
    if (height>=8) {
        __asm__ volatile ("vldmia %0, {d0-d3}\n\tvstmia %1, {d0-d3}"
                          : : "r"(s),"r"(d) : "d0","d1","d2","d3","memory");
        height-=8;
        d+=8;
        s+=8;
    }
    for (int i=0;i<height;i++) d[i]=s[i];
#else
    memcpy(d,s,(size_t)height*4);
#endif
}
static void remember_background(Overlay *o,int page) {
    Layer *l=&o->layers[page];
    const Layer *other=&o->layers[1-page];
    int i=0,n=o->w*o->h;
#if defined(__arm__) && defined(__ARM_NEON)
    if (l->active && other->active) {
        for (;i+4<=n;i+=4) {
            uint32x4_t old=vld1q_u32(o->temp+i);
            uint32x4_t same=vceqq_u32(old,vld1q_u32(l->last+i));
            uint32x4_t copied=vceqq_u32(old,vld1q_u32(other->last+i));
            uint32x4_t bg=vbslq_u32(copied,vld1q_u32(other->under+i),old);
            vst1q_u32(l->under+i,vbslq_u32(same,vld1q_u32(l->under+i),bg));
        }
    }
#endif
    for (;i<n;i++) {
        uint32_t old=o->temp[i];
        if (!l->active || old!=l->last[i])
            l->under[i]=(other->active && old==other->last[i])?other->under[i]:old;
    }
    if (!l->active || l->dirty) memcpy(l->last,o->stamp,(size_t)n*4);
}
void erase(Overlay *o) {
    for(int p=0;p<2;p++) {
        Layer *l=&o->layers[p];
        if (!l->active) continue;
        // Only touch pixels the new app hasn't redrawn. In particular, never
        // write an entire old rectangle over a page during a transition.
        for (int x=0;x<o->w;x++) {
            volatile uint32_t *row=row_at(o,p,x);
            for (int y=0;y<o->h;y++) {
                int i=x*o->h+y;
                if (o->stamp[i] && row[y]==l->last[i]) row[y]=l->under[i];
            }
        }
        l->active=l->dirty=0;
    }
}
static inline int differs(Overlay *o,int page,int x,int y) {
    const volatile uint32_t *row=row_at(o,page,x);
    return row[y]!=o->layers[page].last[x*o->h+y];
}

int layer_changed(Overlay *o,int page) {
    Layer *l=&o->layers[page];
    if (l->active) {
        // A compositor may finish a strip after the rest has been repaired.
        // Cover both ends and cycle all four outer rows, even on a still page.
        unsigned step=l->probe++;
        int edge=step&3, mid=o->h/2;
        if (differs(o,page,0,mid) || differs(o,page,o->w-1,mid) ||
            differs(o,page,o->w/3,edge) || differs(o,page,o->w*2/3,o->h-1-edge))
            return 1;
        int phase=step%29;
        int y=(step/29+phase*7)%o->h;
        for (int x=8+phase;x<o->w-8;x+=29) {
            if (differs(o,page,x,y)) return 1;
            y+=11;
            if (y>=o->h) y-=o->h;
        }
    }
    return 0;
}
void paint(Overlay *o,int page,int changed) {
    Layer *l=&o->layers[page];
    if (l->active && !changed && !l->dirty) return;
    for(int x=0;x<o->w;x++)
        copy_row(o->temp+x*o->h,row_at(o,page,x),o->h);
    // Put the cached pixels on the page before doing any bookkeeping.
    for(int x=0;x<o->w;x++) {
        int a=o->first[x];
        copy_row(row_at(o,page,x)+a,o->stamp+x*o->h+a,o->count[x]);
    }
    remember_background(o,page);
    l->active=1;
    l->dirty=0;
}

// Keep each page ready for presentation. Waiting for the pan ioctl to
// identify the newly visible page loses most of a frame during a fling.
int probe_pages(Overlay *o,int full) {
    int updated=0;
    for (int p=0;p<2;p++) {
        Layer *l=&o->layers[p];
        // A full redraw covers the middle. Reserve the wider scan for
        // verifying partial writes, idle polling and changes to the data.
        int changed=full?layer_changed(o,p):
            l->active && differs(o,p,o->w/2,o->h/2);
        if (changed) updated|=1<<p;
        if (changed || !l->active || l->dirty) paint(o,p,changed);
    }
    return updated;
}
int sync_pages(Overlay *o) { return probe_pages(o,1); }
