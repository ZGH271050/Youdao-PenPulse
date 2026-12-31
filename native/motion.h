#pragma once
#include <stdint.h>

// Input is a single contact bit and display page transitions. We never need
// the position of the user's finger or the contents of input events.
typedef struct {
    uint32_t release_at, last_frame;
    int down, hidden, frames;
} Motion;

static inline int motion_hold(Motion *m,uint32_t now,int pressed,int flip) {
    if (pressed && !m->down && !m->hidden) m->frames=0;
    if (m->down && !pressed) m->release_at=now;
    m->down=pressed;
    if (flip) {
        m->last_frame=now;
        if (pressed || (m->release_at && now-m->release_at<70))
            m->hidden=1;
        if (m->hidden && m->frames<4) m->frames++;
    }
    if (!m->hidden) return 0;
    // The S6 Pro launcher repaints once more about 820-870 ms after the
    // finger lifts, even though its scrolling appears to finish at ~350 ms.
    // Keep a single gap through that repaint. Short taps don't need the delay.
    uint32_t elapsed=now-m->release_at;
    if (!pressed && elapsed>=(m->frames>=4?910u:155u) &&
        (now-m->last_frame>=110 || elapsed>=1100)) {
        m->hidden=0;
        m->frames=0;
    }
    return m->hidden;
}
