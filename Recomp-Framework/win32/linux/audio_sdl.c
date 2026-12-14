// include/AudioToolbox/AudioToolbox.h on SDL 3
#include "rt32.h"
#include <AudioToolbox/AudioToolbox.h>
#include <SDL3/SDL.h>
#include <math.h>

#define FRAMES 1024   // the most frames in one call of a render callback
#define BUSES 256
#define CHANNELS 6

struct AudioComponentImpl { UInt32 type; };
#define LINE 128      // samples: more than the sound needs to go around a head, also at 96 kHz

typedef struct { float x1, y1, delay, shade; } Ear;
typedef struct {
    AURenderCallbackStruct cb;
    float azimuth, elevation, gain;
    int on, channels, heard;              // heard: the ears go on from the last call
    float line[LINE];                     // the last samples
    unsigned at;
    Ear ear[2];
} Bus;
struct AudioUnitImpl {
    UInt32 type;
    AudioStreamBasicDescription format;   // of the output
    AURenderCallbackStruct cb;
    float volume;
    SDL_AudioStream *stream;
    Bus *bus;                             // the mixer's inputs
    UInt32 buses;
};
static const struct AudioComponentImpl output = {kAudioUnitType_Output}, mixer = {kAudioUnitType_Mixer};

AudioComponent AudioComponentFindNext(AudioComponent after, const AudioComponentDescription *d) {
    if (after) return NULL;
    if (d->componentType == kAudioUnitType_Mixer) return &mixer;
    static int started;   // 0 not yet, 1 yes, -1 no sound device
    if (!started) {
        started = SDL_InitSubSystem(SDL_INIT_AUDIO) ? 1 : -1;
        if (started < 0) rt_log("[audio] no sound: %s", SDL_GetError());
    }
    return started > 0 ? &output : NULL;
}
OSStatus AudioComponentInstanceNew(AudioComponent c, AudioComponentInstance *out) {
    AudioUnit u = calloc(1, sizeof *u);
    if (!u) return -1;
    u->type = c->type;
    u->volume = 1.0f;
    *out = u;
    return noErr;
}
OSStatus AudioComponentInstanceDispose(AudioComponentInstance u) {
    AudioUnitUninitialize(u);
    free(u->bus);
    free(u);
    return noErr;
}

// SDL asks for more sound: the callback gives it, in pieces of FRAMES
static void SDLCALL feed(void *ref, SDL_AudioStream *stream, int more, int total) {
    (void)total;
    AudioUnit u = ref;
    int channels = (int)u->format.mChannelsPerFrame, sample = (int)u->format.mBitsPerChannel / 8;
    int planar = (u->format.mFormatFlags & kAudioFormatFlagIsNonInterleaved) != 0;
    float part[CHANNELS][FRAMES], mix[CHANNELS * FRAMES];
    while (more > 0) {
        UInt32 n = (UInt32)(more / (channels * sample));
        if (n > FRAMES) n = FRAMES;
        if (!n) n = 1;
        AudioBufferList list = {1, {{(UInt32)channels, n * (UInt32)(channels * sample), mix}}};
        if (planar) {
            list.mNumberBuffers = (UInt32)channels;
            for (int i = 0; i < channels; i++) list.mBuffers[i] = (AudioBuffer){1, n * 4, part[i]};
        }
        AudioUnitRenderActionFlags flags = 0;
        AudioTimeStamp ts = {SDL_GetTicksNS()};
        if (!u->cb.inputProc || u->cb.inputProc(u->cb.inputProcRefCon, &flags, &ts, 0, n, &list) != noErr) memset(mix, 0, sizeof mix);
        else if (planar) for (UInt32 i = 0; i < n; i++) for (int k = 0; k < channels; k++) mix[i * (UInt32)channels + (UInt32)k] = part[k][i];
        int bytes = (int)n * channels * sample;
        if (!SDL_PutAudioStreamData(stream, mix, bytes)) return;
        more -= bytes;
    }
}

