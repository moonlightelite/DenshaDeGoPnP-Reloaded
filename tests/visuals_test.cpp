// visuals_test.cpp — Texture + mesh decode path (Visuals): ETC1 RGB8 decoder
// (Khronos spec) over the real Yamanote scene atlases (ALAR → ALTX → ALIG
// mode-1 ETC1), the AMS mesh-resource walk (BLOCK_J J10) over the real model
// archive, and the packet-level scene-texture upload path.
// Pure logic — no GL context needed (the sink is a recorder).

#include <filesystem>
#include "../src/assets/alar.h"
#include "data_dir.h"

static std::string dataBase() {
    return dgf_test::dataDir();
}
#include <filesystem>
#include "../src/assets/texture_mesh.h"
#include "../src/assets/font01_atlas.h"
#include "../src/render/draw_packet.h"
#include "../src/render/backdrop_reduce.h"
#include "../src/assets/lect_loader.h"
#include "../src/assets/jt22_loader.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

using namespace dgf;

static int g_checks = 0;
static void check(bool cond, const char* what) {
    g_checks++;
    if (!cond) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        std::exit(1);
    }
    std::printf("[PASS] %s\n", what);
}

    static const std::string kDataDir = dgf_test::dataDir();
    static const char* kData = kDataDir.c_str();

static std::vector<uint8_t> readFile(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return {};
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)),
                                std::istreambuf_iterator<char>());
}

// ── Minimal recording sink for writer round-trips ──
struct RecordSink : public DrawCommandSink {
    int texImageN = 0, bindTexN = 0, useProgramN = 0, drawArraysN = 0;
    int uniform1iN = 0, activeTexN = 0, texParamN = 0;
    int texW = 0, texH = 0;
    int lastProgram = 0;
    void onUseProgram(uint32_t p) override { useProgramN++; lastProgram = (int)p; }
    void onDrawArrays(uint32_t, int32_t, uint32_t) override { drawArraysN++; }
    void onBindTexture(uint32_t, uint32_t) override { bindTexN++; }
    void onActiveTexture(uint32_t) override { activeTexN++; }
    void onTexParameteri(uint32_t, uint32_t, int32_t) override { texParamN++; }
    void onUniform1i(int32_t, int32_t) override { uniform1iN++; }
    void onTexImage2D(uint32_t, int32_t, uint32_t, int32_t w, int32_t h, int32_t,
                      uint32_t, uint32_t, const void*) override {
        texImageN++;
        texW = w;
        texH = h;
    }
};

