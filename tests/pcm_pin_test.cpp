// pcm_pin_test.cpp - DGF_PCM_PLAYS (src/sound/pcm_voice.h): the original's captured PCM plays (tools/lane/cond_pins.py: `code frames` per play, in start order) replace the voice model's frame counts
// one play at a time; a play whose code is not the next of the capture falls back to the model (0 frames for a file that does not exist). Default off: without the variable framesFor is the model.
#include <cstdio>
#include <cstdlib>
#include <string>

#include "sound/pcm_voice.h"

static int g_failures = 0;
#define CHECK(cond, msg)                                                 \
    do {                                                                 \
        if (!(cond)) {                                                   \
            ++g_failures;                                                \
            std::printf("[FAIL] %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        } else {                                                         \
            std::printf("[PASS] %s\n", msg);                             \
        }                                                                \
    } while (0)

int main(int argc, char** argv) {
    const std::string none = "/nonexistent/pcm";
    // the counted chime's busy window: count + 2 for the port's machine (the original: count + 1 rows with _BgmEndFlag clear, r1: 541 / 1321 / 601 / 661 for 540 / 1320 / 600 / 660), whatever the length of
    // the file: new_bell.wav is 204 frames long, shorter than every chime count, and the original loops it until BellCountFunc stops it. A chime without a count ends with its file.
    {
        const int pad = dgf::pcmvoice::chimePad();
        CHECK(pad == 2 || pad == 0, "the chime pad is 2 (DGF_PCM_CHIME_PAD=0: the old min(file, count))");
        CHECK(dgf::pcmvoice::chimeBusyFrames(204, 1320) == (pad ? 1322 : 204), "0x709 with the real 204-frame new_bell.wav: the count governs (1322; the old model 204)");
        CHECK(dgf::pcmvoice::chimeBusyFrames(204, 540) == (pad ? 542 : 204), "0x719 with the real file: 542 (the old model 204)");
        CHECK(dgf::pcmvoice::chimeBusyFrames(100000, 540) == (pad ? 542 : 540), "a file longer than the count is cut at the count");
        CHECK(dgf::pcmvoice::chimeBusyFrames(300, 0) == 300, "a chime without a count is the file's length");
    }
    if (argc > 1 && std::string(argv[1]) == "--off") {
        // without DGF_PCM_PLAYS the model answers (no such file: 0 frames)
        CHECK(dgf::pcmvoice::framesFor(0x835, none) == 0, "no pin file: the model (a missing voice file is 0 frames)");
        return g_failures == 0 ? 0 : 1;
    }
    const char* tmp = "dgf_pcm_pin_test_plays.txt";
    if (FILE* f = std::fopen(tmp, "w")) {
        std::fputs("0x835 6\n0x836 14\n0x835 9\n", f);
        std::fclose(f);
    }
    setenv("DGF_PCM_PLAYS", tmp, 1);
    CHECK(dgf::pcmvoice::framesFor(0x835, none) == 6, "the first play of the capture: 0x835 -> 6 frames");
    CHECK(dgf::pcmvoice::framesFor(0x836, none) == 14, "the second: 0x836 -> 14");
    CHECK(dgf::pcmvoice::framesFor(0x999, none) == 0, "a code the capture does not have next falls back to the model (no file: 0)");
    CHECK(dgf::pcmvoice::framesFor(0x835, none) == 9, "the same code again takes its own entry of the queue: 0x835 -> 9 (the queue did not advance on the mismatch)");
    CHECK(dgf::pcmvoice::framesFor(0x835, none) == 0, "queue exhausted: the model");
    std::remove(tmp);
    std::printf("%s\n", g_failures == 0 ? "ALL PASS" : "FAILURES");
    return g_failures == 0 ? 0 : 1;
}
