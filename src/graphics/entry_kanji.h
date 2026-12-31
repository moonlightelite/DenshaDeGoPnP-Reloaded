// src/graphics/entry_kanji.h - the kanji glyph pipeline: entryKanji
// (0x1e1f44) byte-exact, kanjiHanToZen (0x1e23ec) with the ELF-extracted
// zenkaku pair tables, the real FontTransImage bake into the tempword
// texture, and the host binder that wires the whole pipeline to the live
// GL path (bindKanjiGlyphPipeline, called once from main.cpp after
// initKanji(0x200)).
//
// ── entryKanji (0x1e1f44) ────────────────────────────────────────────────────
// Verified instruction-by-instruction against the ORIG disassembly
// (001e1f44..001e2096). The glyph-slot pool walk (kmBuff_search+0x50 start,
// the 0xffff sentinel, the full-wrap exit), the big-endian Shift-JIS code
// pair, the searchKanjiType classify + the type-4 hankaku reclass
// (kanjiHanToZen(text[0])), the 15-word slot fill (+0x06 code, +0x08 type,
// +0x00 win, +0x10 mode, +0x14 x, +0x18 y, +0x48 = 0x1ac0c5 the draw cb,
// +0x0c = 1, +0x24 = 22, +0x28 = 24, +0x2c/+0x30 = 0x1000, +0x38..+0x44 =
// 0x80), the type-3 kana direct permanentword path (searchKanaOffset ->
// u = (off&15)*32, v = (int16)((off>>4)<<5), +0x0a = 0x8000, +0x4c = the
// kanjiSys base), and the tempword allocation (tempwordChk[] 1..0xd1 scan,
// the 0x40d1 overflow slot, +0x0a = idx|0x4000, +0x4c = the tempword blob).
//
// 32-bit pointer fields: the kanjiSys mirror stores the pool/blob pointers
// as 32-bit words (the ORIG's layout). The pool and the tempword blob are
// allocated in the low 4GB (mmap MAP_32BIT on x86_64 / the fixed sub-4GB
// region on aarch64 / the low4gb arena on Windows) so the 32-bit stores
// round-trip through prockanji's asPtr reads. The slot's +0x00 window word
// and the returned slot pointer: the port returns the REAL 64-bit pool
// pointer (the engine stores it in Host::kanji[] and cancelKanji writes
// through it); inside the mirror the 32-bit image is kept byte-exact.
//
// ── kanjiHanToZen (0x1e23ec) ────────────────────────────────────────────────
// c-0x20 in 0..0x5f: c == 0x24/0x40/0x7e -> 0x81a6, else zenkigo[c-0x20]
// (0x42aab8, 96 pointer entries -> 2-byte pairs read (b0<<8)|b1).
// (u8)(c+0x60) <= 0x3f: zenkata[c-0xa0] (0x42ac38, 64 entries), else 0x81a6.
// The ORIG tables store the first TWO BYTES of each conversion (the ARM
// port's zenkaku strings are UTF-8; the pair is what flows into
// searchKanjiType - and the level-2 glyph table covers those codes, so the
// hankaku conversions resolve). Extracted verbatim from the ELF.
//
// ── The FontTransImage bake (0x1e2224) ──────────────────────────────────────
// The ORIG's pixel loop, decoded from 001e2224..001e2312: per source byte,
// the LOW nibble colours the LEFT pixel (px = x) and the HIGH nibble the
// RIGHT pixel (px = x+1); px starts at x0+1 and advances 2 per byte;
// halfW = w/2 bytes per row, h rows; the colour = the target texture's CLUT
// entry [nibble] (the CLUT lives in the target's TXM block at +0x10, the
// atlas CLUT copy initKanji made). The port writes the NIBBLE into the
// tempword blob's packed 4bpp image (even x = low nibble, odd x = high
// nibble - the same packing decodeTxmToRgba reads) and marks the 24x24 cell
// dirty; the flush (one glTexSubImage2D per dirty cell, under the temporary
// GL-context grab main.cpp already uses for its boot uploads) decodes the
// cell through the CLUT with the palette alpha law min(2a,255).
// The kanjiSys base (= permanentword_txm) target skips the pixel write: the
// ORIG's boot FontTransImage copies the whole atlas into it, which is
// exactly the atlas decode registered below.
//
// ── The GL path ─────────────────────────────────────────────────────────────
// The glyph sprite goes entryFastSprite1 (the draw cb dispatch, prockanji.h)
// -> spBuff record (tex handle = spRegisterHandle(blob)) -> sortSprite drain
// -> s_sortTexResolve -> comMemTexRegistry[blob].gl. The binder registers
// BOTH blobs: the tempword blob (256x512, the ORIG's 0x5c8998 static head
// ff 14 00 01 00 02 3f 00 + the txm[8..0xf] half + the atlas CLUT + the
// runtime image) and the kanjiSys base (512x352 = the jt22.txm atlas decode;
// head +2/+4 = the atlas dims initKanji copied). The jt22.pak is re-loaded
// into the low 4GB and run through DatMapping (0x1b1d5c: the 'D'AT map
// entries += base) + the initKanjiOffsetTable parse (0x1e2350: count[]/
// table[] into the kanjiSys mirror at +0x70/+0x7c) so searchKanjiOffset and
// the per-type glyph-record bases (tag[2]/[4]/[6]) are live.
#pragma once

#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <unordered_map>
#include <utility>
#include <vector>

#include "init_kanji.h"
#include "prockanji.h"
#include "free_kanjiman.h"
#include "search_kanji_offset.h"

#include "../assets/cd_file_table.h"  // cdSyncLoad (the jt22.* loads)
#include "com_mem_registry.h"         // comMemTexRegistry (the sprite resolve)
#include "../platform/sdl2_platform.h"  // SDL_GL_MakeCurrent/GetProcAddress
#include "../engine/task_scheduler.h"   // engine::alYield (the pass tail)
#include "../render/draw_packet.h"      // DrawPacketWriter (the texture-upload ride)

