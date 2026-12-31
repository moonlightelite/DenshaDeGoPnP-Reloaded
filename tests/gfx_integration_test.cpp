// gfx_integration_test.cpp — End-to-end test of the byte-exact graphics port:
// the L2 resource producer (src/graphics/resources.h: ALTexture) EMITS
// ARM-exact draw packets into the port's Recorder (the original's
// [u16 opcode][u16 aux] header + ARM-exact payload layout), and the L3
// executor (src/graphics/drawlist.h: Executor + TraceBackend) READS them back
// and replays the exact GL calls. This proves the L2<->L3 seam is ARM-exact:
// the producer's emission layout (by-value fields + P2V pointer fields,
// host-width pointers) is what the executor's dispatch expects.
//
// Ground truth: the per-opcode GL mapping from the ExecPacketMain 0x393c74
// decompile (see drawlist.h) + the ALTextureImpGLES emission order from the
// SetImageMain 0x38a1c4 / Use 0x389d94 decompiles (see resources.h).

#include "../src/graphics/resources.h"  // L2 producer (ALTexture)
#include "../src/graphics/drawlist.h"   // L3 executor (Executor, TraceBackend, Recorder, PacketSize)

#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

using namespace dgf::gfx;

static void expectTrue(bool cond, const char* what) {
    if (!cond) throw std::runtime_error(what);
}
static void expectNames(const std::vector<std::string>& got,
                        const std::vector<std::string>& want, const char* what) {
    if (got != want) {
        char b[128];
        std::snprintf(b, sizeof(b), "%s: %zu vs %zu calls", what, got.size(), want.size());
        throw std::runtime_error(std::string(what) + ": " + b);
    }
    for (size_t i = 0; i < got.size(); ++i) {
        if (got[i] != want[i]) {
            char b[128];
            std::snprintf(b, sizeof(b), "%s: step %zu got '%s' want '%s'",
                          what, i, got[i].c_str(), want[i].c_str());
            throw std::runtime_error(b);
        }
    }
}
static bool argEq(const TraceBackend::Call& c, size_t idx, uint64_t want) {
    return idx < c.args.size() && c.args[idx] == want;
}

// Walk the L2 producer's Recorder buffer through the L3 Executor (Dispatch
// per record, advancing by the ARM-exact PacketSize), exactly as the render
// thread (DrawThreadFunc 0x3942f0) does. Returns the number of packets run.
static size_t runWriter(const Recorder& w, Executor& exec) {
    const std::vector<uint8_t>& d = w.data();
    size_t off = 0, count = 0;
    while (off + 4 <= d.size()) {
        const size_t adv = exec.Dispatch(d.data() + off);
        if (adv == 0) break;  // unknown opcode — stop (defensive)
        off += adv;
        ++count;
    }
    expectTrue(off == d.size(), "writer walk consumed exactly the record stream");
    return count;
}

// ── Test 1: plain RGBA texture upload + use ────────────────────────────────
// ALTexture::Upload (SetImageMain upload half) emits, in order:
//   BindTexture, TexParameteri(min), TexParameteri(mag), TexParameteri(wrapS),
//   TexParameteri(wrapT), TexImage2D, BindTexture, [same 4 TexParameteri]
// ALTexture::Use (0x389d94) then emits: ActiveTexture(unit), BindTexture(name).
// The executor must replay all 13 GL calls in order, with the P2V texture name
// dereferenced (the ARM-exact seam under test).
static void test_rgba_upload_and_use() {
    TraceBackend trace;
    Executor exec(trace);

    ALTexture tex;
    Recorder w;
    tex.SetImage(64, 64, ImageFourCC::kRGBA, /*hasEtc2=*/false);
    const uint32_t texName = 0xABCD;
    std::vector<uint8_t> pixels(64 * 64 * 4, 0x11);
    tex.Upload(texName, pixels.data(), w);
    tex.Use(0, w);

    const size_t n = runWriter(w, exec);
    expectTrue(n == 13, "rgba upload+use: 13 packets");

    const auto names = trace.names();
    const std::vector<std::string> want = {
        "BindTexture", "TexParameteri", "TexParameteri", "TexParameteri", "TexParameteri",
        "TexImage2D",
        "BindTexture", "TexParameteri", "TexParameteri", "TexParameteri", "TexParameteri",
        "ActiveTexture", "BindTexture",
    };
    expectNames(names, want, "rgba upload+use sequence");

    const auto& c = trace.calls();
    // Every BindTexture binds GL_TEXTURE_2D to the uploaded name (the P2V
    // field: the producer pinned the name, the executor dereferenced it).
    for (int i : {0, 6, 12}) {
        expectTrue(argEq(c[i], 0, 0x0DE1u), "bindtexture target");
        expectTrue(argEq(c[i], 1, 0xABCDu), "bindtexture name (P2V deref)");
    }
    // The filter/wrap block (emitted twice): min=mag=NEAREST(0x2600),
    // wrapS=wrapT=REPEAT(0x2901) (the ctor defaults: minFilter_ 0, wrap_ 0).
    for (int i : {1, 2, 3, 4, 7, 8, 9, 10}) {
        expectTrue(argEq(c[i], 0, 0x0DE1u), "texparameteri target");
    }
    expectTrue(argEq(c[1], 1, 0x2801u) && argEq(c[1], 2, 0x2600u), "min filter NEAREST");
    expectTrue(argEq(c[2], 1, 0x2800u) && argEq(c[2], 2, 0x2600u), "mag filter NEAREST");
    expectTrue(argEq(c[3], 1, 0x2802u) && argEq(c[3], 2, 0x2901u), "wrapS REPEAT");
    expectTrue(argEq(c[4], 1, 0x2803u) && argEq(c[4], 2, 0x2901u), "wrapT REPEAT");
    // TexImage2D: target, level 0, internal RGBA, 64x64, border 0, RGBA, UBYTE.
    expectTrue(argEq(c[5], 0, 0x0DE1u), "teximage target");
    expectTrue(argEq(c[5], 1, 0), "teximage level 0");
    expectTrue(argEq(c[5], 2, 0x1908u), "teximage internal RGBA");
    expectTrue(argEq(c[5], 3, 64) && argEq(c[5], 4, 64), "teximage 64x64");
    expectTrue(argEq(c[5], 5, 0), "teximage border 0");
    expectTrue(argEq(c[5], 6, 0x1908u), "teximage format RGBA");
    expectTrue(argEq(c[5], 7, 0x1401u), "teximage type UBYTE");
    // ActiveTexture(0).
    expectTrue(argEq(c[11], 0, 0), "activetexture unit 0");
    printf("[PASS] L2 ALTexture -> L3 Executor: 13 GL calls, P2V name deref, exact args\n");
}

