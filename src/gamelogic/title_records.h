// Title records (menus_b Stage 2b): the six titleman sprite records of the original's title state 7, and the
// placeholder textures that let the sprite drain draw them.
//
// Source: __tm_title (state 7, 0x1f10d4, Ghidra decompile). On its first call (*(titleman + 8) == 0) it cancels the
// old slots, then calls entrySprite six times (window 0x0, the default 2D window) into the titleman slots +0x1c..+0x30:
//   A +0x1c  head page 0, descriptor 0x609058 (&__tm_title::sp)
//   B +0x20  head page 0, descriptor 0x609058; then its colour words +0x30..+0x4f are zeroed, +0x08 += 1, +0x1c = 0x92
//   C +0x24  head page 1, descriptor 0x609088
//   D +0x28  head page 2, descriptor 0x6090b8
//   E +0x2c  head page 2, descriptor 0x6090b8; then its even colour words take the top byte 0x20 (low 24 bits kept),
//            +0x08 += 1, +0x1c = 0x18e
//   F +0x30  head page 3, descriptor 0x6090e8; its colour words follow the shadow's prompt byte (setPrompt)
// Then *(titleman + 8) = 1. The drain draws A, C, D, E and F (B has alpha 0, so the drain gate drops it).
//
// Nothing here draws. The records reach the screen only through the sprite drain (sortSprite, then the menu batch in
// main.cpp). Stage 2c: the title BG is drawn first by the overlay (gl_renderer.h, title branch), then the batch. F's
// texture is bound to the atlas band (bindAtlas), so the band is drawn once, by F. The other records keep a 1x1 texel
// of alpha 0, which adds nothing (the sprite fragment is tex.a * uColor.a, textured_fragment_shader.h).
//
// The title pack (title_mem.dat, cd index 0xd) is not loaded in the port: queueTxmDatIDCB is a stub. The heads are
// therefore placeholder 16-byte TXM headers carrying the original's sizes; entrySprite copies width and height from them.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "assets/allz.h"                // allzDecompress
#include "assets/dat_loader.h"          // parseDat
#include "assets/texture_mesh.h"        // decodeTxmToRgba
#include "gamelogic/native_ports.h"     // dgf::entrySprite, dgf::cancelSprite, RegSprite
#include "graphics/com_mem_registry.h"  // dgf::gfx::comMemTexRegistry, ComMemTexEntry
#include "graphics/com_mem_textures.h"  // dgf::gfx::s_comMemUpload
#include "graphics/sprite_batch.h"      // dgf::gfx::spritebatch::SpritePendingDraws, SpriteDrawRec

