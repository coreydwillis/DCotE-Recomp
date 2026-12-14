// The movement of the mouse for the game (runtime/mouse_move.h)
#include "../../runtime/mouse_move.h"
#include <stdio.h>

static int failed;
static void check(int ok, const char *what) { if (!ok) { failed++; printf("FAILED: %s\n", what); } }

int main(void) {
    int x, y, sum = 0;
    // a mouse at 1000 reports a second, and the pointer 100 times a second: the game gets each count once
    MouseMove m = {0};
    for (uint32_t t = 0; t < 2000; t++) {
        mouse_move(&m, 1, 1, 3, 0, t, &x, &y); sum += x;
        if (t % 10 == 9) { mouse_move(&m, 0, 1, 12, 0, t, &x, &y); sum += x; }
    }
    check(sum == 6000, "all counts of a mouse, and not the pointer too");
    // then the trackpad
    check(mouse_move(&m, 0, 1, 5, -4, 2600, &x, &y) && x == 5 && y == -4, "the trackpad works after the mouse");
    // a trackpad alone, slowly
    MouseMove p = {0};
    for (int i = sum = 0; i < 100; i++) { mouse_move(&p, 0, 1, 0.25, 0, (uint32_t)i, &x, &y); sum += x; }
    check(sum == 25, "slow movement is not lost");
    // raw mouse input off: only the pointer
    MouseMove o = {0};
    check(!mouse_move(&o, 1, 0, 9, 9, 1, &x, &y) && !x && !y, "no counts with raw mouse input off");
    check(mouse_move(&o, 0, 0, 7, 0, 2, &x, &y) && x == 7, "the pointer with raw mouse input off");
    // the time wraps around
    MouseMove w = {0};
    mouse_move(&w, 1, 1, 1, 0, 0xFFFFFFF0u, &x, &y);
    check(!mouse_move(&w, 0, 1, 1, 0, 0x10u, &x, &y), "the same motion across the wrap of the clock");
    printf(failed ? "mouse: %d checks failed\n" : "mouse: passed\n", failed);
    return failed != 0;
}
