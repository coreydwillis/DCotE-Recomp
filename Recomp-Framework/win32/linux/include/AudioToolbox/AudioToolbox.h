// The part of Apple's AudioToolbox that the runtime uses, on SDL 3 (linux/audio_sdl.c): the output unit, and the spatial
// mixer with a model of the head in place of Apple's headphone processing. The names and the meaning of the
// values are Apple's; the numbers are our own.
#pragma once
#include <stdint.h>

typedef uint32_t UInt32;
typedef int32_t OSStatus;
typedef float Float32;
typedef double Float64;
enum { noErr = 0 };

typedef struct AudioUnitImpl *AudioUnit, *AudioComponentInstance;
typedef const struct AudioComponentImpl *AudioComponent;
typedef struct { UInt32 componentType, componentSubType, componentManufacturer, componentFlags, componentFlagsMask; } AudioComponentDescription;
typedef struct {
    Float64 mSampleRate;
    UInt32 mFormatID, mFormatFlags, mBytesPerPacket, mFramesPerPacket, mBytesPerFrame, mChannelsPerFrame, mBitsPerChannel, mReserved;
} AudioStreamBasicDescription;
typedef struct { UInt32 mNumberChannels, mDataByteSize; void *mData; } AudioBuffer;
typedef struct { UInt32 mNumberBuffers; AudioBuffer mBuffers[6]; } AudioBufferList;
typedef struct { UInt32 mChannelLayoutTag; } AudioChannelLayout;
typedef struct { uint64_t mHostTime; } AudioTimeStamp;
typedef UInt32 AudioUnitRenderActionFlags;
typedef OSStatus (*AURenderCallback)(void *ref, AudioUnitRenderActionFlags *flags, const AudioTimeStamp *ts, UInt32 bus, UInt32 frames, AudioBufferList *data);
typedef struct { AURenderCallback inputProc; void *inputProcRefCon; } AURenderCallbackStruct;
typedef struct { Float32 mReferenceDistance, mMaxDistance, mMaxAttenuation; } MixerDistanceParams;

enum { kAudioUnitType_Output = 1, kAudioUnitType_Mixer, kAudioUnitSubType_DefaultOutput = 1, kAudioUnitSubType_SpatialMixer, kAudioUnitManufacturer_Apple = 1 };
enum { kAudioFormatLinearPCM = 1, kAudioChannelLayoutTag_MPEG_5_1_A = 1 };   // the order of SDL
enum { kAudioFormatFlagIsFloat = 1, kAudioFormatFlagIsSignedInteger = 4, kAudioFormatFlagIsPacked = 8, kAudioFormatFlagIsNonInterleaved = 32 };
enum { kAudioUnitRenderAction_OutputIsSilence = 16 };
enum { kAudioUnitScope_Global, kAudioUnitScope_Input, kAudioUnitScope_Output };
enum {
    kAudioUnitProperty_StreamFormat = 1, kAudioUnitProperty_ElementCount, kAudioUnitProperty_MaximumFramesPerSlice,
    kAudioUnitProperty_SetRenderCallback, kAudioUnitProperty_SpatialMixerOutputType, kAudioUnitProperty_SpatialMixerPersonalizedHRTFMode,
    kAudioUnitProperty_SpatialMixerSourceMode, kAudioUnitProperty_SpatializationAlgorithm, kAudioUnitProperty_SpatialMixerDistanceParams,
    kAudioUnitProperty_AudioChannelLayout,
};
enum { kSpatialMixerParam_Azimuth, kSpatialMixerParam_Elevation, kSpatialMixerParam_Distance, kSpatialMixerParam_Gain, kSpatialMixerParam_Enable, kHALOutputParam_Volume };
enum { kSpatialMixerSourceMode_Bypass = 1, kSpatialMixerSourceMode_PointSource, kSpatializationAlgorithm_UseOutputType = 1,
       kSpatialMixerOutputType_Headphones = 1, kSpatialMixerPersonalizedHRTFMode_Auto = 1 };

AudioComponent AudioComponentFindNext(AudioComponent after, const AudioComponentDescription *d);
OSStatus AudioComponentInstanceNew(AudioComponent c, AudioComponentInstance *out);
OSStatus AudioComponentInstanceDispose(AudioComponentInstance u);
OSStatus AudioUnitInitialize(AudioUnit u);
OSStatus AudioUnitUninitialize(AudioUnit u);
OSStatus AudioUnitGetProperty(AudioUnit u, UInt32 id, UInt32 scope, UInt32 bus, void *data, UInt32 *size);
OSStatus AudioUnitSetProperty(AudioUnit u, UInt32 id, UInt32 scope, UInt32 bus, const void *data, UInt32 size);
OSStatus AudioUnitSetParameter(AudioUnit u, UInt32 id, UInt32 scope, UInt32 bus, Float32 value, UInt32 offset);
OSStatus AudioUnitRender(AudioUnit u, AudioUnitRenderActionFlags *flags, const AudioTimeStamp *ts, UInt32 bus, UInt32 frames, AudioBufferList *data);
OSStatus AudioOutputUnitStart(AudioUnit u);
OSStatus AudioOutputUnitStop(AudioUnit u);