namespace dgf {

// ── kanjiHanToZen (0x1e23ec) — the extracted zenkaku pair tables ────────────
namespace entry_kanji_detail {

// zenkigo @ 0x42aab8 (96 entries), zenkata @ 0x42ac38 (64 entries). Each
// ELF entry is a pointer to a conversion string; the function returns
// (b0 << 8) | b1 of the pointed pair.
inline constexpr uint16_t kZenkigo[96] = {
    0xe380, 0xefbc, 0xe280, 0xefbc, 0xefbc, 0xefbc, 0xefbc, 0xe280, 0xefbc,
    0xefbc, 0xefbc, 0xefbc, 0xefbc, 0xefbc, 0xefbc, 0xefbc, 0xefbc, 0xefbc,
    0xefbc, 0xefbc, 0xefbc, 0xefbc, 0xefbc, 0xefbc, 0xefbc, 0xefbc, 0xefbc,
    0xefbc, 0xefbc, 0xefbc, 0xefbc, 0xefbc, 0xefbc, 0xefbc, 0xefbc, 0xefbc,
    0xefbc, 0xefbc, 0xefbc, 0xefbc, 0xefbc, 0xefbc, 0xefbc, 0xefbc, 0xefbc,
    0xefbc, 0xefbc, 0xefbc, 0xefbc, 0xefbc, 0xefbc, 0xefbc, 0xefbc, 0xefbc,
    0xefbc, 0xefbc, 0xefbc, 0xefbc, 0xefbc, 0xefbc, 0xefbf, 0xefbc, 0xefbc,
    0xefbc, 0xefbd, 0xefbd, 0xefbd, 0xefbd, 0xefbd, 0xefbd, 0xefbd, 0xefbd,
    0xefbd, 0xefbd, 0xefbd, 0xefbd, 0xefbd, 0xefbd, 0xefbd, 0xefbd, 0xefbd,
    0xefbd, 0xefbd, 0xefbd, 0xefbd, 0xefbd, 0xefbd, 0xefbd, 0xefbd, 0xefbd,
    0xefbd, 0xefbd, 0xefbd, 0xefbd, 0xefbd, 0xe380,
};
inline constexpr uint16_t kZenkata[64] = {
    0xe380, 0xe380, 0xe380, 0xe380, 0xe380, 0xe383, 0xe383, 0xe382, 0xe382,
    0xe382, 0xe382, 0xe382, 0xe383, 0xe383, 0xe383, 0xe383, 0xe383, 0xe382,
    0xe382, 0xe382, 0xe382, 0xe382, 0xe382, 0xe382, 0xe382, 0xe382, 0xe382,
    0xe382, 0xe382, 0xe382, 0xe382, 0xe382, 0xe382, 0xe383, 0xe383, 0xe383,
    0xe383, 0xe383, 0xe383, 0xe383, 0xe383, 0xe383, 0xe383, 0xe383, 0xe383,
    0xe383, 0xe383, 0xe383, 0xe383, 0xe383, 0xe383, 0xe383, 0xe383, 0xe383,
    0xe383, 0xe383, 0xe383, 0xe383, 0xe383, 0xe383, 0xe383, 0xe382, 0xc2b0,
};

}  // namespace entry_kanji_detail

// kanjiHanToZen (0x1e23ec) — the byte-exact port over the extracted tables.
// (The native_ports.h stub at 0x1e23ed stays; this is the real one the
// glyph pipeline uses.)
inline uint16_t kanjiHanToZenPort(unsigned char c) {
    namespace ek = entry_kanji_detail;
    const unsigned int r2 = static_cast<unsigned char>(c - 32);
    if (r2 <= 0x5f) {
        if (c != 0x7e && c != 0x24) {
            if (c == 0x40) return 0x81a6;
            return ek::kZenkigo[c - 0x20];
        }
        return 0x81a6;
    }
    const unsigned int r3 = static_cast<unsigned char>(c + 0x60);
    if (r3 > 0x3f) return 0x81a6;
    return ek::kZenkata[c - 0xa0];
}

namespace entry_kanji_detail {

// ── 32-bit mirror helpers (the kanjiSys mirror stores 32-bit words) ─────────
inline uint32_t rd32(const uint8_t* p, uint32_t off) {
    uint32_t v; std::memcpy(&v, p + off, 4); return v;
}
inline uint16_t rd16(const uint8_t* p, uint32_t off) {
    uint16_t v; std::memcpy(&v, p + off, 2); return v;
}
inline void wr32(uint8_t* p, uint32_t off, uint32_t v) {
    std::memcpy(p + off, &v, 4);
}
inline void wr16(uint8_t* p, uint32_t off, uint16_t v) {
    std::memcpy(p + off, &v, 2);
}
inline void* asPtr(uint32_t w) {
    return reinterpret_cast<void*>(static_cast<uintptr_t>(w));
}
inline uint32_t asU32(const void* p) {
    return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p));
}

