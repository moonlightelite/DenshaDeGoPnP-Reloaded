// src/render/rain_draw.h - the draws of the rain and fog particle objects of DispFallRain (weather.h) as the original issues them (graphics/rain_chain.h has the chain).
//
// The original (Ghidra `dgf` + Binary Ninja, read 2026-11-11): InitFallRain 0x1cb1c1 queues every one of the ten objects (4 rain, 6 fog) as DALObjectAdd with the asset id 0x530000; ALAssemble resolves it to
// Effect.aar's ALMS 0x44530000 (rain3D050_0.ams) whose material table names the texture 0x530000, and the game's texture table answers that id with Effect.aar's ALTX 0x40530000 (a 128 x 128 EC1A image;
// the ETC1 colour plane is the `ctex` of the original's traces, token 04a601b1b9cc8931 at Osaka 32 and Yamanote 2: the same 8192 bytes sit at +0x38 of that entry), not with the 32 x 32 entry of
// Rain.aar that has the same id. Every visible object is one direct draw of the 600-vertex list (200 triangles): raw s16 positions and u16 / 4096 texture coordinates (the geometry of the nine draws of
// the Osaka 32 ring frame 1852 equals the decode of the entry bit for bit, tools: /code/lane_wt/lmp/py/meshcmp.py, tests/rain_chain_test.cpp), program 16 (texture x LightColor), uColor = (LightColor, the
// object's alpha / 128), blend (SRC_ALPHA, ONE), depth test on and depth mask off, back-face cull, GL_LINEAR / GL_CLAMP_TO_EDGE, drawn after the other trains and before the 2D layer (draws 264 .. 272 of
// that frame, behind the cars' lamp glows 260 .. 263).
//
// The fog objects (billboards, objRGBA alpha 0 or 1) come first and the rain objects after them: the six fog draws precede the three rain draws in every ring frame of the trace although the rain slots
// are opened first, i.e. the window group's list walks the objects in the reverse order of openObject. The trace cannot tell the order WITHIN a group apart (the objects fall and respawn in place), so
// the reverse order is used for both groups.
//
// DGF_RAIN_DIRECT=0 (default on) leaves the particles undrawn and keeps the earlier 2D streak layer of gl_renderer.h (DGF_RAIN_2D=1 also brings that layer back on top of them).
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "../assets/alar.h"
#include "../assets/allz.h"
#include "../assets/ams_oki.h"
#include "../assets/texture_mesh.h"
#include "../graphics/com_mem_textures.h"   // s_comMemUpload
#include "../graphics/rain_chain.h"
#include "weather.h"

