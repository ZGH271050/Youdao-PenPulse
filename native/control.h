#pragma once
#include <stdint.h>
#include "metrics.h"
#define PP_ID "8001797697600126"
#define PP_DIR "/tmp/penpulse-" PP_ID
#define PP_STATE PP_DIR "/control"
#define PP_MAGIC 0x50500102u
#define PP_HISTORY 64
#define PP_ON 1u
#define PP_DETAIL 2u
#define PP_SLOW 4u
#define PP_ALWAYS 32u
#define PP_DRAG 64u
#define PP_POS(n) ((unsigned)(n)<<3)
#define PP_CORNER(bits) (((bits)>>3)&3u)
#define PP_DEFAULTS (PP_POS(1)|PP_ALWAYS|PP_SLOW)
typedef struct {
    uint32_t at;
    int32_t cpu,memory,soc,battery;
} Record;
typedef struct {
    uint32_t magic;
    volatile uint32_t options;
    volatile uint32_t foreground;
    volatile uint32_t worker;
    volatile int32_t error;
    // Only the worker publishes records. Release/acquire protects the cursor.
    uint32_t written;
    Record history[PP_HISTORY];
    // Appended for compatibility with the existing /tmp control file.
    volatile uint32_t position;
} Control;
Control *open_control(int *fd);
uint32_t ticks(void);
int alive(uint32_t stamp, uint32_t now);
int start_panel(Control *c);
