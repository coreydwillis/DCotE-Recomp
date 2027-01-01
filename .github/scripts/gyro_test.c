// Tests of the maths of CoC-Recomp/gyro.h. Build: cc -std=c99 -Wall -Wextra -Werror -o gyro_test gyro_test.c -lm
#include "../../CoC-Recomp/gyro.h"
#include <stdio.h>

static int fails;
static void check(int ok, const char *what) { if (!ok) { printf("FAIL  %s\n", what); fails++; } }
static int near(double a, double b, double tol) { return fabs(a - b) <= tol; }

int main(void) {
    const float flat[3] = {0, 9.81f, 0};
    Gyro g; double y, p;
    gyro_reset(&g);
    for (int i = 0; i < 500; i++) { float r[3] = {0.004f, -0.002f, 0.001f}; gyro_update(&g, r, flat, 0.004); }
    gyro_take(&g, &y, &p);
    check(fabs(y) < 0.05 && fabs(p) < 0.05, "a constant offset at rest does not turn the view");
    float right[3] = {0.004f, -1.5708f + -0.002f, 0.001f};    // turning right at 90 deg/s: y is negative (left is positive)
    for (int i = 0; i < 250; i++) gyro_update(&g, right, flat, 0.004);
    gyro_take(&g, &y, &p);
    check(near(y, 90.0, 3.0), "a turn to the right for one second is about 90 degrees");
    check(fabs(p) < 1.0, "a yaw does not pitch");
    float up[3] = {1.5708f + 0.004f, -0.002f, 0.001f};          // pitching up at 90 deg/s: x is positive
    for (int i = 0; i < 250; i++) gyro_update(&g, up, flat, 0.004);
    gyro_take(&g, &y, &p);
    check(near(p, 90.0, 3.0), "pitching up for one second is about 90 degrees");
    gyro_take(&g, &y, &p);
    check(y == 0.0 && p == 0.0, "taking empties the turn");

    Gyro t; const float still[3] = {0, 0, 0};
    gyro_reset(&t);
    float tilt_right[3] = {-9.81f * 0.5f, 9.81f * 0.866f, 0};   // the right side down by 30 degrees: gravity reads to the left
    for (int i = 0; i < 400; i++) gyro_update(&t, still, tilt_right, 0.004);
    check(near(t.roll_deg, 30.0, 0.5), "the right side down is a positive roll");
    float tilt_left[3] = {9.81f * 0.5f, 9.81f * 0.866f, 0};
    for (int i = 0; i < 400; i++) gyro_update(&t, still, tilt_left, 0.004);
    check(near(t.roll_deg, -30.0, 0.5), "the left side down is a negative roll");
    float fall[3] = {0, 0, 0};
    for (int i = 0; i < 100; i++) gyro_update(&t, still, fall, 0.004);
    check(near(t.roll_deg, -30.0, 0.5), "free fall keeps the last roll");

    check(gyro_lean_amount(5.0, 1.0, 0) == 0.0, "no lean inside the dead zone");
    check(near(gyro_lean_amount(40.0, 1.0, 0), 1.0, 1e-9), "full lean at 40 degrees");
    check(near(gyro_lean_amount(-25.0, 1.0, 0), -0.5, 1e-9), "half lean to the left");
    check(near(gyro_lean_amount(25.0, 1.0, 1), -0.5, 1e-9), "invert flips it");
    check(near(gyro_lean_amount(20.0, 4.0, 0), 1.0, 1e-9), "a high sensitivity leans fully sooner");
    if (fails) return 1;
    puts("gyro_test: all passed");
    return 0;
}