namespace dgf {
namespace raindraw {

inline bool knob() {
    static const bool on = [] {
        const char* v = std::getenv("DGF_RAIN_DIRECT");
        return !(v != nullptr && v[0] == '0');
    }();
    return on;
}

// The 2D streak layer of the earlier port (not an original function: the original draws no 2D streaks) is OFF unless DGF_RAIN_2D=1.
inline bool legacy2d() {
    static const bool on = [] {
        const char* v = std::getenv("DGF_RAIN_2D");
        return v != nullptr && v[0] == '1';
    }();
    return on || !knob();
}

struct Asset {
    bool ok = false;
    std::vector<float> verts;   // 5 floats per vertex: raw s16 x, y, z (exact as floats), u, v (u16 / 4096)
    gfx::ALMatrix L;            // the list's position law (scale = extent * 0x38000100, offset = the header floats)
    uintptr_t gl = 0;           // the RGBA upload of the ETC1 colour plane
    int vertexCount = 0;
};
inline Asset& asset() {
    static Asset a;
    return a;
}

// Decodes Effect.aar's 0x44530000 (mesh) and 0x40530000 (texture) once at the boot, in the GL context window of the com_mem registration. A missing archive or an entry that does not decode leaves the
// particles undrawn (nothing is substituted).
inline bool registerAssets(const std::string& dataPath) {
    Asset& a = asset();
    a = Asset{};
    std::ifstream f(dataPath + "/Effect.aar", std::ios::binary);
    if (!f) return false;
    const std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    std::vector<ArchiveEntry> entries;
    try {
        entries = loadAlar(raw.data(), raw.size());
    } catch (const std::exception&) {
        return false;
    }
    auto entryBytes = [&](uint32_t id, std::vector<uint8_t>& out) {
        for (const ArchiveEntry& e : entries) {
            if (e.id != id) continue;
            if (e.isCompressed) out = allzDecompress(raw.data() + e.offset, e.compressedSize);
            else out.assign(raw.data() + e.offset, raw.data() + e.offset + e.compressedSize);
            return !out.empty();
        }
        return false;
    };
    std::vector<uint8_t> ams, altx;
    if (!entryBytes(0x44000000u | gfx::kRainAssetId, ams) || !entryBytes(0x40000000u | gfx::kRainAssetId, altx)) {
        std::fprintf(stderr, "[rain] Effect.aar asset 0x%06x: mesh or texture entry missing\n", gfx::kRainAssetId);
        return false;
    }
    const AmsOkiMesh m = decodeAmsOkiBlock(ams.data(), ams.size());
    if (!m.rawValid || m.rawPos.size() != m.uv.size() / 2 * 3 || m.rawPos.empty() || m.posScale == 0.0f) {
        std::fprintf(stderr, "[rain] Effect.aar asset 0x%06x: the mesh does not decode\n", gfx::kRainAssetId);
        return false;
    }
    // ALTX container: "ALTX" header (0x18 bytes), then the ALIG image at +0x18 (EC1A: the ETC1 colour plane first)
    AligEtc1Image img;
    if (altx.size() < 0x40 || !decodeAligSceneRgb8(altx.data(), altx.size(), 0x18, img) || img.width <= 0 || img.height <= 0 ||
        img.rgb8.size() < static_cast<size_t>(img.width) * img.height * 3) {
        std::fprintf(stderr, "[rain] Effect.aar asset 0x%06x: the texture does not decode\n", gfx::kRainAssetId);
        return false;
    }
    std::vector<uint8_t> rgba(static_cast<size_t>(img.width) * img.height * 4, 255);
    for (size_t i = 0; i < static_cast<size_t>(img.width) * img.height; ++i) {
        rgba[4 * i + 0] = img.rgb8[3 * i + 0];
        rgba[4 * i + 1] = img.rgb8[3 * i + 1];
        rgba[4 * i + 2] = img.rgb8[3 * i + 2];
    }
    a.gl = gfx::s_comMemUpload ? gfx::s_comMemUpload(rgba.data(), img.width, img.height) : 0;
    if (a.gl == 0) return false;
    a.vertexCount = static_cast<int>(m.rawPos.size() / 3);
    a.verts.reserve(static_cast<size_t>(a.vertexCount) * 5);
    for (int v = 0; v < a.vertexCount; ++v) {
        a.verts.push_back(static_cast<float>(m.rawPos[3 * v + 0]));
        a.verts.push_back(static_cast<float>(m.rawPos[3 * v + 1]));
        a.verts.push_back(static_cast<float>(m.rawPos[3 * v + 2]));
        a.verts.push_back(m.uv[2 * v + 0]);
        a.verts.push_back(m.uv[2 * v + 1]);
    }
    const float bounds[4] = {m.posOff[0], m.posOff[1], m.posOff[2], 0.0f};
    gfx::wallStripModelL(m.posScale, bounds, a.L);
    a.ok = true;
    return true;
}

struct Draw {
    float mvp[16];   // GL upload order
    float alpha;     // uColor.a = objRGBA alpha / 128
    bool fog;
    int slot;
};

// The visible particle objects of this frame in the original's draw order (see the header). `cd` = the cab camera chain of the frame (needs the chain: no chain, no draw).
inline void collect(const gfx::CabCameraChainDetail& cd, std::vector<Draw>& out) {
    out.clear();
    if (!knob() || !asset().ok) return;
    if (wea::pdbActive == 0 || wea::rainOn == -1) return;
    if (std::getenv("DGF_NO_RAIN") != nullptr) return;   // the isolation A/B knob of the earlier rain layer leaves the particles out too
    gfx::ALMatrix44 view;
    gfx::wallStripViewMatrix(cd, view);
    auto emit = [&](const wea::RainSlot& s, bool fog, int slot) {
        const wea::WObj* o = s.obj;
        if (o == nullptr || !o->live || (o->attrs & wea::kAttrHide) != 0) return;
        gfx::RainObjectIn in;
        for (int k = 0; k < 3; ++k) {
            in.trans[k] = o->pos[k];
            in.rot[k] = o->rot[k];
        }
        in.billboard = (o->attrs & 0x02000000u) != 0;
        gfx::RainNode n;
        gfx::rainObjectNode(view, in, n);
        Draw d;
        gfx::rainObjectMvp(cd.vp, n, asset().L, d.mvp);
        d.alpha = static_cast<float>(o->rgba[3]) * 0.0078125f;   // __rendobj: the object's alpha * 0.0078125 (0x201744)
        d.fog = fog;
        d.slot = slot;
        out.push_back(d);
    };
    for (int i = 5; i >= 0; --i) emit(wea::foginf[i], true, i);
    for (int i = 3; i >= 0; --i) emit(wea::raininf[i], false, i);
}

}  // namespace raindraw
}  // namespace dgf
