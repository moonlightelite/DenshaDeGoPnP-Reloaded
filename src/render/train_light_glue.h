// train_light_glue.h - the texture of the cab-view ego headlight patch (DispTrainLight 0x1db78c, InitTrainLight 0x1db6a8).
//
// The patch is rain_pdb.dat DAT model 2 (objLinkPdb(TrainLight, getRainPdbCtl(), 2)); its pass names the texture directory entry of rain_txm.dat (high half of
// the pass's first word, 0x00020101: entry 2, a 64 x 128 PSM_T8 + CLUT image of a half light pool: warm white at the centre edge, black outside, palette alpha 0x80).
// The original's GL trace of a night-class first live frame (Yamanote 2, tools/lane/orig_route_multi.sh GLDT=1, frames 4032..4035; the patch is the 12-index draw
// of program 16 between the world and the rain draws) uploads it as RGBA / UNSIGNED_SHORT_4_4_4_4 (id 1965, 64 x 128, type 32819, REPEAT, LINEAR) and draws it with
// blend (SRC_ALPHA, ONE), depth test on (LESS), depth mask off, cull back, uColor = (LightColor, LightAlpha / 128) (the trace's frames still have LightAlpha 0),
// fragment shader `col = texture2D(s_texture[0], uv) * vColor` (no mask plane).
//
// The upload convention is the flare textures' (sun_flare_glue.h registerTextures): CreateALTexture in play runs after MenuEnd 0x1ef644 set
// ALTextureImp::ConvTextureUse16 = 1, so SetImageMain 0x38a296 uploads the T8 blob as RGBA4444: palette alpha min(2a, 255), then every channel keeps its top 4
// bits and expands as c4 * 17.
#pragma once

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "../assets/allz.h"
#include "../assets/dat_loader.h"
#include "../assets/texture_mesh.h"
#include "../assets/train_light.h"
#include "../graphics/com_mem_textures.h"   // s_comMemUpload

namespace dgf {
namespace trainlight {

// The decoded RGBA of rain_txm.dat entry `tex` with the in-play 4444 quantisation applied; empty on any failure.
inline std::vector<uint8_t> decodeTexture4444(const std::string& dataPath, int tex, int& w, int& h) {
    w = h = 0;
    std::ifstream f(dataPath + "/cddata/3d/effect/rain_txm.dat", std::ios::binary);
    if (!f || tex < 0) return {};
    const std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    const auto us = allzHeaderCheck(raw.data(), raw.size());
    const std::vector<uint8_t> dec = us > 0 ? allzDecompress(raw.data(), raw.size()) : raw;
    if (dec.size() < 8) return {};
    const DatContainer c = parseDat(dec.data(), dec.size());
    if (static_cast<uint32_t>(tex) >= c.entryCount) return {};
    const std::vector<uint8_t> blob = c.getEntryData(static_cast<uint32_t>(tex));
    try {
        auto [tw, th, rgba] = decodeTxmToRgba(blob.data(), blob.size(), /*unswizzleT8=*/true);
        if (rgba.empty() || tw <= 0 || th <= 0) return {};
        const auto hdr = parseTxmHeader(blob.data(), blob.size());
        if (hdr.clutMemoryFormat == 0 && (hdr.imageMemoryFormat == 0x13 || hdr.imageMemoryFormat == 0x14)) {
            for (size_t px = 0; px + 3 < rgba.size(); px += 4) {
                for (size_t k = 0; k < 4; ++k) {
                    uint32_t v = rgba[px + k];
                    if (k == 3) v = std::min(255u, v * 2u);
                    rgba[px + k] = static_cast<uint8_t>((v >> 4) * 17u);
                }
            }
        }
        w = tw;
        h = th;
        return rgba;
    } catch (const std::exception&) {
        return {};
    }
}

// Decode and upload (in the context window of the com_mem registration); 0 = nothing to draw.
inline uintptr_t uploadTexture(const std::string& dataPath, int tex) {
    int w = 0, h = 0;
    std::vector<uint8_t> rgba = decodeTexture4444(dataPath, tex, w, h);
    if (rgba.empty() || !gfx::s_comMemUpload) return 0;
    return gfx::s_comMemUpload(rgba.data(), w, h);
}

// The GL name of the patch's texture (0 until registerTexture ran in the context window, or when rain_pdb / rain_txm cannot be read).
inline uintptr_t& glName() {
    static uintptr_t g = 0;
    return g;
}

// The boot step: decode model 2 of rain_pdb.dat for the texture directory entry its pass names, then decode / upload that entry of rain_txm.dat.
inline uintptr_t registerTexture(const std::string& dataPath) {
    std::ifstream rf(dataPath + "/cddata/3d/effect/rain_pdb.dat", std::ios::binary);
    if (!rf) return 0;
    const std::vector<uint8_t> rb((std::istreambuf_iterator<char>(rf)), std::istreambuf_iterator<char>());
    const TrainLightMesh m = decodeTrainLightMesh(rb.data(), rb.size(), 2);
    if (m.empty() || m.tex < 0) return 0;
    glName() = uploadTexture(dataPath, m.tex);
    return glName();
}

}  // namespace trainlight
}  // namespace dgf