// ── Test 2: EC1A (class 2) compressed texture upload ───────────────────────
// class 2 (EC1A) takes the CompressedTexImage2D path and Upload emits a
// secondary alpha CompressedTexImage2D (half the image, offset half in). Use
// additionally binds the secondary name to unit+1.
// Upload emits: BindTexture, 4x TexParameteri, CompressedTexImage2D (primary),
//   BindTexture, 4x TexParameteri, CompressedTexImage2D (secondary alpha) = 12.
// Use (class 2) emits: ActiveTexture(0), BindTexture(name),
//   ActiveTexture(1), BindTexture(secondary) = 4. Total 16.
static void test_ec1a_compressed_upload() {
    TraceBackend trace;
    Executor exec(trace);

    ALTexture tex;
    Recorder w;
    const uint16_t W = 8, H = 8;
    tex.SetImage(W, H, ImageFourCC::kEC1A, /*hasEtc2=*/true);  // class 2, ETC2
    expectTrue(tex.FormatClass() == 2, "ec1a class 2");
    const uint32_t texName = 0x1111, secName = 0x2222;
    tex.SetSecondaryName(secName);
    // ETC2 block = 8 bytes per 4x4; 8x8 = 2 blocks = 16 bytes per half.
    std::vector<uint8_t> compressed(W * H / 2, 0x55);
    tex.Upload(texName, compressed.data(), w);
    tex.Use(0, w);

    const size_t n = runWriter(w, exec);
    expectTrue(n == 16, "ec1a upload+use: 16 packets");

    const auto names = trace.names();
    const std::vector<std::string> want = {
        "BindTexture", "TexParameteri", "TexParameteri", "TexParameteri", "TexParameteri",
        "CompressedTexImage2D",
        "BindTexture", "TexParameteri", "TexParameteri", "TexParameteri", "TexParameteri",
        "CompressedTexImage2D",  // secondary alpha (class 2)
        "ActiveTexture", "BindTexture", "ActiveTexture", "BindTexture",
    };
    expectNames(names, want, "ec1a upload+use sequence");

    const auto& c = trace.calls();
    // Primary compressed upload: ETC2 internal (0x9274), 8x8, size = 8*8/2 = 32.
    expectTrue(argEq(c[5], 2, 0x9274u), "primary compressed internal ETC2");
    expectTrue(argEq(c[5], 3, 8) && argEq(c[5], 4, 8), "primary compressed 8x8");
    expectTrue(argEq(c[5], 6, 32), "primary compressed size 32");
    // Secondary compressed upload: half size (16), same dims/internal.
    expectTrue(argEq(c[11], 2, 0x9274u), "secondary compressed internal ETC2");
    expectTrue(argEq(c[11], 6, 16), "secondary compressed size 16");
    // Use: unit 0 binds name, unit 1 binds secondaryName (P2V deref).
    expectTrue(argEq(c[12], 0, 0) && argEq(c[13], 1, 0x1111u), "use unit0 -> name");
    expectTrue(argEq(c[14], 0, 1) && argEq(c[15], 1, 0x2222u), "use unit1 -> secondary");
    printf("[PASS] L2 EC1A compressed -> L3 Executor: 16 packets, dual CompressedTexImage2D, dual bind\n");
}

// ── Test 3: SetResident(false) deletes the texture (ARM-exact DeleteTextures) ─
// The ARM-exact DeleteTextures record carries the texture NAME at op-0 (the
// dispatch hardcodes the count to 1); SetResident(false) must emit it and the
// executor must replay glDeleteTextures(name).
static void test_setresident_delete() {
    TraceBackend trace;
    Executor exec(trace);

    ALTexture tex;
    Recorder w;
    tex.SetImage(8, 8, ImageFourCC::kRGBA, false);
    const uint32_t texName = 0x7788;
    std::vector<uint8_t> pixels(8 * 8 * 4, 0);
    tex.Upload(texName, pixels.data(), w);
    tex.SetResident(true, &w);          // mark resident (no emission)
    tex.SetResident(false, &w);         // leaves resident -> emits DeleteTextures

    runWriter(w, exec);
    const auto& c = trace.calls();
    expectTrue(!c.empty() && c.back().op == "DeleteTextures", "setresident emits DeleteTextures last");
    expectTrue(argEq(c.back(), 0, 0x7788u), "deletetextures carries the name (ARM-exact)");
    printf("[PASS] L2 SetResident(false) -> L3 DeleteTextures(name): ARM-exact release\n");
}

int main() {
    test_rgba_upload_and_use();
    test_ec1a_compressed_upload();
    test_setresident_delete();
    printf("[PASS] all gfx_integration tests passed\n");
    return 0;
}
