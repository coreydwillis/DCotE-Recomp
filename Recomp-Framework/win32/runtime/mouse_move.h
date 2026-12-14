// Which movement of the mouse the game gets with raw mouse input (rt_enh.h). A mouse reports its own counts (GCMouse), and
// macOS also sends the movement of the pointer for the same motion. A trackpad has only the movement of the pointer.
// No use of the runtime, so linux/tests/mouse.c can test it alone.
#pragma once
#include <stdint.h>

#define MOUSE_COUNTS_MS 500u   // after counts, the movement of the pointer is the same motion for this long
typedef struct {
    double fx, fy;             // the rest below one count: slow movement is not lost
    uint32_t counts_at;        // the time of the last counts
    int counts_seen;
} MouseMove;

// Adds a movement. counts: 1 from the mouse itself, 0 of the pointer. Returns 1 when the game gets it, as whole counts.
static int mouse_move(MouseMove *m, int counts, int raw, double dx, double dy, uint32_t now_ms, int *ix, int *iy) {
    *ix = *iy = 0;
    if (counts) {
        if (!raw) return 0;
        m->counts_seen = 1;
        m->counts_at = now_ms;
    } else if (raw && m->counts_seen && now_ms - m->counts_at < MOUSE_COUNTS_MS) return 0;
    m->fx += dx; m->fy += dy;
    *ix = (int)m->fx; *iy = (int)m->fy;
    m->fx -= *ix; m->fy -= *iy;
    return 1;
}
