// The turn of the view (CoC-Recomp/look.h) with the game's own formula. A build once kept the frame time with Modern Mouse:
// the mouse and the right stick turned the view 60 times too slowly.
#include "../../../../CoC-Recomp/look.h"
#include <math.h>
#include <stdio.h>

static double turn(int modern, int sens, double slider, double fps, double counts) {   // degrees, over one second
    double base = slider * 400.0, sum = 0;
    for (int i = 0; i < (int)fps; i++) sum += counts / fps * look_scale(modern, sens, base) * base * look_time(modern, 1.0 / fps, 60.0);
    return sum * 180.0 / LOOK_PI;
}
int main(void) {
    static const double fps[] = {30, 60, 144, 240}, slider[] = {0.2, 1.0, 2.0};
    static const int sens[] = {10, 200, 1000};
    int failed = 0;
    for (int f = 0; f < 4; f++) for (int s = 0; s < 3; s++) for (int k = 0; k < 3; k++) {
        double got = turn(1, sens[k], slider[s], fps[f], 1000), want = 1000 * 0.022 * sens[k] / 100.0;
        if (fabs(got - want) > want * 1e-4) { failed++; printf("FAILED: %.0f fps, sensitivity %d: %.3f degrees, not %.3f\n", fps[f], sens[k], got, want); }
    }
    double own = turn(0, 200, 1.0, 60, 1000);   // measured on Windows: 0.3497 degrees for each count
    if (fabs(own - 349.7) > 0.1) { failed++; printf("FAILED: the game's own mouse: %.3f degrees\n", own); }
    printf(failed ? "look: %d checks failed\n" : "look: passed\n", failed);
    return failed != 0;
}
