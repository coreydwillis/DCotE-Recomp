// How far the view turns. The game (0x54C140): radians = counts x scale x slider x RotateSpeed x (frame time x 60).
// No use of the runtime, so linux/tests/look.c can test it alone.
#pragma once
#define LOOK_PI 3.14159265358979323846

// The last factor. Modern Mouse: always 1, so a count turns the same at any frame rate. The counts are already the whole
// movement since the last frame, and the frame time must not stay in.
static inline double look_time(int modern, double frame_time, double sixty) { return modern ? 1.0 : frame_time * sixty; }
// The scale. base: slider x RotateSpeed. Modern Mouse: 0.022 degrees x the sensitivity (hundredths) for a count.
static inline float look_scale(int modern, int sensitivity, double base) {
    if (!modern || !(base > 0.0)) return 1.0f / 65535.0f;   // the game's own
    return (float)((double)sensitivity / 100.0 * 0.022 * LOOK_PI / 180.0 / base);
}
