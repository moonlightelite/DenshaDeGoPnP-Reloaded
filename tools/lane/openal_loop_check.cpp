// Standalone check of the looping schemes against a stock OpenAL Soft (ALC_SOFT_loopback); tools/lane/openal_loop_sweep.py builds and runs it.
// It mirrors src/platform/sdl2_audio.h (OpenALMixer::startVoice / topUpLoops) and shows why the game's loops are buffer queues:
// OpenAL Soft 1.24.3 core/voice.cpp LoadBufferStatic crashes (segfault / access violation) when a later resampler pass of a multi-pass mix
// starts exactly at the loop end of a static looping buffer (`remaining = min(size, loopEnd - dataPosInt)` = 0, an empty span).
//   openal_loop_check <mode> <ls> <le> <srcRate> <devRate> <pitch> <chunk> <renders> [frames]
//   mode: static  = AL_BUFFER + AL_LOOP_POINTS_SOFT + AL_LOOPING (the original's scheme; crashes in OpenAL Soft 1.24.3)
//         queue   = [intro, loop x K] queued, no AL_LOOPING, topped up from AL_BUFFERS_PROCESSED every render (the new scheme)
//         qloop   = one buffer [0, le) queued + AL_LOOPING (a whole-sound loop)
// prints "ok <fnv> <peak> <state>" (fnv of the 16-bit output) or dies with a signal.
#include <AL/al.h>
#include <AL/alc.h>
#include <AL/alext.h>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    if (argc < 9) return 2;
    const std::string mode = argv[1];
    const int ls = atoi(argv[2]), le = atoi(argv[3]), srcRate = atoi(argv[4]), devRate = atoi(argv[5]);
    const float pitch = static_cast<float>(atof(argv[6]));
    const int chunk = atoi(argv[7]), renders = atoi(argv[8]);
    const int frames = argc > 9 ? atoi(argv[9]) : le + 28;   // decoded length (the ALSN files: loopEnd + 28 or + 1)
    auto openFn = (LPALCLOOPBACKOPENDEVICESOFT)alcGetProcAddress(nullptr, "alcLoopbackOpenDeviceSOFT");
    auto renderFn = (LPALCRENDERSAMPLESSOFT)alcGetProcAddress(nullptr, "alcRenderSamplesSOFT");
    ALCdevice* dev = openFn(nullptr);
    ALCint attrs[] = {ALC_FORMAT_CHANNELS_SOFT, ALC_STEREO_SOFT, ALC_FORMAT_TYPE_SOFT, ALC_SHORT_SOFT, ALC_FREQUENCY, devRate, ALC_HRTF_SOFT, ALC_FALSE, 0};
    ALCcontext* ctx = alcCreateContext(dev, attrs);
    alcMakeContextCurrent(ctx);
    std::vector<short> pcm(frames);
    uint32_t r = 12345;
    for (int i = 0; i < frames; i++) {   // distinct content everywhere: a chirp plus noise
        r = r * 1664525u + 1013904223u;
        pcm[i] = (short)(6000 * std::sin(i * (0.02 + 0.00001 * (i % 997))) + ((int)(r >> 20) - 2048));
    }
    ALuint src;
    alGenSources(1, &src);
    ALuint bufs[3] = {0, 0, 0};
    alGenBuffers(3, bufs);
    ALuint introBuf = bufs[0], loopBuf = bufs[1], fullBuf = bufs[2];
    int K = 6;
    if (mode == "static") {
        alBufferData(fullBuf, AL_FORMAT_MONO16, pcm.data(), frames * 2, srcRate);
        const ALint lp[2] = {ls, le};
        alBufferiv(fullBuf, AL_LOOP_POINTS_SOFT, lp);
        alSourcei(src, AL_BUFFER, (ALint)fullBuf);
        alSourcei(src, AL_LOOPING, 1);
    } else if (mode == "queue") {
        if (ls > 0) alBufferData(introBuf, AL_FORMAT_MONO16, pcm.data(), ls * 2, srcRate);
        alBufferData(loopBuf, AL_FORMAT_MONO16, pcm.data() + ls, (le - ls) * 2, srcRate);
        ALuint q[16];
        int n = 0;
        if (ls > 0) q[n++] = introBuf;
        for (int k = 0; k < K; k++) q[n++] = loopBuf;
        alSourceQueueBuffers(src, n, q);
    } else {   // qloop
        alBufferData(fullBuf, AL_FORMAT_MONO16, pcm.data(), le * 2, srcRate);
        alSourceQueueBuffers(src, 1, &fullBuf);
        alSourcei(src, AL_LOOPING, 1);
    }
    alSourcef(src, AL_PITCH, pitch);
    alSourcePlay(src);
    std::vector<short> out(2 * (size_t)chunk);
    uint64_t h = 1469598103934665603ull;
    int peak = 0;
    for (int n = 0; n < renders; n++) {
        renderFn(dev, out.data(), chunk);
        for (short s : out) { h = (h ^ (uint16_t)s) * 1099511628211ull; if (std::abs((int)s) > peak) peak = std::abs((int)s); }
        if (mode == "queue") {   // top up (the pump of OpenALMixer)
            ALint processed = 0;
            alGetSourcei(src, AL_BUFFERS_PROCESSED, &processed);
            while (processed-- > 0) {
                ALuint b = 0;
                alSourceUnqueueBuffers(src, 1, &b);
                alSourceQueueBuffers(src, 1, &loopBuf);
            }
        }
    }
    ALint st = 0;
    alGetSourcei(src, AL_SOURCE_STATE, &st);
    printf("ok %016llx %d 0x%x\n", (unsigned long long)h, peak, st);
    return 0;
}
