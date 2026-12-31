// com_mem_textures.h — the com_mem renderer bridge: the loaded blobs ->
// decodeTxmToRgba (the authoritative TXM decoder in texture_mesh.h) ->
// RGBA8 -> the upload seam -> the registry {the blob pointer -> the
// texture handle}.
//
// The blob format (the empirical decode, matching texture_mesh.h's
// TxmHeader): imageMemoryFormat=+0x00 (0x14 = PSM_T4, the 4bpp indexed),
// textureFormat=+0x01, the dims at +2/+4, the CLUT fmt/8x2 at
// +8/+0xa/+0xc; [16-byte head][CLUT][image] per blob.
//
// The consumers: the sprite creations carry the blob pointers as the tex
// handles (the pad procs' rehydration; getTxmDatHead(com_mem, id) = the
// blob); the renderer's sprite path resolves the registry at the draw.
#pragma once

#include "../gamelogic/game_loop.h"    // the GameState + the fwd-decl order
#include "../gamelogic/native_ports.h"  // getTxmDatHead/spRegisterHandle/the sidecar
#include "../assets/texture_mesh.h"  // decodeTxmToRgba (the authoritative)
#include "com_mem_registry.h"
#include "pad_proc.h"                // the ComMemPackage family

#include <algorithm>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <unordered_map>

namespace dgf {
namespace gfx {

// The upload seam: (rgba, w, h) -> the renderer's texture handle. The
// host binds the GL path (the context thread); null = the decode-only.
inline uintptr_t (*s_comMemUpload)(const uint8_t* rgba, int w, int h) = nullptr;

// The registry: the blob pointer (the tex handle the sprite creations
// carry) -> the uploaded GL texture name. The uploads happen in the
// current-context window (the main init before the render-thread handoff) —
// real handles at the boot, no lazy cache.

// Register all: decodeTxmToRgba per blob (the authoritative decoder; the
// linear indexed reads — the GS swizzle, if the data demands it, is a
// separately proven decoder/golden test per the recorded review), then
// the upload seam -> the registry keyed by the blob pointer. Returns the
// registered texture count.
inline size_t comMemRegisterTextures() {
    auto& pkg = g_comMem;
    if (pkg.blobs.empty() || pkg.image.size() < 12) return 0;
    uint32_t count = 0;
    std::memcpy(&count, pkg.image.data() + 4, 4);
    if (count == 0 || count > pkg.blobs.size()) count = (uint32_t)pkg.blobs.size();
    size_t registered = 0;
    for (uint32_t i = 0; i < count; ++i) {
        const uint8_t* blob = static_cast<const uint8_t*>(pkg.blobs[i]);
        if (!blob) continue;
        uint32_t off = 0, size = 0;
        if (8 + i * 8 + 8 <= pkg.image.size()) {
            std::memcpy(&off, pkg.image.data() + 8 + i * 8, 4);
            std::memcpy(&size, pkg.image.data() + 8 + i * 8 + 4, 4);
        }
        if (size == 0 || off + size > pkg.image.size()) continue;
        try {
            auto [w, h, rgba] = decodeTxmToRgba(blob, size, /*unswizzleT8=*/true);
            if (rgba.empty() || w <= 0 || h <= 0) continue;
            // The palette convention (CreateALTexture, the rule menu_texture.h
            // applies to its indexed menu path): palette alpha is min(2a,255),
            // so the 0x80 "opaque" entries become 0xFF. The PSM_T4 (indexed4)
            // blobs are a 4444 class in the original: each channel keeps its
            // top 4 bits and expands as c4*17. Checked texel-for-texel against
            // the original's 520x256 menu upload (RGB via v>>4, alpha 0x80->0xF).
            // The T8 CLUT order (decodeTxmToRgba unswizzleT8: CreateALTexture 0x197a2c copies the groups 1 and 2 of every 32 entries swapped).
            const auto hdr = parseTxmHeader(blob, size);
            if (hdr.clutMemoryFormat == 0 &&
                (hdr.imageMemoryFormat == 0x13 || hdr.imageMemoryFormat == 0x14)) {
                // tools/lane/mseq_texcmp.py + the original's uploads of the title -> TOP / list / route select hold (scenario a2, TEX_ALL): every com_mem page the original uploads is RGBA 4444, the one PSM_T8
                // entry (15, the 40x40 'Cr' coin page) included: its upload (type 0x8033, token a878cfcb) equals this decode with every channel cut to 4 bits and expanded x 17 (0 texels differ; the 8-bit decode
                // differs by up to 15 levels). The earlier rule here was T4 only. (menu_mem_fj / menu_mem_us, a different pack, keep full 8-bit channels: their T8 pages equal the original's RGBA8 uploads exactly.)
                // DGF_COMMEM_T8_8BIT=1 keeps the T8 entry at 8 bits.
                static const bool t8Full = std::getenv("DGF_COMMEM_T8_8BIT") != nullptr;
                const bool is4444 = hdr.imageMemoryFormat == 0x14 || (hdr.imageMemoryFormat == 0x13 && !t8Full);
                for (size_t px = 0; px + 3 < rgba.size(); px += 4) {
                    for (size_t c = 0; c < 4; ++c) {
                        uint32_t v = rgba[px + c];
                        if (c == 3) v = std::min(255u, v * 2u);
                        if (is4444) v = (v >> 4) * 17u;
                        rgba[px + c] = static_cast<uint8_t>(v);
                    }
                }
            }
            const uintptr_t tex =
                s_comMemUpload ? s_comMemUpload(rgba.data(), w, h) : 0;
            auto& e = comMemTexRegistry()[blob];
            e.gl = tex;          // the shared entry: the GL name only on
            e.rgba.clear();      // the direct path (the payload unused)
            e.w = w;
            e.h = h;
            ++registered;
        } catch (const std::exception&) {
            continue;   // the sub-header stubs / the unsupported entries
        }
    }
    return registered;
}

}  // namespace gfx
}  // namespace dgf