namespace dgf::titlerec {

// The four static _regsprite descriptors of __tm_title: 0x609058 (&__tm_title::sp), 0x609088, 0x6090b8 and 0x6090e8.
// Their fields at runtime (ts1/orig_dump.out, the title gdb read at counter 303): flags 0x8001, field04 0x3c (depth
// 60/256), field08/field0c the position, field10 the colour (0x80808080; 0x00808080 for F, whose alpha is 0 at entry),
// crop -1/-1, field20 = field24 = 0x1000, field28 = 0.
inline constexpr RegSprite kSpA{0x8001u, 0x3c, 1000, 130, static_cast<int32_t>(0x80808080u), 0, -1, -1, 0x1000, 0x1000, 0};
inline constexpr RegSprite kSpC{0x8001u, 0x3c, -300, 346, static_cast<int32_t>(0x80808080u), 0, -1, -1, 0x1000, 0x1000, 0};
inline constexpr RegSprite kSpD{0x8001u, 0x3c, -500, 394, static_cast<int32_t>(0x80808080u), 0, -1, -1, 0x1000, 0x1000, 0};
inline constexpr RegSprite kSpF{0x8001u, 0x3c, 300, 210, static_cast<int32_t>(0x00808080u), 0, -1, -1, 0x1000, 0x1000, 0};

// The four title heads: 16-byte TXM headers (8 words) copied from the original's heads at 0x366c900 (page 0),
// 0x367e0b0 (page 1), 0x367f700 (page 2) and 0x3681660 (page 3), in the title gdb read (ts1/orig_dal.out, counter 303).
// Only width0 (word 1) and height0 (word 2) are read, by entrySprite and by the registry entry.
inline uint16_t kHead0[8] = {0x1313, 0x0150, 0x00d2, 0x3920, 0x0100, 0x0010, 0x0010, 0x3900};  // 336 x 210
inline uint16_t kHead1[8] = {0x1414, 0x00b0, 0x0040, 0x3920, 0x0100, 0x0008, 0x0002, 0x3900};  // 176 x 64
inline uint16_t kHead2[8] = {0x1414, 0x0238, 0x001c, 0x3920, 0x0100, 0x0008, 0x0002, 0x3900};  // 568 x 28
inline uint16_t kHead3[8] = {0x1414, 0x02ec, 0x01a4, 0x3920, 0x0100, 0x0008, 0x0002, 0x3900};  // 748 x 420

// The GL name that every placeholder head resolves to: one 1x1 texel, alpha 0. Made once at boot (main.cpp, right after
// the com_mem registration, in the same context window). 0 means none; then no records are built.
inline uintptr_t& placeholderGl() {
    static uintptr_t gl = 0;
    return gl;
}
inline void setPlaceholderGl(uintptr_t gl) { placeholderGl() = gl; }
inline uintptr_t makePlaceholder() {
    static const uint8_t kTexel[4] = {0, 0, 0, 0};
    return dgf::gfx::s_comMemUpload ? dgf::gfx::s_comMemUpload(kTexel, 1, 1) : 0;
}

// DGF_TITLE_DAL_DBG (default off): print each pending draw of the menu batch, keyed by the shadow counter. Read-only.
inline bool dalDbg() {
    static const bool on = std::getenv("DGF_TITLE_DAL_DBG") != nullptr;
    return on;
}

enum : int { kA = 0, kB, kC, kD, kE, kF, kN };

struct Recs {
    bool live = false;     // the six records exist: built on the first state-7 call, torn down at the Title exit
    void* rec[kN] = {};    // the entrySprite results, in the titleman slots +0x1c..+0x30
    uint32_t tex[kN] = {}; // +0x50 at build time: the ownership key that a teardown checks before it cancels a slot
    bool atlasBound = false; // Stage 2c: F's registry entry is bound to the atlas band (bindAtlas)
};

// The title pack's first three pages as real textures (title_mem.dat, CD file 0xd, __tm_read 0x1f13f8: queueTxmDatIDCB): the records A / C / D / E are parked off screen at the title (x 1552 / -539 / -1218) but
// the original draws them with their own textures (the GL recorder's uploads 336x210 / 176x64 / 568x28, type 0x1401 = RGBA8; the port drew a 1x1 transparent placeholder: the records' texture token and size
// differed in every title frame). The pages are created like the other boot-time pages (CreateALTexture 0x197a2c with ConvTextureUse16 clear): the PSM_T8 page with the T8 CLUT order swizzle, the palette alpha
// min(2a, 255), full 8-bit channels, and the two PSM_T4 pages as RGBA8 as well (no 4444 packing: that is the com_mem pack's T4 class, readCommonTexture's param_2 = true path). tools/lane/mseq_texcmp.py: the
// decode below equals the original's uploaded payloads of the three textures texel for texel (0 of 282240 / 45056 / 63616 bytes differ). DGF_TITLE_PACK_TEX=0 keeps the placeholders.
inline std::array<uintptr_t, 3>& packGl() {
    static std::array<uintptr_t, 3> gl{};
    return gl;
}
inline size_t registerPackTextures(const std::string& dataPath) {
    const char* e = std::getenv("DGF_TITLE_PACK_TEX");
    if (e && e[0] == '0') return 0;
    std::ifstream f(dataPath + "/cddata/menu/title_mem.dat", std::ios::binary);
    if (!f) return 0;
    const std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (raw.size() < 8) return 0;
    const std::vector<uint8_t> dec = allzHeaderCheck(raw.data(), raw.size()) > 0 ? allzDecompress(raw.data(), raw.size()) : raw;
    if (dec.size() < 8) return 0;
    const DatContainer c = parseDat(dec.data(), dec.size());
    size_t n = 0;
    for (uint32_t i = 0; i < 3 && i < c.entryCount; ++i) {
        try {
            const auto blob = c.getEntryData(i);
            auto [w, h, rgba] = decodeTxmToRgba(blob.data(), blob.size(), /*unswizzleT8=*/true);
            if (rgba.empty() || w <= 0 || h <= 0) continue;
            for (size_t px = 3; px < rgba.size(); px += 4) rgba[px] = static_cast<uint8_t>(std::min<uint32_t>(255u, rgba[px] * 2u));
            if (dgf::gfx::s_comMemUpload) {
                packGl()[i] = dgf::gfx::s_comMemUpload(rgba.data(), w, h);
                ++n;
            }
        } catch (const std::exception&) {
            continue;
        }
    }
    return n;
}

// The registry entry of a head: the placeholder GL name (or the title pack's real page for the heads 0 / 1 / 2) and the head's size (writeSpriteBatchPackets reads the size
// to normalise the source rectangle). The drain's gate needs a non-zero GL name (sprite_drain.h, texHandle != 0).
inline void registerHead(const uint16_t* head) {
    dgf::gfx::ComMemTexEntry e;
    e.gl = placeholderGl();
    if (head == kHead0 && packGl()[0] != 0) e.gl = packGl()[0];
    if (head == kHead1 && packGl()[1] != 0) e.gl = packGl()[1];
    if (head == kHead2 && packGl()[2] != 0) e.gl = packGl()[2];
    e.w = static_cast<int>(static_cast<int16_t>(head[1]));
    e.h = static_cast<int>(static_cast<int16_t>(head[2]));
    dgf::gfx::comMemTexRegistry()[static_cast<const void*>(head)] = e;
}

// Stage 2c: F draws the atlas band. The atlas is TitleMenu.atx (1024x464, the overlay's titleMenuTex_). The band is its
// region (0,0,328,39): the child texture 0x520000 of the decompressed file, bounds at offset 0x18. The quad sits at F's
// position plus (-335, +32) in SpBase units, the overlay's band origin (gl_renderer.h, trace line 9035: local x -335..-7,
// y 32..71, with F at (300,210) in the DAL dump, counters 320 and 321).
inline constexpr int kAtlasW = 1024, kAtlasH = 464;
inline constexpr int kBandW = 328, kBandH = 39;
inline constexpr float kBandOx = -335.0f, kBandOy = 32.0f;

// Binds F's registry entry to the atlas GL name (the lect-pool name of titleMenuTex_, made by the BG draw of the same
// frame). Returns true while bound. Without a name, or when the records are not live, F goes back to its placeholder.
// Called on the main thread between the BG job and the sprite job (the job pool blocks until each job is done).
inline bool bindAtlas(Recs& r, uintptr_t gl) {
    if (!r.live || gl == 0) {
        if (r.atlasBound) { registerHead(kHead3); r.atlasBound = false; }
        return false;
    }
    dgf::gfx::ComMemTexEntry e;
    e.gl = gl;
    e.w = kAtlasW;
    e.h = kAtlasH;
    e.rx = 0;
    e.ry = 0;
    e.rw = kBandW;
    e.rh = kBandH;
    e.ox = kBandOx;
    e.oy = kBandOy;
    dgf::gfx::comMemTexRegistry()[static_cast<const void*>(kHead3)] = e;
    r.atlasBound = true;
    return true;
}

// Cancels the records this module built and forgets them. A slot is cancelled only while it is still active and still
// carries its texture handle, so a slot that another flow took is left alone. Also the original's counter-30 release of
// the title sprites (state 11, 0x1f14a8).
inline void teardown(Recs& r) {
    for (int i = 0; i < kN; ++i) {
        if (r.rec[i] == nullptr) continue;
        const bool own = dgf::gfx::spritedrain::recLoad(r.rec[i], 0x04) == 1u &&
                         dgf::gfx::spritedrain::recLoad(r.rec[i], 0x50) == r.tex[i];
        if (own) dgf::cancelSprite(&r.rec[i]);
        r.rec[i] = nullptr;
    }
    if (r.atlasBound) { registerHead(kHead3); r.atlasBound = false; }   // Stage 2c: F back to its placeholder
    r.live = false;
}

// The first __tm_title call (0x1f10d4, S == 0): six entrySprite calls in the order A, B, C, D, E, F, then the B and E
// writes of the same call. Returns false when the records could not be built (the placeholder, or a full pool).
inline bool create(Recs& r) {
    if (r.live) return true;
    if (placeholderGl() == 0) {
        if (dalDbg()) std::fprintf(stderr, "[tdal] no placeholder GL name: the title records are not built\n");
        return false;
    }
    registerHead(kHead0);
    registerHead(kHead1);
    registerHead(kHead2);
    registerHead(kHead3);
    r.atlasBound = false;   // Stage 2c: the heads are placeholders again until bindAtlas
    void* const heads[kN] = {kHead0, kHead0, kHead1, kHead2, kHead2, kHead3};
    const RegSprite* const sps[kN] = {&kSpA, &kSpA, &kSpC, &kSpD, &kSpD, &kSpF};
    for (int i = 0; i < kN; ++i) {
        r.rec[i] = dgf::entrySprite(nullptr, heads[i], sps[i]);
        if (r.rec[i] == nullptr) {
            if (dalDbg()) std::fprintf(stderr, "[tdal] entrySprite failed for record %d: the title records are not built\n", i);
            teardown(r);
            return false;
        }
        r.tex[i] = dgf::gfx::spritedrain::recLoad(r.rec[i], 0x50);
    }
    using dgf::gfx::spritedrain::recLoad;
    using dgf::gfx::spritedrain::recStore;
    void* const b = r.rec[kB];
    void* const e = r.rec[kE];
    // B: colour words +0x30..+0x4f zeroed (the four pairs), +0x08 += 1 (depth 61/256), +0x1c = 0x92.
    for (uint32_t off = 0x30; off <= 0x48; off += 8) {
        recStore(b, off, 0);
        recStore(b, off + 4, 0);
    }
    recStore(b, 0x08, recLoad(b, 0x08) + 1);
    recStore(b, 0x1c, 0x92);
    // E: the even colour words take the top byte 0x20 (the low 24 bits kept), +0x08 += 1, +0x1c = 0x18e.
    for (uint32_t off = 0x30; off <= 0x48; off += 8) {
        recStore(e, off, (recLoad(e, off) & 0x00ffffffu) | 0x20000000u);
    }
    recStore(e, 0x08, recLoad(e, 0x08) + 1);
    recStore(e, 0x1c, 0x18e);
    r.live = true;
    return true;
}

// F's colour words take the shadow's prompt byte as their top byte, on every frame of states 8, 9 and 11
// (0x1f0f90, 0x1f0ec0, 0x1f14a8). The low 24 bits are kept.
inline void setPrompt(Recs& r, int promptAlpha) {
    if (!r.live || r.rec[kF] == nullptr) return;
    void* const f = r.rec[kF];
    for (uint32_t off = 0x30; off <= 0x48; off += 8) {
        const uint32_t w = dgf::gfx::spritedrain::recLoad(f, off);
        dgf::gfx::spritedrain::recStore(f, off, (w & 0x00ffffffu) | (static_cast<uint32_t>(promptAlpha & 0xff) << 24));
    }
}

// The pending draws of the menu batch, as DALSpriteExecCommand left them (one line per draw).
inline void dumpPending(int counter, int screen,
                        const std::vector<dgf::gfx::spritebatch::SpriteDrawRec>& pending) {
    for (size_t i = 0; i < pending.size(); ++i) {
        const auto& c = pending[i].cmd;
        uint32_t ca = 0;
        uint32_t dp = 0;
        std::memcpy(&ca, &c.colorA, sizeof ca);
        std::memcpy(&dp, &c.depth, sizeof dp);
        std::fprintf(stderr,
                     "[tdal] counter=%d screen=%d i=%zu w=%u h=%u posX=%.1f posY=%.1f cropW=%.1f cropH=%.1f "
                     "colorA=0x%08x depth=0x%08x\n",
                     counter, screen, i, static_cast<unsigned>(c.width), static_cast<unsigned>(c.height),
                     c.posX, c.posY, c.cropW, c.cropH, ca, dp);
    }
    std::fflush(stderr);
}

}  // namespace dgf::titlerec
