// game2d_pkg.h - the in-game HUD texture packages (the original's gamespman
// pair), loaded and registered like the com_mem package.
//
// Original (Ghidra + BinaryNinja, queueGameSp 0x1d19d4 / initGameSp 0x1d1898):
//   queueGameSp():  CdChangeFileReadAlloc(0);
//                   gamespman    (0x6d4b94) = queueTxmDatIDCB(-1, 1, 0xc, 0)
//                   DAT_006d4b98 (0x6d4b98) = queueTxmDatIDCB(-1, 1, 0xf, 0)
//                   queueGameSpState (0x6d4b9c) = 0
//   initGameSp():   mapTxmDat(0x6d4b98); once: CreateALTexture(gamespman) +
//                   CreateALTexture(0x6d4b98).
// File ids 0xc / 0xf in the CD name table (assets/cd_file_table.h) are
//   0xc = cddata/2d/game2d_mem.dat   (855 TXM blobs: the 9 speed-meter faces
//          ids 0..8, the digit strips at 0x145.., sign/lecture/pause parts)
//   0xf = cddata/2d/game2d_vram.dat  (59 TXM blobs: the dial parts, the
//          digit strips, the navi/clock/chain/life art)
// (com_vram.dat is 16 bytes: the vram files are separate real packages.)
//
// Both are DAT containers ("DAT\0", count, {offset,size}[count]) of TXM blobs
// ([16-byte head][CLUT][image], imageMemoryFormat 0x14 = PSM_T4 / 0x13 = PSM_T8,
// CLUT format 0 = RGBA8888 with the PS2 alpha 0x80 = opaque). The head
// pointer IS the blob (entrySprite reads width at +2 / height at +4).
//
// The port keeps the same host convention as g_comMem: an owning decoded
// image, the stable blob pointers, and a synthesised mode-1 table at the host
// pointer width so getTxmDatHead(pkg, id) works unchanged. The GL textures
// are created at boot (s_comMemUpload, the context-current window) and
// registered in comMemTexRegistry() keyed by the blob pointer, which is what
// the sprite drain's texture resolve and the sprite batch's UV math read.
// Every blob head is also entered in the sprite handle sidecar
// (spRegisterHandle) so a record whose +0x50 slot was written with a raw head
// still resolves.
#pragma once

#include "../gamelogic/game_loop.h"
#include "../gamelogic/native_ports.h"
#include "../assets/cd_file_table.h"
#include "../assets/texture_mesh.h"
#include "com_mem_registry.h"
#include "com_mem_textures.h"
#include "game2d_convert.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

