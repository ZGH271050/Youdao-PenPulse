#pragma once
#include <stdint.h>

// These are observed times between compositor writes on the S6 Pro.
// They are hints for scheduling probes, never a reason to skip a repair.
typedef struct {
    uint64_t changed, inspected;
    int rapid, verify;
} Cadence;

static inline void note_repair(Cadence *c,uint64_t now) {
    uint64_t gap=now-c->changed;
    // A second write a few hundred microseconds later belongs to the
    // same frame. Don't move the prediction or enter fast mode for it.
    if (!c->changed || gap>=5500) {
        c->rapid=c->changed && gap<35000;
        c->changed=now;
    }
    c->verify=1;
}
static inline unsigned next_probe(const Cadence *c,uint64_t now) {
    if (c->verify) return 240;
    uint64_t t=now-c->changed;
    // The launcher commits a final, delayed redraw after settling.
    if (c->rapid && t>=420000 && t<535000) return 1350;
    if (!c->changed || t>=280000) return 11500;
    if (t>=85000) return 4400;
    if (t<13000) {
        // Sleep between frames, with occasional checks for early writes.
        unsigned left=13000-t;
        unsigned limit=c->rapid && t>=9400?820:3200;
        return left>limit?limit:left<160?160:left;
    }
    if (t<18700) return c->rapid?130:550;
    if (c->rapid && t<25000) return 650;
    if (t>=30300 && t<35100) return c->rapid?300:1200;
    if (t>=48000 && t<55200) return 680;
    return c->rapid?1650:2850;
}

static inline int full_probe(Cadence *c,uint64_t now,int refresh) {
    if (!refresh && !c->verify && now-c->inspected<3700) return 0;
    c->inspected=now;
    c->verify=0;
    return 1;
}