// ── The low-4GB allocator (the 32-bit mirror stores must round-trip) ────────
inline void* low4gbAlloc(size_t n, size_t align) {
#if defined(_WIN32)
    (void)align;
    if (void* w = dgf::low4gb::alloc(n, align)) return w;
    return std::malloc(n);
#elif defined(__x86_64__) && (defined(__linux__) || defined(__APPLE__))
    (void)align;
    void* p = ::mmap(nullptr, n, PROT_READ | PROT_WRITE,
                     MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
    return (p == MAP_FAILED) ? std::malloc(n) : p;
#elif defined(__aarch64__) && defined(__linux__)
    // No MAP_32BIT: bump-allocate from one fixed sub-4GB region (the pool's
    // region is separate - walk candidate bases past it).
    static uint8_t* lo = nullptr;
    static size_t off = 0;
    static const size_t cap = 0x1000000;  // 16 MB per region
    if (!lo) {
        for (uintptr_t base = 0x14000000; base <= 0x34000000; base += 0x10000000) {
            void* p = ::mmap((void*)base, cap, PROT_READ | PROT_WRITE,
                             MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE,
                             -1, 0);
            if (p != MAP_FAILED) { lo = static_cast<uint8_t*>(p); break; }
        }
    }
    if (lo) {
        const size_t a = (align < 8) ? 8 : align;
        off = (off + a - 1) / a * a;
        if (off + n <= cap) {
            void* p = lo + off;
            off += n;
            return p;
        }
    }
    return std::malloc(n);
#else
    (void)align;
    return std::malloc(n);
#endif
}

// ── The seams (host-bound by bindKanjiGlyphPipeline) ────────────────────────
inline uint8_t* p_kanjiSys = nullptr;     // 0x6d6548 (the kanjiSys mirror)
inline uint8_t* p_tempword = nullptr;     // the tempword blob (low 4GB)

// The tempword blob geometry (the ORIG's 0x5c8998 static): 256x512 T4,
// 16-byte head, 64-byte CLUT at +0x10, the packed image at +0x50.
inline constexpr uint32_t kTempwordW = 256;
inline constexpr uint32_t kTempwordH = 512;
inline constexpr uint32_t kTempwordImageOff = 0x50;
inline constexpr uint32_t kTempwordRowBytes = kTempwordW / 2;  // 128

// The ORIG's tempword_txm static head (0x5c8998, bytes 0..7; initKanji
// writes +8..+0xf from the atlas txm head).
inline const uint8_t kTempwordHead[8] = {0xff, 0x14, 0x00, 0x01,
                                         0x00, 0x02, 0x3f, 0x00};

// The ORIG's 48-byte draw-params table @ 0x42aa60 (prockanji copies it into
// the draw struct; words 8/9 = 0x1000 are the fill the copy-back overwrites,
// the rest zero).
inline const uint32_t kKanjiDrawTable[12] = {0, 0, 0, 0, 0, 0,
                                             0, 0, 0x1000, 0x1000, 0, 0};

// ── The tempword dirty-cell set + the GL upload ─────────────────────────────
inline std::vector<std::pair<int, int>>& dirtyCells() {
    static std::vector<std::pair<int, int>> v;
    return v;
}
inline void markCellDirty(int cx, int cy) {
    for (const auto& c : dirtyCells())
        if (c.first == cx && c.second == cy) return;
    dirtyCells().emplace_back(cx, cy);
}

// The palette alpha law (the CreateALTexture convention the com_mem bridge
// applies): 0x80 "opaque" -> 0xFF.
inline uint8_t clutAlpha(uint8_t a) {
    const unsigned v = static_cast<unsigned>(a) * 2u;
    return static_cast<uint8_t>(v > 255u ? 255u : v);
}

// Decode one 24x24 cell of the tempword packed image through the blob CLUT.
inline void decodeTempwordCell(int cx, int cy, uint8_t* out /*24*24*4*/) {
    const uint8_t* blob = p_tempword;
    const uint8_t* clut = blob + 0x10;
    const uint8_t* img = blob + kTempwordImageOff;
    for (int r = 0; r < 24; ++r) {
        const int y = cy + r;
        const uint8_t* row = img + static_cast<uint32_t>(y) * kTempwordRowBytes +
                             static_cast<uint32_t>(cx) / 2;
        for (int b = 0; b < 12; ++b) {
            const uint8_t byte = row[b];
            const uint8_t* lo = clut + (byte & 0xf) * 4;
            const uint8_t* hi = clut + (byte >> 4) * 4;
            uint8_t* px0 = out + (static_cast<size_t>(r) * 24 + b * 2) * 4;
            uint8_t* px1 = px0 + 4;
            px0[0] = lo[0]; px0[1] = lo[1]; px0[2] = lo[2]; px0[3] = clutAlpha(lo[3]);
            px1[0] = hi[0]; px1[1] = hi[1]; px1[2] = hi[2]; px1[3] = clutAlpha(hi[3]);
        }
    }
}

// Decode the whole tempword blob (the boot registration's full upload).
inline std::vector<uint8_t> decodeTempwordFull(int& w, int& h) {
    w = static_cast<int>(kTempwordW);
    h = static_cast<int>(kTempwordH);
    std::vector<uint8_t> rgba(static_cast<size_t>(kTempwordW) * kTempwordH * 4, 0);
    const uint8_t* clut = p_tempword + 0x10;
    const uint8_t* img = p_tempword + kTempwordImageOff;
    const size_t pixels = static_cast<size_t>(kTempwordW) * kTempwordH;
    for (size_t i = 0; i < pixels; ++i) {
        const uint8_t byte = img[i / 2];
        const uint8_t nib = (i & 1) ? static_cast<uint8_t>(byte >> 4)
                                    : static_cast<uint8_t>(byte & 0xf);
        const uint8_t* e = clut + nib * 4;
        rgba[i * 4 + 0] = e[0];
        rgba[i * 4 + 1] = e[1];
        rgba[i * 4 + 2] = e[2];
        rgba[i * 4 + 3] = clutAlpha(e[3]);
    }
    return rgba;
}

// Decode a T4 TXM blob ([16B head][64B CLUT][packed image]) — the atlas.
inline std::vector<uint8_t> decodeT4(const uint8_t* blob, size_t /*size*/,
                                     int& w, int& h) {
    std::memcpy(&w, blob + 2, 2);
    std::memcpy(&h, blob + 4, 2);
    const uint8_t* clut = blob + 0x10;
    const uint8_t* img = blob + 0x50;
    const size_t pixels = static_cast<size_t>(w) * h;
    std::vector<uint8_t> rgba(pixels * 4, 0);
    for (size_t i = 0; i < pixels; ++i) {
        const uint8_t byte = img[i / 2];
        const uint8_t nib = (i & 1) ? static_cast<uint8_t>(byte >> 4)
                                    : static_cast<uint8_t>(byte & 0xf);
        const uint8_t* e = clut + nib * 4;
        rgba[i * 4 + 0] = e[0];
        rgba[i * 4 + 1] = e[1];
        rgba[i * 4 + 2] = e[2];
        rgba[i * 4 + 3] = clutAlpha(e[3]);
    }
    return rgba;
}

// ── The GL seam (raw pointers, the same pattern as main.cpp's
//    s_comMemUpload binding; the temporary context grab matches the boot
//    upload sites, e.g. the US-menu registration) ───────────────────────────
#if defined(_WIN32)
#define EK_GLAPI __stdcall
#else
#define EK_GLAPI
#endif
using PFN_glGenTextures = void (EK_GLAPI*)(int, unsigned*);
using PFN_glBindTexture = void (EK_GLAPI*)(unsigned, unsigned);
using PFN_glTexImage2D = void (EK_GLAPI*)(unsigned, int, int, int, int, int,
                                          unsigned, int, const void*);
using PFN_glTexSubImage2D = void (EK_GLAPI*)(unsigned, int, int, int, int, int,
                                             unsigned, int, const void*);
using PFN_glTexParameteri = void (EK_GLAPI*)(unsigned, unsigned, int);

inline constexpr unsigned kGL_TEXTURE_2D = 0x0de1;
inline constexpr unsigned kGL_RGBA = 0x1908;
inline constexpr unsigned kGL_UNSIGNED_BYTE = 0x1401;
inline constexpr unsigned kGL_TEXTURE_MIN_FILTER = 0x2801;
inline constexpr unsigned kGL_TEXTURE_MAG_FILTER = 0x2800;
inline constexpr unsigned kGL_TEXTURE_WRAP_S = 0x2802;
inline constexpr unsigned kGL_TEXTURE_WRAP_T = 0x2803;
inline constexpr unsigned kGL_CLAMP_TO_EDGE = 0x812f;
inline constexpr unsigned kGL_LINEAR = 0x2601;

inline unsigned s_tempwordTex = 0;  // the live tempword GL name

// ── The runtime texture upload (the writer-queue pattern) ───────────────────
// The bake cells land in the tempword blob's packed image on the game
// thread; the GL update rides the frame writer: the packet build calls
// emitGlyphTextureUpload(w), which records a full-texture TexImage2D (the
// writer pins the pixel copy into its arena) and the render thread's replay
// redefines the tempword texture. A full 256x512 RGBA redefinition per dirty
// frame — the bakes are one-shot per glyph, so the dirty frames are a handful
// per lecture record. (The direct game-thread glTexSubImage2D path is not
// viable: the render thread takes the GL context in its frame-start hook and
// never releases it, so SDL_GL_MakeCurrent from the game thread fails after
// the first frame — measured mc=-1 on every post-boot attempt.)
inline std::mutex& glyphUploadM() {
    static std::mutex m;
    return m;
}
inline bool& glyphUploadPending() {
    static bool v = false;
    return v;
}
// collectGlyphUpload — the game-thread side (the prockanji pass tail): hand
// the dirty cells to the packet build.
inline void collectGlyphUpload() {
    if (dirtyCells().empty()) return;
    std::lock_guard<std::mutex> lk(glyphUploadM());
    glyphUploadPending() = true;
    dirtyCells().clear();
}
// emitGlyphTextureUpload — the packet-build side: record the redefinition.
void emitGlyphTextureUpload(DrawPacketWriter& w);  // defined below (needs the writer type)

// The packet-build-side definition (draw_packet.h included at the bottom of
// the include block above; kept out-of-line to keep the seam declarations
// together).
inline void emitGlyphTextureUpload(DrawPacketWriter& w) {
    bool want = false;
    {
        std::lock_guard<std::mutex> lk(glyphUploadM());
        want = glyphUploadPending();
        glyphUploadPending() = false;
    }
    if (!want || p_tempword == nullptr || s_tempwordTex == 0) return;
    int tw = 0, th = 0;
    const std::vector<uint8_t> rgba = decodeTempwordFull(tw, th);
    // The redefinition rides unit 0 (the sprite draws re-bind their own
    // textures); the texture's sampler state (GL_LINEAR, clamp) was set at
    // the boot registration and survives a level-0 redefinition.
    w.addActiveTexture(0x84c0 /*GL_TEXTURE0*/);
    w.addBindTexture(0x0de1 /*GL_TEXTURE_2D*/, s_tempwordTex);
    w.addTexImage2D(0x0de1, 0, 0x1908 /*GL_RGBA*/, tw, th, 0, 0x1908,
                    0x1401 /*GL_UNSIGNED_BYTE*/, rgba.data());
}

// The collect (the prockanji pass tail, the ttDelayTask wrapper): hand the
// dirty cells to the packet build (see the writer-queue comment above).
inline void flushGlyphUpload() {
    if (dirtyCells().empty()) return;
    collectGlyphUpload();
}

// ── FontTransImage (0x1e2224) — the real bake ───────────────────────────────
// altx = the GetALTexture result; the port binds GetALTexture to the identity
// so altx IS the target blob. The kanjiSys base (= permanentword_txm) skips
// (the atlas decode registered below IS the boot copy's content).
inline void kanjiFontTransImage(void* /*win*/, int x0, int y0, int w, int h,
                                uint32_t /*arg6*/, uint32_t /*arg7*/,
                                void* imageV, void* altx) {
    const uint8_t* image = static_cast<const uint8_t*>(imageV);
    if (p_tempword == nullptr || altx != p_tempword) return;  // permanentword/others
    if (image == nullptr || h == 0 || w <= 0) return;
    if (x0 < 0 || y0 < 0 || x0 + w > static_cast<int>(kTempwordW) ||
        y0 + h > static_cast<int>(kTempwordH))
        return;
    // The pixel law (001e2276..001e2312): halfW = w/2 rounded toward -inf;
    // per byte: the LOW nibble -> pixel x, the HIGH nibble -> pixel x+1;
    // px starts x0+1; the source rows are CONSECUTIVE halfW-byte runs (the
    // disasm recomputes fp = halfW + r6 at 001e228c every row — a constant
    // stride, NOT the decrementing loop counter); h rows, exit at y0+h.
    const int halfW = (w + (w >> 31)) >> 1;
    const int yEnd = y0 + h;
    const uint8_t* row = image;
    int y = y0;
    uint8_t* img = p_tempword + kTempwordImageOff;
    while (halfW != 0 && y != yEnd) {
        const uint8_t* rowEnd = row + halfW;
        int px = x0 + 1;
        do {
            const uint8_t byte = *row++;
            // The LOW nibble = the LEFT pixel (px-1), the HIGH nibble = the
            // RIGHT pixel (px) — the disasm's draw order.
            const int xs[2] = {px - 1, px};
            const uint8_t nibs[2] = {static_cast<uint8_t>(byte & 0xf),
                                     static_cast<uint8_t>(byte >> 4)};
            for (int k = 0; k < 2; ++k) {
                const int x = xs[k];
                if (x < 0 || x >= static_cast<int>(kTempwordW)) continue;
                uint8_t* dst = img + static_cast<uint32_t>(y) * kTempwordRowBytes +
                               static_cast<uint32_t>(x) / 2;
                if (x & 1)
                    *dst = static_cast<uint8_t>((*dst & 0x0f) | (nibs[k] << 4));
                else
                    *dst = static_cast<uint8_t>((*dst & 0xf0) | nibs[k]);
            }
            px += 2;
        } while (row != rowEnd);
        ++y;
    }
    markCellDirty(x0 / 24, y0 / 24);
}

// ── entryKanji (0x1e1f44) — the byte-exact port ─────────────────────────────
inline void* impl_entryKanji(void* hwin, const char* textC, int32_t x,
                             int32_t y, int32_t mode) {
    const unsigned char* text =
        reinterpret_cast<const unsigned char*>(textC);
    uint8_t* K = p_kanjiSys;
    if (K == nullptr) return nullptr;
    // 001e1f54: the atlas-ready gate (kanjiSys+8 word = tag[0]) + kmBuff.
    if (rd32(K, 0x60) == 0) return nullptr;
    const uint32_t kmBuff = rd32(K, 0x50);
    if (kmBuff == 0) return nullptr;
    const uint32_t kmBuff_end = rd32(K, 0x54);
    const uint32_t search = rd32(K, 0x88);

    // 001e1f74: the pool walk from kmBuff_search + 0x50 (one slot past the
    // cursor), wrapping to kmBuff, exiting on the cursor (full) -> 0.
    uint32_t pu = search + 0x50;
    for (;;) {
        if (pu < kmBuff_end) {
            if (rd16(static_cast<const uint8_t*>(asPtr(pu)), 6) == 0xffff) {
                // 001e1f96: the free slot. The full-wrap guard (the brief's
                // decompile; the disasm's advance check makes it dead — kept
                // byte-exact).
                if (search == pu) return nullptr;
                uint8_t* slot = static_cast<uint8_t*>(asPtr(pu));
                // 001e1fa2: kmBuff_search = the slot (BEFORE the classify).
                wr32(K, 0x88, pu);
                // 001e1f9a: code = (text[0] << 8) | text[1].
                uint16_t code =
                    static_cast<uint16_t>((text[0] << 8) | text[1]);
                int type = searchKanjiType(code);
                // 001e1fb6: slot+0x34 = (type == 4) ? 1 : 0 (the hankaku
                // reclass flag); the reclass re-runs the classify on the
                // zenkaku pair.
                if (type == 4) {
                    code = kanjiHanToZenPort(text[0]);
                    type = searchKanjiType(code);
                    wr32(slot, 0x34, 1);
                } else {
                    wr32(slot, 0x34, 0);
                }
                // 001e1fbe..001e2006: the slot fill (the disasm store order).
                wr32(slot, 0x18, static_cast<uint32_t>(y));      // +0x18 = y
                wr16(slot, 0x06, code);                          // +0x06 = code
                wr16(slot, 0x08, static_cast<uint16_t>(type));   // +0x08 = type
                wr32(slot, 0x00, asU32(hwin));                   // +0x00 = win
                wr32(slot, 0x14, static_cast<uint32_t>(x));      // +0x14 = x
                wr32(slot, 0x10, static_cast<uint32_t>(mode));   // +0x10 = mode
                wr32(slot, 0x48, 0x1ac0c5);                      // +0x48 = draw cb
                wr32(slot, 0x0c, 1);                             // +0x0c = 1
                wr32(slot, 0x24, 0x16);                          // +0x24 = 22
                wr32(slot, 0x28, 0x18);                          // +0x28 = 24
                wr32(slot, 0x30, 0x1000);                        // +0x30
                wr32(slot, 0x2c, 0x1000);                        // +0x2c
                wr32(slot, 0x40, 0x80);                          // +0x40
                wr32(slot, 0x3c, 0x80);                          // +0x3c
                wr32(slot, 0x38, 0x80);                          // +0x38
                wr32(slot, 0x44, 0x80);                          // +0x44
                if (type > 2) {
                    if (type != 3) return slot;  // the reclassified type 4
                    // 001e2012: the kana direct path (the permanentword
                    // atlas UV; +0x0a bit15 = permanent, no tempword bake).
                    const int off = searchKanaOffset(code);
                    wr32(slot, 0x4c, asU32(const_cast<uint8_t*>(K)));
                    wr32(slot, 0x1c,
                         static_cast<uint32_t>((off & 0xf) << 5));
                    wr16(slot, 0x0a, 0x8000);
                    wr32(slot, 0x20,
                         static_cast<uint32_t>(
                             static_cast<int16_t>((off >> 4) << 5)));
                    return slot;
                }
                // 001e203a: the tempword allocation (tempwordChk 1..0xd1 scan,
                // the 0x40d1 overflow slot, +0x0a = idx|0x4000).
                uint16_t packedCode = 0x40d1;
                for (int idx = 1; idx != 0xd2; ++idx) {
                    if (K[0x90 + idx] == 0) {
                        K[0x90 + idx] = 1;
                        packedCode = static_cast<uint16_t>(idx | 0x4000);
                        break;
                    }
                }
                wr16(slot, 0x0a, packedCode);
                wr32(slot, 0x4c, asU32(p_tempword));
                return slot;
            }
        } else {
            pu = kmBuff - 0x50;  // 001e1f7c: the wrap
        }
        pu += 0x50;                       // 001e1f88
        if (pu == search) return nullptr;  // full wrap
    }
}

// ── The jt22.pak load + the DatMapping + the offset-table parse ─────────────
inline bool loadKanjiPack(uint8_t* K) {
    void* pak = cdSyncLoad(7);  // "cddata/font/jt22.pak", ALLZ-unwrapped
    if (pak == nullptr) return false;
    // The decoded size: the buffer is ceil800(decompressed); the payload
    // length is not carried — derive the in-use extent from the mapped tag
    // region (tag[7] = the last offset; the file ends there).
    const uint32_t pakLo = asU32(pak);
    // Copy into the low 4GB (the 32-bit imagebase words must round-trip
    // through prockanji's asPtr).
    const size_t mapCount = rd32(static_cast<uint8_t*>(pak), 4);
    uint32_t extent = 0x30;
    if (mapCount > 0 && mapCount < 0x100) {
        extent = rd32(static_cast<uint8_t*>(pak), 8 + (mapCount - 1) * 8 + 4);
    }
    if (extent == 0 || extent > 0x400000) extent = 0x1c0000;
    uint8_t* lo = static_cast<uint8_t*>(low4gbAlloc(extent + 0x1000, 0x1000));
    if (lo == nullptr) return false;
    std::memcpy(lo, pak, extent + 0x1000 < 0x1c0000 ? extent + 0x1000 : 0x1c0000);
    const uint32_t loBase = asU32(lo);
    // DatMapping (0x1b1d5c): the 'D'AT header -> the map entries += base.
    if (lo[0] == 0x44) {
        const uint32_t n = rd32(lo, 4);
        for (uint32_t i = 0; i < n && i < 0x100; ++i) {
            const uint32_t v = rd32(lo, 8 + i * 8);
            wr32(lo, 8 + i * 8, v + loBase);
        }
    }
    // The tag (DatGetTag = +8 bytes) + the initKanjiOffsetTable parse
    // (0x1e2350): count[] at +0x70.., table[] at +0x7c.. (the 0x6d65a0 base
    // = K + 0x58).
    const uint32_t* tag = reinterpret_cast<const uint32_t*>(lo + 8);
    wr32(K, 0x5c, loBase);
    wr32(K, 0x60, tag[0]);
    wr32(K, 0x64, tag[2]);
    wr32(K, 0x68, tag[4]);
    wr32(K, 0x6c, tag[6]);
    const uint32_t* t = reinterpret_cast<const uint32_t*>(asPtr(tag[0]));
    wr32(K, 0x70, t[1]);
    wr32(K, 0x74, t[2]);
    wr32(K, 0x78, t[3]);
    wr32(K, 0x7c, loBase + 0x40);
    wr32(K, 0x80, loBase + 0x40 + t[1] * 2);
    wr32(K, 0x84, loBase + 0x40 + (t[1] + t[2]) * 2);
    return true;
}

// ── The per-frame pass driver ───────────────────────────────────────────────
// The ORIG runs __prockanji as a prio-0x85 background task dispatched at
// every main-task yield, AFTER the frame's __cancelentry1 (0x1abe6c) killed
// the previous pass's entry1 ledger sprites — so every frame the pass
// re-draws every active glyph slot into a fresh sprite record that survives
// to the next drain. The clean room's task scheduler is never bound
// (engine::bindSeams has no caller), so the registered one-pass body would
// only fire at its one-time updater-setup call. The driver rides the sprite
// resolve instead, gated on the entry1 ledger's post-cancel state
// (entry1cnt == 0 = the cancel ran, the next drain is the one that emits):
// the pass re-creates the glyph sprites there, ahead of the drain scan, and
// they reach writeSpriteBatchPackets the same frame.
inline uint32_t (*s_prevSortTexResolve)(uint32_t) = nullptr;
inline uint32_t kanjiResolveThunk(uint32_t h) {
    prockanji_detail::one_pass();
    return s_prevSortTexResolve ? s_prevSortTexResolve(h) : 0;
}

// ── The glyph sprite records ────────────────────────────────────────────────
// The ORIG's glyph sprites are one-frame entry1-ledger records: its
// __cancelentry1 (0x1abe6c) kills them every frame and the task dispatch
// re-runs the __prockanji pass after the cancel, re-creating them before the
// next drain. The impl's packet build reads SpritePendingDraws() ASYNC
// (drawJobPool) and the entry1 cancel (main.cpp, hudsp::cancelEntry1) lands
// between the drain's flush and that read — a one-frame ledger record is not
// in the pending vector the packet build sees, so it never reaches GL. The
// port therefore creates the record ONCE per glyph slot through entrySprite
// (the same creator without the ledger bookkeeping; the ORIG's record fill
// is identical — the copy-back refreshes the UV/scale words every pass) and
// cancels it when the engine releases the slot (releaseGlyphSprite, wired
// into the Host's cancelKanji binding).
inline std::unordered_map<const void*, void*>& glyphRecords() {
    static std::unordered_map<const void*, void*> m;
    return m;
}
// Release the slot's sprite record (cancelSprite 0x1b15cc: clear active+0x04).
inline void releaseGlyphSprite(const void* slot) {
    auto& m = glyphRecords();
    auto it = m.find(slot);
    if (it == m.end()) return;
    void* rec = it->second;
    m.erase(it);
    if (rec != nullptr && nativeGameSession() != nullptr)
        gfx::spritedrain::recStore(rec, 0x04, 0);
}
// Release EVERY live glyph record (the word-menu close tail). The ORIG's
// glyph sprites are one-frame entry1-ledger records — __cancelentry1 kills
// them every frame and the pass re-draws only the still-active kmBuff
// slots, so a closed message cannot outlive its slots. The port's records
// are persistent (the documented deviation above), and the put engine's
// 320-cell host array is overwritten by every record open — the earlier
// records' slots drop out of the walk and their records would render
// forever (the stale lecture text through the live run). The close tail
// therefore sweeps the registry: every record deactivates, and the pass
// re-draws only the slots the engine still holds active.
inline void releaseAllGlyphRecords() {
    auto& m = glyphRecords();
    const bool haveSession = nativeGameSession() != nullptr;
    for (auto& kv : m) {
        if (kv.second != nullptr && haveSession)
            gfx::spritedrain::recStore(kv.second, 0x04, 0);
        // Free the kmBuff slot itself (the ORIG's cancelKanji 0x1e209c ->
        // freeKanjiman law). The put engine's 320-cell array is overwritten
        // by every record open, so the slots dropped from the walk would
        // otherwise stay active forever and their glyphs would keep
        // rendering through the prockanji pass (the stale lecture text
        // through the live run).
        void* slot = const_cast<void*>(kv.first);
        impl_freeKanjiman(&slot);
    }
    m.clear();
}

}  // namespace entry_kanji_detail

