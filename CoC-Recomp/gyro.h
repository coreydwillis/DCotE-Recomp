// Gyro (motion) controls from the sensors of a controller, in the units of SDL3: the gyroscope in radians per second and
// the accelerometer in metres per second squared (gravity included). SDL's axes for a controller held in front of you:
// +x right, +y up, +z towards you. The gyroscope turns by the right-hand rule, so a positive x is pitching up and a
// positive y is turning left. This file has no SDL in it, so the maths can be tested on its own.
#pragma once
#include <math.h>

#define GYRO_RAD_TO_DEG 57.29577951308232
#define GYRO_MAX_STEP_SECONDS 0.05

typedef struct {
    double bias[3];           // the gyroscope's value at rest, in radians per second
    int have_bias;
    double yaw_deg, pitch_deg;// turned right and up since the last gyro_take
    double roll_deg;          // sideways tilt, positive when the right side is down
    int have_roll;
} Gyro;

static inline double gyro_clampd(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }

static inline void gyro_reset(Gyro *g) {
    g->bias[0] = g->bias[1] = g->bias[2] = 0.0;
    g->have_bias = g->have_roll = 0;
    g->yaw_deg = g->pitch_deg = g->roll_deg = 0.0;
}

// One sample. dt is the seconds since the last one.
static inline void gyro_update(Gyro *g, const float gyro[3], const float accel[3], double dt) {
    const double rest_dps = 3.0, dead_dps = 0.3;
    double rate[3];
    int still = 1;
    if (dt <= 0.0) return;
    if (dt > GYRO_MAX_STEP_SECONDS) dt = GYRO_MAX_STEP_SECONDS;
    if (!g->have_bias) {
        for (int i = 0; i < 3; i++) g->bias[i] = gyro[i];
        g->have_bias = 1;
    }
    for (int i = 0; i < 3; i++) {
        rate[i] = ((double)gyro[i] - g->bias[i]) * GYRO_RAD_TO_DEG;
        if (fabs(rate[i]) > rest_dps) still = 0;
    }
    if (still)   // follow the rest value slowly, so a drift cancels out
        for (int i = 0; i < 3; i++) g->bias[i] += ((double)gyro[i] - g->bias[i]) * gyro_clampd(dt * 0.5, 0.0, 1.0);
    for (int i = 0; i < 3; i++) if (fabs(rate[i]) < dead_dps) rate[i] = 0.0;
    g->yaw_deg += -rate[1] * dt;      // +y is turning left
    g->pitch_deg += rate[0] * dt;     // +x is pitching up

    double mag = sqrt((double)accel[0] * accel[0] + (double)accel[1] * accel[1] + (double)accel[2] * accel[2]);
    if (mag > 2.0) {                  // in free fall the direction of gravity is unknown, so keep the last tilt
        double roll = -asin(gyro_clampd((double)accel[0] / mag, -1.0, 1.0)) * GYRO_RAD_TO_DEG;
        g->roll_deg = g->have_roll ? g->roll_deg + (roll - g->roll_deg) * gyro_clampd(dt * 12.0, 0.0, 1.0) : roll;
        g->have_roll = 1;
    }
}

// The turn since the last call, in degrees (right and up are positive).
static inline void gyro_take(Gyro *g, double *yaw_deg, double *pitch_deg) {
    *yaw_deg = g->yaw_deg;
    *pitch_deg = g->pitch_deg;
    g->yaw_deg = g->pitch_deg = 0.0;
}

// Lean from -1 (left) to 1 (right). Nothing inside 10 degrees of tilt; full at 10 plus 30 divided by the sensitivity.
static inline double gyro_lean_amount(double roll_deg, double sensitivity, int invert) {
    double a = fabs(roll_deg), amount;
    sensitivity = gyro_clampd(sensitivity, 0.25, 4.0);
    if (a <= 10.0) return 0.0;
    amount = gyro_clampd((a - 10.0) / (30.0 / sensitivity), 0.0, 1.0);
    if (roll_deg < 0.0) amount = -amount;
    return invert ? -amount : amount;
}
