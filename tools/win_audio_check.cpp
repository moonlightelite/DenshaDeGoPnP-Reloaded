// win_audio_check.cpp — the Windows endpoint audio checker (the live-device half of
// tools/lane/README.md "Windows build with audio"). No original counterpart; host
// diagnostic tooling, never compiled into the game.
//
// Diagnoses the one Windows-side failure mode the game cannot see: the DEFAULT RENDER
// ENDPOINT muted / at zero volume. The OpenAL device open, the mixer and the whole
// voice pipeline then work (device open=ok, [audio] play events, non-silent
// DGF_AUDIO_RENDER WAVs) and the run is still inaudible — the sound dies at the
// system endpoint, not in the game. (The 2026-11-04 no-audio case: the Realtek
// Speaker/HP default endpoint was mute=1 volume=0.000.)
//
// usage: audiocap.exe <seconds> <out.wav> [volume 0..1]
//   <seconds> <out.wav>   capture the default endpoint's loopback mix for <seconds>
//                         into a 16-bit mono WAV (channel 0) and print
//                         volume/mute + captured peak/RMS (peak=0/rms=0 on a muted
//                         endpoint while audio plays = inaudible run).
//   [volume]              ALSO set the endpoint to that scalar level and unmute it
//                         (the fix for the muted-endpoint case; omit to only observe).
//
// Build (cross, from the repo root; ships nothing — run it on the PC next to the game):
//   x86_64-w64-mingw32-g++ -O2 -o /tmp/audiocap.exe tools/win_audio_check.cpp -lole32
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <endpointvolume.h>
#include <stdio.h>
#include <math.h>

static void Bail(const char* what, HRESULT hr) {
    fprintf(stderr, "FATAL %s hr=0x%08lx\n", what, (unsigned long)hr);
    exit(2);
}

int main(int argc, char** argv) {
    if (argc < 3) { fprintf(stderr, "usage: audiocap <seconds> <out.wav> [volume]\n"); return 1; }
    int seconds = atoi(argv[1]);
    const char* outPath = argv[2];
    float wantVol = argc >= 4 ? (float)atof(argv[3]) : -1.0f;

    HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    IMMDeviceEnumerator* en = NULL;
    hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), NULL, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&en);
    if (FAILED(hr)) Bail("CoCreateInstance enumerator", hr);
    IMMDevice* dev = NULL;
    hr = en->GetDefaultAudioEndpoint(eRender, eMultimedia, &dev);
    if (FAILED(hr)) Bail("GetDefaultAudioEndpoint", hr);

    IAudioEndpointVolume* vol = NULL;
    hr = dev->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, NULL, (void**)&vol);
    if (FAILED(hr)) Bail("Activate endpoint volume", hr);
    BOOL mute = FALSE; float lvl = 0.f;
    vol->GetMute(&mute); vol->GetMasterVolumeLevelScalar(&lvl);
    printf("default endpoint: volume=%.3f mute=%d\n", lvl, (int)mute);
    if (wantVol >= 0.f) {
        vol->SetMute(FALSE, NULL);
        vol->SetMasterVolumeLevelScalar(wantVol, NULL);
        vol->GetMute(&mute); vol->GetMasterVolumeLevelScalar(&lvl);
        printf("endpoint set: volume=%.3f mute=%d\n", lvl, (int)mute);
    }

    IAudioClient* ac = NULL;
    hr = dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, NULL, (void**)&ac);
    if (FAILED(hr)) Bail("Activate audio client", hr);
    WAVEFORMATEX* fmt = NULL;
    hr = ac->GetMixFormat(&fmt);
    if (FAILED(hr)) Bail("GetMixFormat", hr);
    printf("mix format: ch=%d rate=%lu bits=%d tag=0x%04x\n", fmt->nChannels, (unsigned long)fmt->nSamplesPerSec, fmt->wBitsPerSample, fmt->wFormatTag);
    hr = ac->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 0, 0, fmt, NULL);
    if (FAILED(hr)) Bail("Initialize loopback", hr);
    IAudioCaptureClient* cap = NULL;
    hr = ac->GetService(__uuidof(IAudioCaptureClient), (void**)&cap);
    if (FAILED(hr)) Bail("GetService capture", hr);
    hr = ac->Start();
    if (FAILED(hr)) Bail("Start", hr);

    UINT32 blockAlign = fmt->nBlockAlign;
    size_t capBytes = 0, capBytesAlloc = (size_t)fmt->nSamplesPerSec * seconds * blockAlign * 2;
    unsigned char* buf = (unsigned char*)malloc(capBytesAlloc);
    DWORD t0 = GetTickCount();
    while ((GetTickCount() - t0) < (DWORD)seconds * 1000) {
        UINT32 packet = 0;
        while (cap->GetNextPacketSize(&packet) == S_OK && packet > 0) {
            BYTE* data; UINT32 frames; DWORD flags; UINT64 dpos, qpc;
            if (cap->GetBuffer(&data, &frames, &flags, &dpos, &qpc) != S_OK) break;
            UINT32 bytes = frames * blockAlign;
            if (capBytes + bytes <= capBytesAlloc) {
                if (flags & AUDCLNT_BUFFERFLAGS_SILENT) memset(buf + capBytes, 0, bytes);
                else memcpy(buf + capBytes, data, bytes);
                capBytes += bytes;
            }
            cap->ReleaseBuffer(frames);
        }
        Sleep(30);
    }
    ac->Stop();

    // stats (16-bit sample scan over the captured bytes)
    long long sq = 0; long peak = 0; size_t n = capBytes / 2;
    short* s = (short*)buf;
    for (size_t i = 0; i < n; i++) { long a = s[i] < 0 ? -s[i] : s[i]; if (a > peak) peak = a; sq += (long long)s[i] * s[i]; }
    printf("captured %zu bytes (%.1fs), peak=%ld rms=%.0f\n", capBytes, (double)capBytes / blockAlign / fmt->nSamplesPerSec, peak, n ? sqrt((double)sq / n) : 0.0);

    FILE* f = fopen(outPath, "wb");
    if (f) {
        // write channel 0 as 16-bit mono wav
        int rate = (int)fmt->nSamplesPerSec;
        int ch = fmt->nChannels, bits = fmt->wBitsPerSample;
        int frameBytes = blockAlign;
        size_t framesTotal = capBytes / frameBytes;
        int outBytes = (int)(framesTotal * 2);
        fwrite("RIFF", 1, 4, f); int d32 = 36 + outBytes; fwrite(&d32, 4, 1, f);
        fwrite("WAVEfmt ", 1, 8, f); int f16 = 16; fwrite(&f16, 4, 1, f);
        short pcm = 1, chan = 1; fwrite(&pcm, 2, 1, f); fwrite(&chan, 2, 1, f);
        fwrite(&rate, 4, 1, f); int br = rate * 2; fwrite(&br, 4, 1, f); short ba = 2; fwrite(&ba, 2, 1, f); short b16 = 16; fwrite(&b16, 2, 1, f);
        fwrite("data", 1, 4, f); fwrite(&outBytes, 4, 1, f);
        for (size_t i = 0; i < framesTotal; i++) fwrite(buf + i * frameBytes, 1, 2, f);
        fclose(f);
        printf("wrote %s\n", outPath);
    }
    free(buf);
    return 0;
}