// ── bindKanjiGlyphPipeline — the one-line host binder (main.cpp, after
//    initKanji(0x200)/spawnProckanjiTask) ────────────────────────────────────
inline void bindKanjiGlyphPipeline(void* window, void* glContext) {
    namespace ek = entry_kanji_detail;
    namespace ik = init_kanji_detail;
    namespace pk = prockanji_detail;
    namespace fk = free_kanjiman_detail;
    namespace sk = search_kanji_offset_detail;

    uint8_t* K = ik::p_kanjiSys;  // the kanjiSys mirror (bound by the gfx wave)
    if (K == nullptr) return;

    // The permanentword blob: the ORIG's 0x6d6548 block is a fixed low-4GB
    // static; the port's mirror is a host .bss array, and the block's 32-bit
    // pointer fields (entryKanji's slot+0x4c store, prockanji's asPtr reads,
    // the kmBuff pool words) cannot round-trip a >4GB address. Move the whole
    // block into the low 4GB and rebind every seam onto the copy.
    {
        uint8_t* lo =
            static_cast<uint8_t*>(ek::low4gbAlloc(0x180, 0x100));
        if (lo == nullptr) return;
        std::memcpy(lo, K, 0x180);
        K = lo;
        ik::p_kanjiSys = K;
        pk::p_kanjiSys = K;
        fk::p_kanjiSys = K;
        ek::p_kanjiSys = K;
        sk::p_kanjiSys = K + 0x58;
    }

    ek::p_kanjiSys = K;

    // The tempword blob (low 4GB): the ORIG static head + the atlas CLUT +
    // the runtime packed image.
    const size_t blobSize =
        ek::kTempwordImageOff +
        static_cast<size_t>(ek::kTempwordW) * ek::kTempwordH / 2;
    ek::p_tempword = static_cast<uint8_t*>(ek::low4gbAlloc(blobSize, 0x100));
    if (ek::p_tempword == nullptr) return;
    std::memset(ek::p_tempword, 0, blobSize);
    std::memcpy(ek::p_tempword, ek::kTempwordHead, 8);
    std::memcpy(ek::p_tempword + 8, K + 8, 8);  // the txm[8..0xf] half (initKanji's copy)
    // Keep the init seam on the live blob (a re-run of initKanji writes here).
    ik::p_tempwordTxm = ek::p_tempword;

    // The jt22.pak: the low-4GB load + DatMapping + the offset-table parse.
    ek::loadKanjiPack(K);

    // The seams: freeKanjiman's tempwordChk base + the prockanji draw table +
    // the GetALTexture identity (altx = the target blob for the bake) + the
    // real FontTransImage + the pass-tail upload flush.
    fk::p_kanjiSys = K;
    pk::p_kanjiTable =
        reinterpret_cast<const uint8_t*>(ek::kKanjiDrawTable);
    pk::bindGetALTexture(+[](void* txm) -> void* { return txm; });
    pk::bindFontTransImage(&ek::kanjiFontTransImage);
    // The slot+0x48 = 0x1ac0c5 draw cb: the record creator. The port creates
    // the record ONCE per glyph slot through entrySprite (the ledger-free
    // creator — see the glyphRecords comment) and passes the SLOT pointer as
    // the cb's first arg (the ORIG's window word; the draw itself uses the
    // default 2D window). prockanji's six-word copy-back still lands in the
    // returned record every pass (the UV/scale refresh).
    pk::bindKanjiDrawEntry(+[](void* slot, void* tex,
                               const void* reg) -> void* {
        auto& m = ek::glyphRecords();
        auto it = m.find(slot);
        if (it != m.end()) return it->second;  // the live record
        void* rec =
            entrySprite(nullptr, tex, static_cast<const RegSprite*>(reg));
        if (rec != nullptr) {
            // The impl's sprite batch places the quad at [pos, pos + size];
            // the ORIG's ALSpriteDrawGLES::Draw centers it on pos. Shift the
            // glyph record by half the 24x22 cell so the impl's law lands
            // the same quad (the prockanji copy-back never rewrites +0x18 /
            // +0x1c, so the one-time shift persists).
            namespace sd = dgf::gfx::spritedrain;
            sd::recStore(rec, 0x18, sd::recLoad(rec, 0x18) - 12);
            sd::recStore(rec, 0x1c, sd::recLoad(rec, 0x1c) - 11);
            m.emplace(slot, rec);
        }
        return rec;
    });
    pk::bindttDelayTask(+[](int flag) {
        ek::flushGlyphUpload();  // the dirty cells -> the packet build
        engine::alYield(flag);
    });
    // The per-frame pass driver (see the thunk comment): the task scheduler
    // is unwired in the clean room, so the one-pass body rides the first
    // sprite resolve of each frame.
    if (dgf::s_sortTexResolve != nullptr &&
        dgf::s_sortTexResolve != &ek::kanjiResolveThunk) {
        ek::s_prevSortTexResolve = dgf::s_sortTexResolve;
        dgf::s_sortTexResolve = &ek::kanjiResolveThunk;
    }

    // The GL registration (the temporary context grab, the boot-upload
    // pattern): the atlas decode -> the permanentword registry entry (the
    // kanjiSys base = the ORIG's boot FontTransImage copy) and the empty
    // tempword -> its entry; the tempword keeps ONE GL name and the bakes
    // glTexSubImage2D into it.
    if (window == nullptr || glContext == nullptr) return;
    void* atlas = cdSyncLoad(6);  // "cddata/font/jt22.txm"
    if (atlas == nullptr) return;
    const uint8_t* a = static_cast<const uint8_t*>(atlas);
    std::memcpy(ek::p_tempword + 0x10, a + 0x10, 64);  // the atlas CLUT copy
    int aw = 0, ah = 0;
    std::vector<uint8_t> atlasRgba = ek::decodeT4(a, 0, aw, ah);
    int tw = 0, th = 0;
    std::vector<uint8_t> tempRgba = ek::decodeTempwordFull(tw, th);

    static ek::PFN_glGenTextures gen =
        reinterpret_cast<ek::PFN_glGenTextures>(SDL_GL_GetProcAddress("glGenTextures"));
    static ek::PFN_glBindTexture bindTex =
        reinterpret_cast<ek::PFN_glBindTexture>(SDL_GL_GetProcAddress("glBindTexture"));
    static ek::PFN_glTexImage2D tex2D =
        reinterpret_cast<ek::PFN_glTexImage2D>(SDL_GL_GetProcAddress("glTexImage2D"));
    static ek::PFN_glTexParameteri texPar =
        reinterpret_cast<ek::PFN_glTexParameteri>(SDL_GL_GetProcAddress("glTexParameteri"));
    if (!gen || !bindTex || !tex2D || !texPar) return;

    SDL_GL_MakeCurrent(static_cast<SDL_Window*>(window),
                       static_cast<SDL_GLContext>(glContext));
    const auto upload = [&](const uint8_t* rgba, int w, int h) -> unsigned {
        unsigned name = 0;
        gen(1, &name);
        if (name == 0) return 0;
        bindTex(ek::kGL_TEXTURE_2D, name);
        texPar(ek::kGL_TEXTURE_2D, ek::kGL_TEXTURE_MIN_FILTER, ek::kGL_LINEAR);
        texPar(ek::kGL_TEXTURE_2D, ek::kGL_TEXTURE_MAG_FILTER, ek::kGL_LINEAR);
        texPar(ek::kGL_TEXTURE_2D, ek::kGL_TEXTURE_WRAP_S, ek::kGL_CLAMP_TO_EDGE);
        texPar(ek::kGL_TEXTURE_2D, ek::kGL_TEXTURE_WRAP_T, ek::kGL_CLAMP_TO_EDGE);
        tex2D(ek::kGL_TEXTURE_2D, 0, ek::kGL_RGBA, w, h, 0, ek::kGL_RGBA,
              ek::kGL_UNSIGNED_BYTE, rgba);
        return name;
    };
    const unsigned atlasTex = upload(atlasRgba.data(), aw, ah);
    ek::s_tempwordTex = upload(tempRgba.data(), tw, th);
    SDL_GL_MakeCurrent(static_cast<SDL_Window*>(window), nullptr);

    auto& reg = gfx::comMemTexRegistry();
    gfx::ComMemTexEntry& e0 = reg[static_cast<const void*>(K)];
    e0.gl = atlasTex;
    e0.rgba.clear();
    e0.w = aw;
    e0.h = ah;
    gfx::ComMemTexEntry& e1 = reg[static_cast<const void*>(ek::p_tempword)];
    e1.gl = ek::s_tempwordTex;
    e1.rgba.clear();
    e1.w = tw;
    e1.h = th;
    std::printf("[kanji] glyph pipeline: atlas %dx%d tex=%u tempword %dx%d "
                "tex=%u pool=%p pack=%p\n",
                aw, ah, atlasTex, tw, th, ek::s_tempwordTex,
                ek::asPtr(ek::rd32(K, 0x50)),
                ek::asPtr(ek::rd32(K, 0x5c)));
}

}  // namespace dgf
