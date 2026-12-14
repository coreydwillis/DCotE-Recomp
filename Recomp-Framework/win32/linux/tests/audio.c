// The headphone sound of linux/audio_sdl.c: a click on the right gets to the right ear first, and is louder and clearer there.
// Also the speakers of 5.1 surround (runtime/surround.h).
#include "rt32.h"
#include <AudioToolbox/AudioToolbox.h>
#include "surround.h"

void rt_log(const char *fmt, ...) { (void)fmt; }

static OSStatus click(void *ref, AudioUnitRenderActionFlags *fl, const AudioTimeStamp *ts, UInt32 bus, UInt32 n, AudioBufferList *io) {
    (void)ref; (void)fl; (void)ts; (void)bus;
    memset(io->mBuffers[0].mData, 0, n * 4);
    ((float *)io->mBuffers[0].mData)[0] = 1;
    return noErr;
}
// where the sound begins, its loudest sample and its sum, for an ear
static void hear(const float *s, int n, int *first, float *peak, float *sum) {
    *first = -1; *peak = *sum = 0;
    for (int i = 0; i < n; i++) {
        if (*first < 0 && fabsf(s[i]) > 0.001f) *first = i;
        if (fabsf(s[i]) > *peak) *peak = fabsf(s[i]);
        *sum += s[i];
    }
}
static int surround(void) {
    const struct { float azimuth; int channel; } at[] = {{0, 2}, {-30, 0}, {30, 1}, {110, 5}, {-110, 4}};
    float g[SURROUND];
    int ok = 1;
    for (int i = 0; i < 5; i++) {                                    // at a speaker: only that one
        surround_gains(at[i].azimuth, 0, g);
        for (int c = 0; c < SURROUND; c++) ok &= fabsf(g[c] - (c == at[i].channel)) < 0.01f;
    }
    for (int az = -180; az <= 180; az += 5) for (int el = -90; el <= 90; el += 15) {   // the same power everywhere, and no low frequencies
        surround_gains((float)az, (float)el, g);
        float power = 0;
        for (int c = 0; c < SURROUND; c++) power += g[c] * g[c];
        ok &= fabsf(power - 1) < 0.001f && g[3] == 0;
        if (!el && az > 0 && az < 180) ok &= g[1] + g[5] > g[0] + g[4];                // on the right
    }
    surround_gains(180, 0, g);
    ok &= g[0] + g[1] + g[2] < 0.001f && fabsf(g[4] - g[5]) < 0.01f;                   // behind
    puts(ok ? "surround: passed" : "surround: FAILED");
    return ok;
}
int main(void) {
    enum { N = 512 };
    float out[2][N], loud[4][2], sum[4][2];
    int first[4][2], ok = 1;
    const float angles[4] = {0, 90, -90, 180};
    for (int a = 0; a < 4; a++) {
        AudioUnit u;
        AudioComponentDescription d = {kAudioUnitType_Mixer, kAudioUnitSubType_SpatialMixer, kAudioUnitManufacturer_Apple, 0, 0};
        AudioComponentInstanceNew(AudioComponentFindNext(NULL, &d), &u);
        UInt32 one = 1;
        AudioStreamBasicDescription f = {.mSampleRate = 48000, .mChannelsPerFrame = 2};
        AudioUnitSetProperty(u, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output, 0, &f, sizeof f);
        AudioUnitSetProperty(u, kAudioUnitProperty_ElementCount, kAudioUnitScope_Input, 0, &one, 4);
        f.mChannelsPerFrame = 1;
        AudioUnitSetProperty(u, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &f, sizeof f);
        AURenderCallbackStruct cb = {click, NULL};
        AudioUnitSetProperty(u, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &cb, sizeof cb);
        AudioUnitSetParameter(u, kSpatialMixerParam_Azimuth, kAudioUnitScope_Input, 0, angles[a], 0);
        AudioBufferList io = {2, {{1, N * 4, out[0]}, {1, N * 4, out[1]}}};
        AudioUnitRenderActionFlags fl = 0;
        AudioTimeStamp ts = {0};
        ok &= AudioUnitRender(u, &fl, &ts, 0, N, &io) == noErr;
        AudioComponentInstanceDispose(u);
        for (int e = 0; e < 2; e++) hear(out[e], N, &first[a][e], &loud[a][e], &sum[a][e]);
        printf("%4.0f degrees: left at %d, %.2f loud; right at %d, %.2f loud\n", angles[a], first[a][0], loud[a][0], first[a][1], loud[a][1]);
    }
    ok &= first[0][0] == first[0][1] && fabsf(loud[0][0] - loud[0][1]) < 0.001f;                  // in front: the same for both
    ok &= first[1][0] - first[1][1] > 25 && loud[1][1] > 2 * loud[1][0];                          // on the right
    ok &= first[2][1] - first[2][0] > 25 && loud[2][0] > 2 * loud[2][1];                          // on the left
    ok &= loud[3][0] < loud[0][0];                                                                // behind: duller
    for (int a = 0; a < 4; a++) for (int e = 0; e < 2; e++) ok &= fabsf(sum[a][e] - 0.7f) < 0.02f;   // low sounds are the same everywhere
    puts(ok ? "headphones: passed" : "headphones: FAILED");
    return !(surround() && ok);
}