OSStatus AudioUnitInitialize(AudioUnit u) {
    if (u->type != kAudioUnitType_Output) return noErr;
    if (u->format.mChannelsPerFrame < 1 || u->format.mChannelsPerFrame > CHANNELS) return -1;
    SDL_AudioSpec spec = {u->format.mFormatFlags & kAudioFormatFlagIsFloat ? SDL_AUDIO_F32 : SDL_AUDIO_S16, (int)u->format.mChannelsPerFrame, (int)u->format.mSampleRate};
    u->stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, feed, u);   // it starts paused
    if (!u->stream) { rt_log("[audio] no sound: %s", SDL_GetError()); return -1; }
    SDL_SetAudioStreamGain(u->stream, u->volume);
    return noErr;
}
OSStatus AudioUnitUninitialize(AudioUnit u) {
    if (u->stream) SDL_DestroyAudioStream(u->stream);
    u->stream = NULL;
    return noErr;
}
OSStatus AudioOutputUnitStart(AudioUnit u) { return u->stream && SDL_ResumeAudioStreamDevice(u->stream) ? noErr : -1; }
OSStatus AudioOutputUnitStop(AudioUnit u) { return u->stream && SDL_PauseAudioStreamDevice(u->stream) ? noErr : -1; }

OSStatus AudioUnitGetProperty(AudioUnit u, UInt32 id, UInt32 scope, UInt32 bus, void *data, UInt32 *size) {
    (void)bus;
    if (id == kAudioUnitProperty_StreamFormat && scope == kAudioUnitScope_Output && u->type == kAudioUnitType_Output) {
        SDL_AudioSpec spec;
        if (*size < sizeof(AudioStreamBasicDescription) || !SDL_GetAudioDeviceFormat(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL)) return -1;
        *(AudioStreamBasicDescription *)data = (AudioStreamBasicDescription){.mSampleRate = spec.freq, .mChannelsPerFrame = (UInt32)spec.channels};
        return noErr;
    }
    if (id != kAudioUnitProperty_MaximumFramesPerSlice || *size < sizeof(UInt32)) return -1;
    *(UInt32 *)data = FRAMES;
    *size = sizeof(UInt32);
    return noErr;
}
OSStatus AudioUnitSetProperty(AudioUnit u, UInt32 id, UInt32 scope, UInt32 bus, const void *data, UInt32 size) {
    (void)size;
    int input = u->type == kAudioUnitType_Mixer && scope == kAudioUnitScope_Input;
    if (id == kAudioUnitProperty_ElementCount && input) {
        UInt32 n = *(const UInt32 *)data;
        if (n > BUSES) return -1;
        Bus *b = calloc(n, sizeof *b);
        if (!b) return -1;
        for (UInt32 i = 0; i < n; i++) { b[i].gain = 1.0f; b[i].on = 1; b[i].channels = 2; }
        free(u->bus);
        u->bus = b; u->buses = n;
        return noErr;
    }
    if (input && bus >= u->buses) return -1;
    if (id == kAudioUnitProperty_StreamFormat) {
        const AudioStreamBasicDescription *f = data;
        if (input) u->bus[bus].channels = (int)f->mChannelsPerFrame; else u->format = *f;
    } else if (id == kAudioUnitProperty_SetRenderCallback) {
        if (input) u->bus[bus].cb = *(const AURenderCallbackStruct *)data; else u->cb = *(const AURenderCallbackStruct *)data;
    }
    return noErr;   // the others choose between Apple's own ways of mixing
}
OSStatus AudioUnitSetParameter(AudioUnit u, UInt32 id, UInt32 scope, UInt32 bus, Float32 v, UInt32 offset) {
    (void)offset;
    if (id == kHALOutputParam_Volume) {
        u->volume = v;
        if (u->stream) SDL_SetAudioStreamGain(u->stream, v);
        return noErr;
    }
    if (u->type != kAudioUnitType_Mixer || scope != kAudioUnitScope_Input || bus >= u->buses) return -1;
    if (id == kSpatialMixerParam_Azimuth) u->bus[bus].azimuth = v;
    else if (id == kSpatialMixerParam_Elevation) u->bus[bus].elevation = v;
    else if (id == kSpatialMixerParam_Gain) u->bus[bus].gain = powf(10.0f, v / 20.0f);
    else if (id == kSpatialMixerParam_Enable) { u->bus[bus].on = v != 0.0f; u->bus[bus].heard = 0; }
    return noErr;
}
// A sound at an angle (0 in front, 90 on the right), as the two ears hear it: it gets to the farther ear later, and the head
// takes its high sounds away. This is the sphere model of Brown and Duda, "A Structural Model for Binaural Sound Synthesis"
// (1998), with the delay of Woodworth. Sounds from behind are a little duller, because of the outer ear.
static void place(Bus *b, float rate, const float *in, float *left, float *right, UInt32 n) {
    const float radius = 0.0875f, speed = 343.0f, pi = (float)M_PI, beta = 2 * speed / radius, k = 2 * rate;
    float az = b->azimuth * pi / 180, el = b->elevation * pi / 180;
    float side = sinf(az) * cosf(el), behind = fmaxf(0, -cosf(az) * cosf(el));
    float delay[2], shade[2];
    for (int e = 0; e < 2; e++) {
        float angle = acosf(fminf(1, fmaxf(-1, e ? side : -side)));   // between the sound and the ear's direction
        delay[e] = radius / speed * (angle < pi / 2 ? 1 - cosf(angle) : 1 + angle - pi / 2) * rate;
        shade[e] = (1.05f + 0.95f * cosf(angle * 180 / 150)) * (1 - 0.35f * behind);
        if (!b->heard) b->ear[e] = (Ear){0, 0, delay[e], shade[e]};
    }
    if (!b->heard) memset(b->line, 0, sizeof b->line);
    b->heard = 1;
    float *out[2] = {left, right};
    for (UInt32 i = 0; i < n; i++) {
        b->line[b->at = (b->at + 1) % LINE] = in[i];
        for (int e = 0; e < 2; e++) {
            Ear *a = &b->ear[e];
            float t = (float)(i + 1) / (float)n;                      // no clicks when the sound moves
            float d = a->delay + (delay[e] - a->delay) * t, s = a->shade + (shade[e] - a->shade) * t;
            unsigned whole = (unsigned)d;
            float part = d - (float)whole;
            float x = b->line[(b->at + LINE - whole) % LINE] * (1 - part) + b->line[(b->at + LINE - whole - 1) % LINE] * part;
            float y = ((s * k + beta) * x + (beta - s * k) * a->x1 - (beta - k) * a->y1) / (k + beta);
            a->x1 = x; a->y1 = y;
            out[e][i] += y * b->gain * 0.7f;                          // as loud as without headphones
        }
    }
    for (int e = 0; e < 2; e++) { b->ear[e].delay = delay[e]; b->ear[e].shade = shade[e]; }
}
// the mixer: the stereo input as it is, and each mono input at its place
OSStatus AudioUnitRender(AudioUnit u, AudioUnitRenderActionFlags *flags, const AudioTimeStamp *ts, UInt32 bus, UInt32 n, AudioBufferList *io) {
    (void)bus;
    if (u->type != kAudioUnitType_Mixer || n > FRAMES || io->mNumberBuffers != 2) return -1;
    float *left = io->mBuffers[0].mData, *right = io->mBuffers[1].mData, in[2][FRAMES];
    memset(left, 0, n * sizeof *left);
    memset(right, 0, n * sizeof *right);
    UInt32 silent = 0;
    for (UInt32 i = 0; i < u->buses; i++) {
        Bus *b = &u->bus[i];
        if (!b->on || !b->cb.inputProc) { silent++; continue; }
        AudioBufferList list = {(UInt32)b->channels, {{1, n * 4, in[0]}, {1, n * 4, in[1]}}};
        AudioUnitRenderActionFlags f = 0;
        OSStatus e = b->cb.inputProc(b->cb.inputProcRefCon, &f, ts, i, n, &list);
        if (e) return e;
        if (f & kAudioUnitRenderAction_OutputIsSilence) { silent++; continue; }
        if (b->channels == 1) { place(b, u->format.mSampleRate > 0 ? (float)u->format.mSampleRate : 48000, in[0], left, right, n); continue; }
        for (UInt32 k = 0; k < n; k++) { left[k] += in[0][k] * b->gain; right[k] += in[1][k] * b->gain; }
    }
    if (silent == u->buses) *flags |= kAudioUnitRenderAction_OutputIsSilence;
    return noErr;
}
