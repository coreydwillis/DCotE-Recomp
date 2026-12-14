// 5.1 surround: how loud a sound is in each speaker. The channels are front left, front right, center, low frequencies,
// back left and back right, the order of kAudioChannelLayoutTag_MPEG_5_1_A and of SDL.
#pragma once
#include <math.h>

enum { SURROUND = 6 };

// azimuth: degrees, -180 .. 180, 0 in front, 90 on the right; elevation: -90 .. 90. A sound is in the two speakers around
// its direction, always with the same power. The higher or lower it is, the more it is in all four corners.
static inline void surround_gains(float azimuth, float elevation, float gain[SURROUND]) {
    static const struct { float angle; int channel; } speaker[] = {{-110, 4}, {-30, 0}, {0, 2}, {30, 1}, {110, 5}, {250, 4}};
    const float quarter = 1.57079633f;
    if (azimuth < -110) azimuth += 360;
    float level = cosf(elevation * quarter / 90);
    level = level < 0 ? 0 : level * level;
    for (int i = 0; i < SURROUND; i++) gain[i] = i == 2 || i == 3 ? 0 : (1 - level) / 4;   // powers until the end
    int i = 0;
    while (i < 4 && azimuth > speaker[i + 1].angle) i++;
    float t = (azimuth - speaker[i].angle) / (speaker[i + 1].angle - speaker[i].angle);
    float a = cosf(t * quarter), b = sinf(t * quarter);
    gain[speaker[i].channel] += level * a * a;
    gain[speaker[i + 1].channel] += level * b * b;
    for (int k = 0; k < SURROUND; k++) gain[k] = sqrtf(gain[k]);
}