namespace dgf {
namespace gfx {

struct Game2dPackage {
    void* image = nullptr;          // owning cdSyncLoad buffer (decompressed DAT)
    uint32_t count = 0;
    std::vector<void*> blobs;       // stable blob pointers (the TXM heads)
    std::vector<uint32_t> sizes;    // per-blob byte size
    std::vector<uint8_t> table;     // synthesised mode-1 table (host pointer width)
    bool loaded() const { return image != nullptr && count != 0; }
};

// gamespman (file 0xc) and the 0x6d4b98 package (file 0xf).
inline Game2dPackage& game2dMem()  { static Game2dPackage p; return p; }
inline Game2dPackage& game2dVram() { static Game2dPackage p; return p; }

// Decode one package (session-free, idempotent). Returns the blob count.
inline uint32_t game2dLoadPackage(int32_t fileId, Game2dPackage& pkg) {
    if (pkg.loaded()) return pkg.count;
    pkg.image = cdSyncLoad(fileId);
    if (!pkg.image) return 0;
    const uint8_t* d = static_cast<const uint8_t*>(pkg.image);
    uint32_t count = 0;
    std::memcpy(&count, d + 4, 4);
    if (std::memcmp(d, "DAT\0", 4) != 0 || count == 0 || count > 0x1000) {
        std::free(pkg.image);
        pkg.image = nullptr;
        return 0;
    }
    pkg.count = count;
    pkg.blobs.resize(count);
    pkg.sizes.resize(count);
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t off = 0, size = 0;
        std::memcpy(&off, d + 8 + i * 8, 4);
        std::memcpy(&size, d + 8 + i * 8 + 4, 4);
        pkg.blobs[i] = const_cast<uint8_t*>(d) + off;
        pkg.sizes[i] = size;
    }
    pkg.table.assign(8 + count * sizeof(void*), 0);
    const uint32_t one = 1;
    std::memcpy(pkg.table.data(), &one, 4);
    for (uint32_t i = 0; i < count; ++i) {
        void* p = pkg.blobs[i];
        std::memcpy(pkg.table.data() + 8 + i * sizeof(void*), &p, sizeof(p));
    }
    return count;
}

// Decode every blob (the com_mem convention, see comMemRegisterTextures:
// PS2 alpha 0x80 -> 0xFF, PSM_T4 stored as RGBA4444) and create the GL
// textures through the s_comMemUpload seam. Registers each blob in the
// com_mem registry (the sprite batch reads gl/w/h from it) and in the sprite
// handle sidecar. Returns the registered texture count.
inline size_t game2dRegisterTextures(Game2dPackage& pkg) {
    if (!pkg.loaded()) return 0;
    size_t registered = 0;
    for (uint32_t i = 0; i < pkg.count; ++i) {
        const uint8_t* blob = static_cast<const uint8_t*>(pkg.blobs[i]);
        const uint32_t size = pkg.sizes[i];
        spRegisterHandle(pkg.blobs[i]);
        auto it = comMemTexRegistry().find(blob);
        if (it != comMemTexRegistry().end() && it->second.gl != 0) continue;
        if (size < 16) continue;
        try {
            auto [w, h, rgba] = decodeTxmToRgba(blob, size, /*unswizzleT8=*/true);
            if (rgba.empty() || w <= 0 || h <= 0) continue;
            const auto hdr = parseTxmHeader(blob, size);
            if (hdr.clutMemoryFormat == 0 &&
                (hdr.imageMemoryFormat == 0x13 || hdr.imageMemoryFormat == 0x14)) {
                // game2d_convert.h: the alpha doubled, T4 and (default) T8 channels reduced to their top 4 bits like the original's RGBA4444 upload (DGF_GAME2D_T8_4444=0: the earlier 8-bit T8)
                game2dConvertChannels(rgba, hdr.imageMemoryFormat, game2dT8As4444());
            }
            const uintptr_t tex = s_comMemUpload ? s_comMemUpload(rgba.data(), w, h) : 0;
            auto& e = comMemTexRegistry()[blob];
            e.gl = tex;
            e.rgba.clear();
            e.w = w;
            e.h = h;
            ++registered;
        } catch (const std::exception&) {
            continue;
        }
    }
    return registered;
}

// The boot registration (main.cpp, right after comMemRegisterTextures()).
inline size_t game2dRegisterAll() {
    size_t n = 0;
    if (game2dLoadPackage(0xc, game2dMem())) n += game2dRegisterTextures(game2dMem());
    if (game2dLoadPackage(0xf, game2dVram())) n += game2dRegisterTextures(game2dVram());
    // Boot observability: the package object counts (the gamespman id space
    // — the basewindow's 0x13b/0x13c/0x13d fetches index these tables).
    std::printf("game2d pkg counts: mem=%u vram=%u\n",
                game2dMem().count, game2dVram().count);
    return n;
}

// The lect TXM package pages (the lecture bubbles / the chibi conductor-girl
// poses / the ○× marks / the pad-prompt frames): decoded by the session's
// ensureLectTxmPackage() (gamelogic/native_ports.h), uploaded + registered
// HERE so the sprite batch's texture resolve (s_sortTexResolve ->
// comMemTexRegistry, keyed by the blob pointer = the LectPage pointer) finds
// them. Without this every lect-package sprite draw resolves tex 0 and draws
// nothing (the 2026-11-03 lecture-display defect's root cause). The page
// rgba is the 0xAARRGGBB clut expansion; the com_mem convention re-packs it
// to RGBA bytes with the palette alpha min(2a,255) (0x80 opaque -> 0xFF).
inline size_t lectPagesRegisterTextures() {
    if (!dgf::ensureLectTxmPackage()) return 0;
    size_t registered = 0;
    for (size_t i = 0; i < dgf::lectTxmPages().size(); ++i) {
        const auto& pg = dgf::lectTxmPages()[i];
        const void* blob = dgf::lectTxmHead(i);
        if (!blob || pg.rgba.empty() || pg.width <= 0 || pg.rows <= 0) continue;
        auto it = comMemTexRegistry().find(blob);
        if (it != comMemTexRegistry().end() && it->second.gl != 0) continue;
        spRegisterHandle(const_cast<void*>(blob));
        std::vector<uint8_t> bytes(pg.rgba.size() * 4);
        for (size_t px = 0; px < pg.rgba.size(); ++px) {
            const uint32_t v = pg.rgba[px];
            bytes[px * 4 + 0] = static_cast<uint8_t>((v >> 16) & 0xff);
            bytes[px * 4 + 1] = static_cast<uint8_t>((v >> 8) & 0xff);
            bytes[px * 4 + 2] = static_cast<uint8_t>(v & 0xff);
            const uint32_t a = (v >> 24) & 0xff;
            bytes[px * 4 + 3] = static_cast<uint8_t>(a > 127u ? 255u : a * 2u);
        }
        const uintptr_t tex = s_comMemUpload ? s_comMemUpload(bytes.data(), pg.width, pg.rows) : 0;
        auto& e = comMemTexRegistry()[blob];
        e.gl = tex;
        e.rgba.clear();
        e.w = pg.width;
        e.h = pg.rows;
        ++registered;
    }
    return registered;
}

// queueGameSp (0x1d19d4): bind the two packages into the session
// (gamespman / 0x6d4b98) and clear queueGameSpState (0x6d4b9c).
inline bool game2dBindSession() {
    auto* s = nativeGameSession();
    if (!s) return false;
    game2dLoadPackage(0xc, game2dMem());
    game2dLoadPackage(0xf, game2dVram());
    if (game2dMem().table.empty() || game2dVram().table.empty()) return false;
    s->gameSpMan = game2dMem().table.data();
    s->spManTxmBig = game2dVram().table.data();
    s->queueGameSpState = 0;
    return true;
}

}  // namespace gfx
}  // namespace dgf