int main() {
    // ── 1. ETC1 decoder: synthetic vectors ──
    {
        // ── ETC1 bit-layout vectors, built from the SPEC byte layout ──
        // These vectors are hand-encoded per the OES_compressed_ETC1_RGB8
        // spec (byte3 carries diff/flip and the two table indices; bytes 4-5
        // are the pixel-index MSB plane, 6-7 the LSB plane, both column-major
        // as bit = x*4 + y). The previous versions of these vectors were
        // encoded with the DECODER's own (wrong) bit numbering, so they
        // passed against a decoder that scrambled every real texture into
        // per-pixel noise. Encoding independently from the spec is what makes
        // them a regression test rather than a tautology.
        auto uniform = [](const uint8_t blk[8], int r, int g, int b) {
            uint8_t px[4][4][3];
            if (!decodeEtc1Block(blk, px)) return false;
            for (int y = 0; y < 4; ++y)
                for (int x = 0; x < 4; ++x)
                    if (px[y][x][0] != r || px[y][x][1] != g || px[y][x][2] != b)
                        return false;
            return true;
        };

        // Individual mode, both base colors 0, table 0, all pixel indices 0.
        // Index 0 selects modifier +2 (spec table row 0 = {2,8,-2,-8}), so a
        // wholly-zero block is (2,2,2) — NOT black. The old test asserted
        // black, which only held because the old table row was {-8,-2,2,8}.
        uint8_t zeroBlock[8] = {0, 0, 0, 0, 0, 0, 0, 0};
        check(uniform(zeroBlock, 2, 2, 2), "all-zero block -> (2,2,2) (index 0 = +2)");

        // Same block but every pixel index = 2 (msb=1, lsb=0) -> modifier -2
        // -> clamps to black. Exercises the MSB plane at bytes 4-5.
        uint8_t blackBlock[8] = {0, 0, 0, 0, 0xFF, 0xFF, 0, 0};
        check(uniform(blackBlock, 0, 0, 0), "index 2 (msb plane) -> -2 -> black");

        // Individual mode, both 4-bit bases = 15 -> 255; index 0 -> +2 -> clamp.
        uint8_t whiteBlock[8] = {0xFF, 0xFF, 0xFF, 0x00, 0, 0, 0, 0};
        check(uniform(whiteBlock, 255, 255, 255), "individual-mode white -> 255");

        // Differential mode: byte3 bit 1 = diff. R1 = 31 (byte0[7:3]), deltas 0.
        // Proves diff/flip live in byte 3 and the 5-bit bases in bytes 0-2.
        uint8_t redBlock[8] = {0xF8, 0x00, 0x00, 0x02, 0, 0, 0, 0};
        check(uniform(redBlock, 255, 2, 2), "diff-mode red (byte3 bit1 = diff)");

        // Sub-block split. Individual mode: base0 = white, base1 = black.
        // Spec flipbit: flip=0 -> two 2x4 vertical halves side-by-side
        // (columns 0-1 white, columns 2-3 black); flip=1 -> two 4x2
        // horizontal halves stacked (rows 0-1 white, rows 2-3 black). The
        // pre-2026-09-23 decoder had this test reversed (the root cause of
        // the washed-out facade textures — it decoded each block with the
        // wrong half's base color + intensity table).
        {
            uint8_t blk[8] = {0xF0, 0xF0, 0xF0, 0x00, 0, 0, 0, 0};
            uint8_t px[4][4][3];
            decodeEtc1Block(blk, px);
            bool ok = true;
            for (int y = 0; y < 4; ++y)
                for (int x = 0; x < 4; ++x) {
                    const int want = (x < 2) ? 255 : 2;   // 0+2 = 2 on the dark half
                    if (px[y][x][0] != want) ok = false;
                }
            check(ok, "flip=0 -> vertical 2x4 sub-blocks (columns)");
            blk[3] = 0x01;                                 // flip = 1
            decodeEtc1Block(blk, px);
            ok = true;
            for (int y = 0; y < 4; ++y)
                for (int x = 0; x < 4; ++x) {
                    const int want = (y < 2) ? 255 : 2;
                    if (px[y][x][0] != want) ok = false;
                }
            check(ok, "flip=1 -> horizontal 4x2 sub-blocks (rows)");
        }

        // Pixel-index ordering is COLUMN-major: plane bit (x*4 + y) is pixel
        // (x, y). Bit 0 -> (0,0); bit 4 -> (1,0). A row-major decoder puts
        // bit 4 at (0,1) instead, so this vector pins the ordering.
        {
            uint8_t blk[8] = {0, 0, 0, 0, 0, 0, 0, 0x10};  // LSB plane bit 4
            uint8_t px[4][4][3];
            decodeEtc1Block(blk, px);
            check(px[0][1][0] == 8 && px[1][0][0] == 2,
                  "pixel-index plane is column-major (bit x*4+y)");
        }

        // Stream decode: 2x2 blocks of the all-zero block -> flat (2,2,2).
        uint8_t stream[32] = {0};
        uint8_t out[8 * 8 * 3];
        check(decodeEtc1Rgb8(stream, sizeof(stream), 8, 8, out),
              "2x2-block stream decodes 8x8");
        bool flat = true;
        for (size_t i = 0; i < sizeof(out); ++i)
            if (out[i] != 2) flat = false;
        check(flat, "all-zero stream -> flat uniform image");

        // Bounds: truncated stream fails; zero dims fail; partial blocks
        // (non-multiple dims) decode without overrun.
        check(!decodeEtc1Rgb8(stream, 7, 8, 8, out), "truncated stream rejected");
        check(!decodeEtc1Rgb8(stream, sizeof(stream), 0, 8, out),
              "zero width rejected");
        check(etc1StreamSize(9, 9) == 3 * 3 * 8, "ceil block math (9×9 → 3×3 blocks)");

        // The table-driven image decoder (decodeEtc1Pixels) against the per-block reference on random streams: every block mode
        // (individual/differential, both flips, all tables), interior and edge blocks (sizes that are not multiples of 4), the
        // RGBA stride (the alpha byte stays untouched) and the red-only mask decode.
        {
            uint32_t rng = 0xC0FFEEu;
            auto rnd = [&]() { rng = rng * 1664525u + 1013904223u; return static_cast<uint8_t>(rng >> 24); };
            const int sizes[][2] = {{4, 4}, {8, 8}, {9, 9}, {13, 6}, {1, 1}, {37, 21}, {64, 17}, {5, 64}};
            bool allOk = true;
            for (const auto& sz : sizes) {
                const int w = sz[0], h = sz[1];
                const size_t bx = (w + 3) / 4, by = (h + 3) / 4;
                std::vector<uint8_t> stream(bx * by * 8);
                for (auto& b : stream) b = rnd();
                std::vector<uint8_t> ref(static_cast<size_t>(w) * h * 3);
                for (size_t yb = 0; yb < by; ++yb)
                    for (size_t xb = 0; xb < bx; ++xb) {
                        uint8_t px[4][4][3];
                        decodeEtc1Block(&stream[(yb * bx + xb) * 8], px);
                        for (int y = 0; y < 4; ++y)
                            for (int x = 0; x < 4; ++x) {
                                const size_t X = xb * 4 + x, Y = yb * 4 + y;
                                if (X >= static_cast<size_t>(w) || Y >= static_cast<size_t>(h)) continue;
                                for (int c = 0; c < 3; ++c) ref[(Y * w + X) * 3 + c] = px[y][x][c];
                            }
                    }
                std::vector<uint8_t> got(ref.size(), 0xAB);
                if (!decodeEtc1Rgb8(stream.data(), stream.size(), w, h, got.data()) || got != ref) allOk = false;
                std::vector<uint8_t> rgba(static_cast<size_t>(w) * h * 4, 0x5A);
                decodeEtc1Pixels<4, false>(stream.data(), w, h, rgba.data());
                std::vector<uint8_t> red(static_cast<size_t>(w) * h, 0x77);
                decodeEtc1Pixels<1, true>(stream.data(), w, h, red.data());
                for (size_t i = 0; i < static_cast<size_t>(w) * h; ++i) {
                    if (rgba[i * 4 + 0] != ref[i * 3 + 0] || rgba[i * 4 + 1] != ref[i * 3 + 1] ||
                        rgba[i * 4 + 2] != ref[i * 3 + 2] || rgba[i * 4 + 3] != 0x5A)
                        allOk = false;
                    if (red[i] != ref[i * 3 + 0]) allOk = false;
                }
            }
            check(allOk, "table-driven ETC1 image decode == per-block reference (RGB, RGBA stride, red-only mask; edge sizes)");
        }
    }

    // ── 2. Real atlas: ALAR → ALTX → ALIG → ETC1 → RGB8 ──
    {
        // Smallest atlas: YamanoteBTextureN5.aar (4096×344, 704 KB).
        auto araw = readFile(std::string(kData) + "/YamanoteBTextureN5.aar");
        check(!araw.empty(), "N5 atlas archive loads");
        auto entries = loadAlar(araw.data(), araw.size());
        check(entries.size() == 1 && entries[0].name.find("MergeImage") != std::string::npos,
              "atlas archive holds the MergeImage.atx entry");
        auto atx = extractAlarEntry(araw.data(), araw.size(), entries[0]);
        check(atx.size() > 24 && std::memcmp(atx.data(), "ALTX", 4) == 0,
              "atx payload is an ALTX container");
        auto children = walkAltxChildren(atx.data(), atx.size());
        check(children.size() == 1, "one ALTX child (the ALIG atlas)");
        AligEtc1Image img;
        check(decodeAligEtc1Mip0(atx.data(), atx.size(), children[0].aligOffset, img),
              "ALIG ETC1 decode succeeds");
        check(img.width == 4096 && img.height == 344,
              "atlas dimensions 4096×344 (verified from the archive)");
        check(img.streamSize == etc1StreamSize(4096, 344) &&
              img.streamSize == 704512,
              "ETC1 stream size = mip0 size exactly (704512)");
        check(img.rgb8.size() == 4096 * 344 * 3,
              "RGB8 output = w*h*3");

        // Decode determinism + output sanity (coherent, not noise).
        std::vector<uint8_t> rgb2(img.rgb8.size());
        decodeEtc1Rgb8(atx.data() + img.streamOffset, img.streamSize,
                       img.width, img.height, rgb2.data());
        check(std::memcmp(img.rgb8.data(), rgb2.data(), img.rgb8.size()) == 0,
              "decode is deterministic");
        unsigned long sum = 0, same = 0, tot = 0;
        for (size_t i = 0; i < img.rgb8.size(); i += 3) {
            sum += img.rgb8[i] + img.rgb8[i + 1] + img.rgb8[i + 2];
            if (i + 3 < img.rgb8.size() && img.rgb8[i] == img.rgb8[i + 3] &&
                img.rgb8[i + 1] == img.rgb8[i + 4] && img.rgb8[i + 2] == img.rgb8[i + 5])
                same++;
            tot++;
        }
        const double mean = static_cast<double>(sum) / (img.rgb8.size());
        check(mean > 40.0 && mean < 210.0,
              "decoded atlas mean channel value in the plausible scene range");
        check(static_cast<double>(same) / tot > 0.2,
              "decoded atlas is coherent (ETC1 blocks share colors — a wrong "
              "bit layout would read as noise)");
        // The identical-neighbour fraction above is a WEAK discriminator: the
        // pre-2026-08-12c scrambled decoder still scored 0.469 against the
        // correct decoder's 0.559, which is why it passed while every texture
        // in the game rendered as per-pixel noise. The mean absolute
        // horizontal gradient separates them cleanly — measured on this exact
        // atlas: 22.47 with the wrong bit layout, 8.12 with the spec layout.
        // A natural photographic atlas is smooth along rows; noise is not.
        unsigned long long gradSum = 0, gradN = 0;
        for (int y = 0; y < img.height; ++y) {
            const uint8_t* row = img.rgb8.data() + static_cast<size_t>(y) * img.width * 3;
            for (int x = 0; x + 1 < img.width; ++x)
                for (int c = 0; c < 3; ++c) {
                    gradSum += static_cast<unsigned>(std::abs(
                        static_cast<int>(row[x * 3 + c]) - static_cast<int>(row[(x + 1) * 3 + c])));
                    gradN++;
                }
        }
        const double meanGrad = static_cast<double>(gradSum) / static_cast<double>(gradN);
        check(meanGrad < 14.0,
              "decoded atlas is SMOOTH along rows (mean |dx| < 14; scrambled "
              "ETC1 bit layout measured 22.5, correct layout 8.1)");

        // Big atlas: N0 (4096×4096). Walk + stream-size check only (full
        // decode would be 50 MB — the size math is the same code path).
        auto araw0 = readFile(std::string(kData) + "/YamanoteBTextureN0.aar");
        check(!araw0.empty(), "N0 atlas archive loads");
        auto entries0 = loadAlar(araw0.data(), araw0.size());
        auto atx0 = extractAlarEntry(araw0.data(), araw0.size(), entries0[0]);
        auto children0 = walkAltxChildren(atx0.data(), atx0.size());
        AligEtc1Image img0;
        check(parseAligEtc1Image(atx0.data(), atx0.size(), children0[0].aligOffset, img0),
              "N0 atlas ALIG header parses");
        check(img0.width == 4096 && img0.height == 4096 &&
              img0.streamSize == 8388608,
              "N0 atlas 4096×4096, mip0 = 8 MiB exactly");
    }

    // ── 3. AMS mesh-resource walk over the real model archive ──
    {
        auto mraw = readFile(std::string(kData) + "/YamanoteBModel.aar");
        check(!mraw.empty(), "model archive loads");
        auto entries = loadAlar(mraw.data(), mraw.size());
        check(entries.size() > 10000, "model archive holds the full scenery set");
        int amsSeen = 0, parsed = 0;
        size_t blocksTotal = 0;
        for (const auto& e : entries) {
            if (e.name.find(".ams") == std::string::npos) continue;
            if (amsSeen >= 250) break;    // bounded corpus sample
            amsSeen++;
            auto data = extractAlarEntry(mraw.data(), mraw.size(), e);
            try {
                auto res = parseAmsResource(data.data(), data.size());
                parsed++;
                blocksTotal += res.blocks.size();
            } catch (std::exception&) {
                /* opaque record tails stop material walks, not parses */
            }
        }

    // ── 4d. Menu-sky crossfade α curve (G8): 0 at start, linear rise,
    // clamped at 1 — the incoming backdrop draws over the committed one. ──
    {
        check(dgf::menuSkyFadeAlpha(0) == 0.0f,
              "fade starts at alpha 0");
        check(dgf::menuSkyFadeAlpha(15) > 0.49f &&
              dgf::menuSkyFadeAlpha(15) < 0.51f,
              "fade mid-point is half-way (linear)");
        check(dgf::menuSkyFadeAlpha(29) < 1.0f,
              "fade 29/30 still short of full");
        check(dgf::menuSkyFadeAlpha(30) == 1.0f &&
              dgf::menuSkyFadeAlpha(60) == 1.0f,
              "fade clamps at full after the window");
    }
    // ── 4e. Diatime clock text (BLOCK_D __update_drawtime): 24-hour wrap,
    // H/M/S fields, fixed two-digit columns. ──
    {
        char t[9];
        dgf::diatimeClockText(0, t);
        check(std::strcmp(t, "00:00:00") == 0, "zero clock renders 00:00:00");
        dgf::diatimeClockText(3661, t);
        check(std::strcmp(t, "01:01:01") == 0, "3661 s renders 01:01:01");
        dgf::diatimeClockText(86399, t);
        check(std::strcmp(t, "23:59:59") == 0, "day-1 wrap renders 23:59:59");
        dgf::diatimeClockText(86400, t);
        check(std::strcmp(t, "00:00:00") == 0, "86400 s wraps to midnight");
        // G-sensor gauge bands (BLOCK_F): green < 70, yellow 70..90, red ≥ 90.
        check(dgf::gsensorGaugePhase(0.0f) == 0 &&
              dgf::gsensorGaugePhase(69.9f) == 0,
              "gauge green below the 70 warning band");
        check(dgf::gsensorGaugePhase(70.0f) == 1 &&
              dgf::gsensorGaugePhase(89.9f) == 1,
              "gauge yellow in 70..90");
        check(dgf::gsensorGaugePhase(90.0f) == 2 &&
              dgf::gsensorGaugePhase(140.0f) == 2,
              "gauge red at/above the 90 penalty threshold");
        // Navi forecast strip (BLOCK_D D6.8): forward events tick the strip
        // in distance order; speed-limit types flag with the 5-km/h code.
        {
            int T[6] = {0x15, 0x35, 0x4d, 0x40, 0x18, 0x22};
            float P[6] = {60.0f, 150.0f, 310.0f, 640.0f, 900.0f, 4000.0f};
            float X[8]; int K[8];
            const int n = dgf::naviStripTicks(T, P, 6, 90.0f, 600.0f, X, K);
            check(n == 3, "events inside the 600 m window tick (640 m at 550 ahead)");
            check(K[0] == 1 && X[0] > 0.09f && X[0] < 0.11f,
                  "0x35 limit at 60 m ticks at 10% with the limit kind");
            check(K[1] == 1 && X[1] > 0.36f && X[1] < 0.38f,
                  "0x4d limit at 220 m ahead ticks within the window");
            check(K[2] == 1 && X[2] > 0.90f && X[2] < 0.92f,
                  "0x40 limit at 550 m ahead ticks near the strip end");
            int T2[3] = {0x4e, 0x45, 0x35};
            float P2[3] = {80.0f, 80.0f, 80.0f};
            float X2[8]; int K2[8];
            const int n2 = dgf::naviStripTicks(T2, P2, 3, 0.0f, 300.0f, X2, K2);
            check(n2 == 3 && X2[0] == X2[1] && X2[1] == X2[2],
                  "same-distance events share the tick position");
            check(dgf::naviStripTicks(T2, P2, 3, 0.0f, 0.0f, X2, K2) == 0,
                  "a zero-width forecast window emits no ticks");
        }
        // Line-select completion badge kinds (BLOCK_C slot 0xc): NEW while
        // the notice flag lives, rank badge once it clears.
        check(dgf::completionBadgeKind(0, 0) == 0,
              "no badge on an uncompleted diagram");
        check(dgf::completionBadgeKind(3, 1) == 1,
              "a fresh completion shows the NEW marker");
        check(dgf::completionBadgeKind(4, 0) == 2,
              "cleared notice flips to the rank badge (sprite id +0x15a)");
    }
        check(parsed == amsSeen, "all sampled AMS resources parse");
        check(blocksTotal > 0, "sampled corpus yields mesh blocks");

        // tree010_0.ams: single block spanning the whole tail of the file.
        for (const auto& e : entries) {
            if (e.name != "tree010_0.ams") continue;
            auto data = extractAlarEntry(mraw.data(), mraw.size(), e);
            auto res = parseAmsResource(data.data(), data.size());
            check(res.header.version == 10, "tree010 is a v10 AMS");
            check(res.blocks.size() == 1 && res.blocks[0].offset == 64 &&
                  res.blocks[0].offset + res.blocks[0].size == data.size(),
                  "tree010: one block at 64 spanning to EOF (396)");
            check(res.textureIds.size() == 1, "tree010 references one texture");
            break;
        }
        // RL00A00_0.ams: four contiguous blocks ending exactly at EOF.
        for (const auto& e : entries) {
            if (e.name != "RL00A00_0.ams") continue;
            auto data = extractAlarEntry(mraw.data(), mraw.size(), e);
            auto res = parseAmsResource(data.data(), data.size());
            check(res.blocks.size() == 4, "RL00A00 has four mesh blocks");
            bool contiguous = true;
            size_t prevEnd = 0;
            bool first = true;
            for (const auto& b : res.blocks) {
                if (!first && b.offset != prevEnd) contiguous = false;
                first = false;
                prevEnd = b.offset + b.size;
            }
            check(contiguous && prevEnd == data.size(),
                  "RL00A00 blocks are contiguous and end at EOF");
            break;
        }
    }

    // ── 4. Packet path: scene-texture upload records round-trip ──
    {
        DrawPacketWriter w;
        w.addActiveTexture(GL_TEXTURE0);
        w.addBindTexture(GL_TEXTURE_2D, 1);
        w.addTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        w.addTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        w.addTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, 64, 32, 0, GL_RGB,
                        GL_UNSIGNED_BYTE, nullptr);
        w.addUniform1i(1, 0);
        w.addUseProgram(0xABCD);
        w.addDrawArrays(GL_TRIANGLES, 0, 6);

        RecordSink sink;
        DrawPacketExecutor exec; exec.execPackets(w, sink);
        check(sink.activeTexN == 1 && sink.bindTexN == 1 && sink.texParamN == 2,
              "texture-unit/bind/param records dispatch");
        check(sink.texImageN == 1 && sink.texW == 64 && sink.texH == 32,
              "TexImage2D record carries the atlas dimensions");
        check(sink.uniform1iN == 1, "sampler uniform1i record dispatches");
        check(sink.useProgramN == 1 && sink.lastProgram == 0xABCD &&
              sink.drawArraysN == 1,
              "program + draw records follow the upload");
    }

    // ── 4b. ALIG "EC1A" decoder (ETC1 RGB + 4-bpp alpha plane): the second
    // ALIG texture variant — the BGTexture gallery's BILD/YAMA placard art
    // (256×32 banners, ~55% opacity) — identical container, fourcc "EC1A",
    // payload = ETC1 mip stream + nibble-alpha plane. ──
    {
        // Synthetic: a 4×4 image = one zero RGB block (black) + alpha
        // nibbles {0,1,15,...}: pixel0 α=0, pixel1 α=17, pixel2 α=255.
        const int w = 4, h = 4;
        std::vector<uint8_t> stream(8 + (w * h) / 2, 0);
        stream[8 + 0] = 0xf1;   // pixel0 low nibble 1 (17), pixel1 high F (255)
        uint8_t hdr[32] = {0};
        std::memcpy(hdr, "ALIG", 4);
        hdr[4] = 1;              // layout mode 1
        std::memcpy(hdr + 0x08, "EC1A", 4);
        uint32_t wd = 4, hd = 4; // mode-1 u32 dims at +0x10/+0x14
        std::memcpy(hdr + 0x10, &wd, 4);
        std::memcpy(hdr + 0x14, &hd, 4);
        uint16_t mc = 1;
        std::memcpy(hdr + 0x18, &mc, 2);
        uint32_t mipOff = 32;
        std::memcpy(hdr + 0x1c, &mipOff, 4);
        std::vector<uint8_t> alig = std::vector<uint8_t>(hdr, hdr + 32);
        alig.insert(alig.end(), stream.begin(), stream.end());
        AligEtc1Image img;
        check(decodeAligEc1aMip0(alig.data(), alig.size(), 0, img),
              "synthetic EC1A decodes (4×4, black RGB + alpha plane)");
        check(img.width == 4 && img.height == 4 && img.rgba8.size() == 64,
              "EC1A outputs width*height*4 RGBA");
        check(img.rgba8[3] == 17 && img.rgba8[7] == 255 && img.rgba8[11] == 0,
              "alpha nibbles map low-nibble 1→17, F→255, 0→0");
        // All-zero ETC1 block = individual mode, base 0, table 0, index 0 →
        // modifier +2 (see the spec vectors in section 1), so (2,2,2).
        check(img.rgba8[0] == 2 && img.rgba8[1] == 2 && img.rgba8[2] == 2,
              "zero ETC1 block decodes to the table-0/index-0 floor (2,2,2)");

        // Real gallery: all six BILD/YAMA placards decode via EC1A.
        const std::vector<uint8_t> bgraw = readFile(std::string(kData) + "/BGTexture.aar");
        check(!bgraw.empty(), "BGTexture.aar loads for EC1A corpus");
        auto entries = loadAlar(bgraw.data(), bgraw.size());
        int decoded = 0;
        for (const auto& e : entries) {
            if (e.name.rfind("BILD", 0) != 0 && e.name.rfind("YAMA", 0) != 0) continue;
            auto atx = extractAlarEntry(bgraw.data(), bgraw.size(), e);
            auto children = walkAltxChildren(atx.data(), atx.size());
            AligEtc1Image sc;
            if (!children.empty() &&
                decodeAligEc1aMip0(atx.data(), atx.size(), children[0].aligOffset, sc) &&
                sc.width == 256 && sc.height == 32) {
                ++decoded;
            }
        }
        check(decoded == 6,
              "all six BILD/YAMA placards decode at 256×32 EC1A");
    }

    // ── 4c. World-plane mask (2026-10-17): the EC1A secondary alpha stream is
    // uploaded by the original as GL_ETC1_RGB8_OES at colour size, and the
    // world FS samples its RED. So the plane mask = ETC1 red of the alpha
    // stream, NOT the nibble plane 4b keeps for the placard alpha. ──
    {
        const int w = 4, h = 4;
        std::vector<uint8_t> stream(8 + 8, 0);  // RGB block, then alpha block
        // Alpha block = individual mode with R1 = R2 = 0xF (byte 0 = 0xFF),
        // table 0, all indices 0: every texel's ETC1 red is 255. The nibble
        // read of the same byte would give 255, 255, 0, 0, ... (pixels 2+ are 0).
        stream[8 + 0] = 0xff;
        uint8_t hdr[32] = {0};
        std::memcpy(hdr, "ALIG", 4);
        hdr[4] = 1;
        std::memcpy(hdr + 0x08, "EC1A", 4);
        uint32_t wd = w, hd = h;
        std::memcpy(hdr + 0x10, &wd, 4);
        std::memcpy(hdr + 0x14, &hd, 4);
        uint16_t mc = 1;
        std::memcpy(hdr + 0x18, &mc, 2);
        uint32_t mipOff = 32;
        std::memcpy(hdr + 0x1c, &mipOff, 4);
        std::vector<uint8_t> alig(hdr, hdr + 32);
        alig.insert(alig.end(), stream.begin(), stream.end());
        AligEtc1Image img;
        check(decodeAligEc1aEtc1Mask(alig.data(), alig.size(), 0, img) &&
                  img.ec1aMaskR8.size() == static_cast<size_t>(w * h),
              "EC1A world mask decodes at colour size (w*h bytes)");
        bool allRed = !img.ec1aMaskR8.empty();
        for (uint8_t v : img.ec1aMaskR8) allRed = allRed && v >= 240;
        check(allRed,
              "EC1A world mask = ETC1 red of the alpha stream (R base 0xF "
              "reads 255 at every texel, not the nibble plane)");
    }

    // ── 3d. Scene-atlas format survey across ALL FOUR LINES (2026-08-13
    // FLAG 5).  The slot-0 scene atlas — the one the run-start loader
    // uploads for the track view — is ETC1 on Yamanote-B / Chuo / Tokaido
    // but EC1A on Osaka and Yamanote-A.  The ETC1-only loader rejected the
    // EC1A ones silently, so those runs kept the previously uploaded
    // atlas (at boot: the 4096×344 YamanoteB N5 tile strip), which is what
    // the "banded ribbon on Osaka" defect actually was.  These checks lock
    // BOTH halves: that the ETC1-only path really does fail on Osaka (so
    // the test discriminates) and that decodeAligSceneRgb8 succeeds on
    // every line's slot-0 atlas at its own authored dimensions. ──
    {
        struct Row { const char* file; int w; int h; bool ec1a; };
        const Row rows[] = {
            {"/YamanoteBTextureD0.aar", 4096, 4096, false},
            {"/YamanoteATextureD0.aar", 4096, 2256, true},
            {"/ChuoTextureD0.aar",      4096, 4096, false},
            {"/OsakaTextureD0.aar",     4096, 2384, true},
            {"/TokaidoTextureD0.aar",   4096, 4096, false},
            {"/OsakaTextureN0.aar",     4096, 2384, true},
            {"/YamanoteATextureN0.aar", 4096, 2256, true},
        };
        for (const Row& r : rows) {
            std::string msg;
            const std::vector<uint8_t> raw = readFile(std::string(kData) + r.file);
            msg = std::string("corpus present: ") + r.file;
            check(!raw.empty(), msg.c_str());
            auto ents = loadAlar(raw.data(), raw.size());
            auto atx = extractAlarEntry(raw.data(), raw.size(), ents.at(0));
            auto kids = walkAltxChildren(atx.data(), atx.size());
            msg = std::string("ALTX child present: ") + r.file;
            check(!kids.empty(), msg.c_str());
            AligEtc1Image etc;
            const bool etcOk = decodeAligEtc1Mip0(atx.data(), atx.size(),
                                                  kids[0].aligOffset, etc);
            // Discrimination: the pre-fix (ETC1-only) path must fail on
            // exactly the EC1A atlases and succeed on the ETC1 ones.
            msg = std::string("ETC1-only decode ") +
                  (r.ec1a ? "REJECTS " : "accepts ") + r.file;
            check(etcOk == !r.ec1a, msg.c_str());
            AligEtc1Image img;
            msg = std::string("scene decode (ETC1 or EC1A) succeeds: ") + r.file;
            check(decodeAligSceneRgb8(atx.data(), atx.size(), kids[0].aligOffset, img),
                  msg.c_str());
            msg = std::string("authored dimensions preserved: ") + r.file;
            check(img.width == r.w && img.height == r.h, msg.c_str());
            msg = std::string("RGB8 buffer sized for the real atlas: ") + r.file;
            check(img.rgb8.size() == static_cast<size_t>(r.w) * r.h * 3, msg.c_str());
            if (r.ec1a) {
                // The EC1A scene decode (straight into rgb8) must carry the same colours as decodeAligEc1aMip0's RGBA image.
                AligEtc1Image rgba;
                bool same = decodeAligEc1aMip0(atx.data(), atx.size(), kids[0].aligOffset, rgba) &&
                            rgba.rgba8.size() == static_cast<size_t>(r.w) * r.h * 4 && img.hasEc1aAlpha;
                for (size_t i = 0; same && i < static_cast<size_t>(r.w) * r.h; ++i)
                    same = img.rgb8[3 * i + 0] == rgba.rgba8[4 * i + 0] && img.rgb8[3 * i + 1] == rgba.rgba8[4 * i + 1] &&
                           img.rgb8[3 * i + 2] == rgba.rgba8[4 * i + 2];
                msg = std::string("EC1A scene decode == EC1A RGBA colours: ") + r.file;
                check(same, msg.c_str());
            }
        }
    }

    // ── 4c. Overspeed warning pulse math (BLOCK_D D6.5 procSpeedMeter):
    // 120-frame cycle, visible while the counter is below 0x3d, vertical
    // slide 0x80 - (c*0x80)/0x3c over the visible half. ──
    {
        bool vis = true; int y = -1;
        overspeedPulsePhase(0, vis, y);
        check(vis && y == 0x80, "pulse frame 0: visible at top (y=0x80)");
        overspeedPulsePhase(30, vis, y);
        check(vis && y == 0x80 - (30 * 0x80) / 0x3c,
              "pulse frame 30: visible at the triangle mid-slide");
        overspeedPulsePhase(60, vis, y);
        check(vis && y == 0, "pulse frame 60: visible at the slide bottom");
        overspeedPulsePhase(61, vis, y);
        check(!vis, "pulse frame 61: icon hidden (61/120 duty)");
        overspeedPulsePhase(119, vis, y);
        check(!vis, "pulse frame 119: icon hidden before the cycle end");
        overspeedPulsePhase(120, vis, y);
        check(vis && y == 0x80, "pulse wraps at 120 back to visible top");
        overspeedPulsePhase(-5, vis, y);
        check(vis && y == 0x80, "negative frame clamps to the cycle start");
    }

    // ── D5 digit-font atlas (font01.txm, the shipped HUD digit strip) ──
    {
        std::ifstream f(dataBase() + "/cddata/font/"
                        "font01.txm", std::ios::binary);
        std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)),
                                 std::istreambuf_iterator<char>());
        dgf::Font01Atlas fa;
        check(dgf::decodeFont01Atlas(raw.data(), raw.size(), fa) && fa.valid,
              "font01: the shipped digit strip decodes to a valid atlas");
        check(fa.width == 512 && fa.height == 57,
              "font01: the strip is the 512x57 glyph row");
        // 32 glyph cells at the 16-px pitch; the digits 0-9 live in cells
        // 0-9 and every one has ink (the census 177/361/397/453/511/471
        // marks the ascending 0-9 layout; cell 1 = the '1' face)
        int cellsWithInk = 0;
        for (int c = 0; c < 32; c++) if (fa.glyphs[c].inkCount > 0) cellsWithInk++;
        check(cellsWithInk == 32,
              "font01: all 32 glyph cells carry ink");
        check(fa.hasDigit(0) && fa.hasDigit(9) &&
              fa.glyphs[0].inkCount == 177 &&
              fa.glyphs[1].inkCount == 361 &&
              fa.glyphs[2].inkCount == 397,
              "font01: digit cells 0-2 carry the strip's exact ink census "
              "(177/361/397)");
        check(fa.glyphs[1].inkMaxY > 45 && fa.glyphs[1].inkMinY < 5,
              "font01: the '1' cell spans the strip height (tall face)");
    }

    // ── G11 lecture screens (cddata/2d/lect_mem.dat, the shipped how-to
    // page archive): 20 texclut objects; the 0x1313/0x1414 type tags pin
    // the plane strides. The first eight 184x155 pages are the full
    // how-to screens; the 0x1414 pieces carry the 208/192/104/32-px
    // sub-graphics. The CLUT carries the opaque alpha flag (>= 0x80) and
    // the pure-white text pixels survive in the surface. Rejects garbage. ──
    {
        std::ifstream f(dgf_test::dataDir() + "//cddata/2d/"
                        "lect_mem.dat", std::ios::binary);
        std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)),
                                 std::istreambuf_iterator<char>());
        std::vector<dgf::LectPage> pages;
        check(dgf::decodeLectMem(raw.data(), raw.size(), pages) == 20,
              "lect: the shipped lect_mem archive decodes to 20 pages");
        check(static_cast<int>(pages.size()) == 20 &&
              pages[0].type == 0x1313 &&
              pages[0].width == 184 && pages[0].rows == 155 &&
              pages[0].rgba.size() == 184u * 155u,
              "lect: page 0 is the 184x155 0x1313 how-to screen");
        check((pages[0].rgba[0] >> 24) == 0x00u &&
              (pages[0].rgba[pages[0].rgba.size() / 2] >> 24) == 0x80u,
              "lect: the CLUT carries both the transparent (0x00) and the "
              "opaque (0x80) alpha classes into the surface");
        check(std::find(pages[0].rgba.begin(), pages[0].rgba.end(),
                        0x80ffffffu) != pages[0].rgba.end(),
              "lect: the page-0 CLUT's pure white text pixels are present");
        check(pages[7].type == 0x1313 && pages[7].width == 184,
              "lect: eight 184x155 full pages (0..7) head the archive");
        check(pages[8].type == 0x1414 && pages[8].width == 104 &&
              pages[8].rows == 100 &&
              pages[14].width == 208 && pages[14].rows == 232 &&
              pages[19].width == 32 && pages[19].rows == 42,
              "lect: the 0x1414 pieces are 4-bit T4 (16-entry CLUT, two "
              "texels per byte) and decode at their header widths "
              "(104/208/32 px) with the full plane rows");
        uint8_t junk[64];
        std::memset(junk, 0xAB, sizeof junk);
        dgf::LectPage bad;
        check(!dgf::decodeLectPage(junk, sizeof junk, bad),
              "lect: garbage objects are rejected");
    }

    // ── The 2D-mem screen family (the same texclut page format as the
    // lecture): menu/title/end/game2d/com archives all decode with the
    // same loader; title obj0 is the real 336x210 title art, the menu
    // carries 600-px menu screens, end_mem the 500+ ranking plates. ──
    {
        const struct { const char* rel; int objs; } fam[] = {
            {"cddata/menu/title_mem.dat", 4},
            {"cddata/menu/menu_mem_us.dat", 681},  // 706 records; 25 are
                                                  // sub-header stubs
            {"cddata/2d/end_mem.dat", 311},
            {"cddata/2d/game2d_mem.dat", 855},
            {"cddata/common/com_mem.dat", 106},
        };
        int total2d = 0;
        for (const auto& f : fam) {
            std::ifstream fh(std::string(dgf_test::dataDir() + "//")
                             + f.rel, std::ios::binary);
            std::vector<uint8_t> raw((std::istreambuf_iterator<char>(fh)),
                                     std::istreambuf_iterator<char>());
            std::vector<dgf::LectPage> pages;
            const size_t got = dgf::decodeLectMem(raw.data(), raw.size(), pages);
            check(got == static_cast<size_t>(f.objs),
                  "2dmem: archive object count matches the shipped corpus");
            total2d += (int)got;
        }
        check(total2d == 4 + 681 + 311 + 855 + 106,
              "2dmem: the 2D-memory family totals the shipped plane corpus");
        // The title's obj0 = the full title art (0x1313, 336x210).
        std::ifstream tfh(dgf_test::dataDir() + "//cddata/menu/"
                          "title_mem.dat", std::ios::binary);
        std::vector<uint8_t> traw((std::istreambuf_iterator<char>(tfh)),
                                  std::istreambuf_iterator<char>());
        std::vector<dgf::LectPage> tpages;
        dgf::decodeLectMem(traw.data(), traw.size(), tpages);
        check(tpages[0].type == 0x1313 && tpages[0].width == 336 &&
              tpages[0].rows == 210 && tpages[0].rgba.size() == 336u * 210u,
              "2dmem: title obj0 is the 336x210 real title screen plane");
    }


    // ── V15: the per-line 2d/bg menu backdrops (yamNN/chuNN/osaNN/tokNN)
    // are real 600x420 T8 screens (fully opaque) — the gallery-fed menu
    // backdrop path. ──
    {
        int count2d = 0;
        for (const char* pref : {"yam", "chu", "osa", "tok"}) {
            for (int i = 0; i < 16; ++i) {
                char nm[24];
                std::snprintf(nm, sizeof nm, "%s%02d.txm", pref, i);
                std::ifstream fh(std::string(
                    dgf_test::dataDir() + "//cddata/2d/bg/") + nm,
                    std::ios::binary);
                if (!fh) continue;
                std::vector<uint8_t> raw((std::istreambuf_iterator<char>(fh)),
                                         std::istreambuf_iterator<char>());
                auto dec = dgf::decodeTxmToRgba(raw.data(), raw.size());
                const int w = std::get<0>(dec), h = std::get<1>(dec);
                if (w == 600 && h == 420) count2d++;
            }
        }
        check(count2d == 52,
              "2dbg: the shipped per-line backdrop sets decode to 600x420 screens");
        // yam00 = the Yamanote's menu screen: fully opaque T8 art.
        std::ifstream fh(dgf_test::dataDir() + "//cddata/2d/bg/"
                         "yam00.txm", std::ios::binary);
        std::vector<uint8_t> raw((std::istreambuf_iterator<char>(fh)),
                                 std::istreambuf_iterator<char>());
        auto dec = dgf::decodeTxmToRgba(raw.data(), raw.size());
        const std::vector<uint8_t>& pix = std::get<2>(dec);
        bool anyOpaque = false;
        for (size_t k = 0; k + 4 <= pix.size() && k < 4096; k += 4) {
            if (pix[k + 3] != 0) { anyOpaque = true; break; }
        }
        check(anyOpaque, "2dbg: yam00 decodes with real opaque pixels");
    }

    // ── jt22: the shipped 22-px Japanese font (cddata/font/jt22.pak)
    // decodes into the 6,564-code Shift-JIS deck + the 272-byte 2-bpp
    // cells; the deck position IS the glyph index. 0x8140 = the blank
    // space cell (no ink), 0x8141 = the 、 comma stroke. ──
    {
        const std::string pakPath =
            dgf_test::dataDir() + "//cddata/font/jt22.pak";
        std::ifstream pf(pakPath, std::ios::binary);
        std::vector<uint8_t> praw((std::istreambuf_iterator<char>(pf)),
                                  std::istreambuf_iterator<char>());
        dgf::Jt22Font jt;
        check(dgf::decodeJt22Pak(praw.data(), praw.size(), jt) &&
              jt.glyphCount() == 6564,
              "jt22: the shipped pak decodes to the 6,564-code deck");
        check(jt.cells.size() == 6564u * dgf::Jt22Font::kCellBytes &&
              jt.codes.front() == 0x8140,
              "jt22: the deck opens at Shift-JIS 0x8140 with whole 272-B cells");
        uint8_t r1[16 * 17 * 4];
        check(jt.glyphIndex(0x8140) == 0 &&
              jt.glyphRgba(0x8140, r1) && r1[3] == 0,
              "jt22: 0x8140 is the blank space cell (index 0, no ink)");
        check(jt.glyphIndex(0x8141) == 1 &&
              jt.glyphRgba(0x8141, r1),
              "jt22: 0x8141 is the 、 comma (index 1)");
        int lr = 0, ul = 0;
        for (int r = 0; r < 17; ++r) {
            for (int x = 0; x < 16; ++x) {
                if (r1[(r * 16 + x) * 4 + 3]) {
                    if (r < 8 && x < 8) ul++; else lr++;
                }
            }
        }
        check(lr > 0 && ul == 0,
              "jt22: the 、 glyph's ink sits in the lower-right stroke");
        check(jt.glyphIndex(0xFFFF) < 0,
              "jt22: absent codes return no glyph (binary search)");
    }

    // ── Station-result backdrop reduction (2026-08-12m) ──
    // The panel stretches its real-art backdrop over the whole framebuffer.
    // Sampling the 4096x4096 atlas at that minification with no mip chain
    // cost 2.3 s/frame on the test machine's V3D, so the ~600-frame
    // shortReplayMapFunc walk after EVERY station stop stalled for minutes
    // and read as a hang at the first stop. The renderer must upload a
    // REDUCED copy; these lock the reduction the fix depends on.
    {
        // A 4096x4096 atlas — the real scene-atlas dimension — must come out
        // no larger than the 512-texel cap on either axis.
        int rw = 0, rh = 0;
        std::vector<uint8_t> big(static_cast<size_t>(64) * 64 * 3, 0);
        // 64x64 stands in for the shape check; the cap math is dimension-only.
        std::vector<uint8_t> red = reduceRgb8(big.data(), 64, 64, 512, rw, rh);
        check(rw == 64 && rh == 64 && red.size() == big.size(),
              "backdrop: an already-small image is passed through unreduced");

        red = reduceRgb8(big.data(), 64, 64, 16, rw, rh);
        check(rw == 16 && rh == 16 &&
              red.size() == static_cast<size_t>(16) * 16 * 3,
              "backdrop: a 64x64 source reduces to the 16-texel cap");

        // Block averaging: a 2x2 image of known values halves to their mean.
        const uint8_t quad[2 * 2 * 3] = {
            0, 0, 0,      100, 100, 100,
            200, 200, 200, 40,  40,  40,
        };
        red = reduceRgb8(quad, 2, 2, 1, rw, rh);
        check(rw == 1 && rh == 1 && red.size() == 3,
              "backdrop: a 2x2 source reduces to a single texel");
        check(red[0] == (0 + 100 + 200 + 40) / 4 && red[1] == red[0] &&
              red[2] == red[0],
              "backdrop: the reduced texel is the box AVERAGE of its block");

        // The real cap, applied to the real atlas dimension: 4096 -> 512.
        // (Built from a cheap synthetic buffer; only the sizing is asserted.)
        std::vector<uint8_t> atlas(static_cast<size_t>(4096) * 4096 * 3, 7);
        red = reduceRgb8(atlas.data(), 4096, 4096, 512, rw, rh);
        check(rw == 512 && rh == 512,
              "backdrop: the 4096x4096 scene atlas reduces to 512x512 "
              "(the panel stretch becomes a magnification)");
        check(red[0] == 7 && red[red.size() - 1] == 7,
              "backdrop: a constant source reduces to the same constant");
        check(reduceRgb8(nullptr, 4096, 4096, 512, rw, rh).empty() &&
              rw == 0 && rh == 0,
              "backdrop: a null source yields no backdrop (no upload armed)");
    }

    std::printf("visuals: %d checks passed\n", g_checks);
    return 0;
}
