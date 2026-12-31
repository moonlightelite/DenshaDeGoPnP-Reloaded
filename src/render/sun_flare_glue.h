// sun_flare_glue.h - the host side of the sun flare (sun_flare_run.h): the run init on a new run (InitSunFlare, called from the original's
// initMapMainAfter 0x1e78cc), the SunPoly box in the 2D box pool (entryFastBox 0x1ae870, drained by sortPoly like every other box), the flare
// sprites (entrySprite 0x1b1724, drained by sortSprite) and their per-frame rewrite (DispSunFlare 0x211110: the box's four vertex colours' high byte;
// every sprite's position, colour words and hide bit).
//
// The box is the _regpoly InitSunFlare()::p (0x60f220): flags 0x1000 (the four-colour path of sortPoly), priority 0x78, the vertices
// (-75, 0) (0x2a2, 0) (-75, 0x1a5) (0x2a2, 0x1a5) (0xffffffb5 / 0x2a2 / 0x1a5 in DAT_0060f228..0x60f250: the canvas plus margins; the in-game 2D canvas
// of the port is 600 x 420 units scaled by H / 420) and the colour r | g << 8 | b << 16 of the diagram's flare set with alpha 0.
//
// The three flare objects are drawn from the Effect.aar assets InitSunFlare's switch names (sun_flare_effect.h), not from the PS2 display lists of sun_flare_pdb.dat.
//
// The sprites are InitSunFlare's final loop: for every entry of the flare list one _regsprite {flags 0xc0000000 (hidden, additive), depth 0x79, position
// (200, 200), colour 0x808080, crop 0x40 (entries of type 0: four copies turned by 0x400 each) or 0x20 (type != 0), scale (scale << 12) / 100} on the
// texture of the flare TXM directory (sun_flare_txm.dat, readSunFlare 0x210c6c: queuePdbFB(FlarePdbctl, 0x10, 0x11)) the entry names. DispSunFlare shows them
// on the line through the screen centre: x = (0x278 - 2 A) * pos / 100 + A - 0x10, y = (0x1c4 - 2 B) * pos / 100 + B - 0x10 (A, B = the sun object's
// screen coordinates), colour = alpha << 24 | b << 16 | g << 8 | r with alpha = (int)(FlareAlphaTrace * 0.8f * bright); with FlareAlphaTrace 0 they are hidden.
#pragma once

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "../assets/allz.h"
#include "../assets/alar.h"
#include "../assets/dat_loader.h"
#include "../assets/texture_mesh.h"
#include "../gamelogic/game_loop.h"
#include "../gamelogic/native_ports.h"
#include "../graphics/com_mem_textures.h"   // s_comMemUpload, comMemTexRegistry
#include "../graphics/sprite_drain.h"
#include "sun_flare_draw.h"
#include "sun_flare_run.h"

namespace dgf {
namespace sunflare {

inline Run& runState() {
    static Run r;
    return r;
}
inline void*& polySlot() {
    static void* p = nullptr;
    return p;
}
// The sprite records of the entries (entry + 0x20..0x2c of the original's SunFlareTbl): up to 4 per entry.
constexpr int kMaxEntries = 40;
inline void* (&spriteSlots())[kMaxEntries][4] {
    static void* s[kMaxEntries][4] = {};
    return s;
}

// DGF_SUN_FLARE=0 opts the flare out (A/B aid, default on).
inline bool knob() {
    static const bool on = [] {
        const char* v = std::getenv("DGF_SUN_FLARE");
        return !(v != nullptr && v[0] == '0');
    }();
    return on;
}

// ── The flare textures (readSunFlare: cddata/3d/effect/sun_flare_txm.dat, the PDB texture directory) ─────────────────────────────────────────────
// Decoded and uploaded once at the boot, in the context window of the com_mem registration (s_comMemUpload), keyed by the entry blob like the other
// TXM heads: entrySprite takes the blob as its TXM_HEAD (width / height at +2 / +4) and the sprite drain resolves it through the registry.
inline std::vector<std::vector<uint8_t>>& flareBlobs() {
    static std::vector<std::vector<uint8_t>> v;
    return v;
}
inline size_t registerTextures(const std::string& dataPath) {
    std::ifstream f(dataPath + "/cddata/3d/effect/sun_flare_txm.dat", std::ios::binary);
    if (!f) return 0;
    const std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    const auto us = allzHeaderCheck(raw.data(), raw.size());
    const std::vector<uint8_t> dec = us > 0 ? allzDecompress(raw.data(), raw.size()) : raw;
    if (dec.size() < 8) return 0;
    const DatContainer c = parseDat(dec.data(), dec.size());
    auto& blobs = flareBlobs();
    blobs.clear();
    blobs.reserve(c.entryCount);
    for (uint32_t i = 0; i < c.entryCount; ++i) blobs.push_back(c.getEntryData(i));
    size_t registered = 0;
    for (const auto& blob : blobs) {
        try {
            auto [w, h, rgba] = decodeTxmToRgba(blob.data(), blob.size(), /*unswizzleT8=*/true);
            if (rgba.empty() || w <= 0 || h <= 0) continue;
            // The palette convention of CreateALTexture (com_mem_textures.h): palette alpha is min(2a, 255). Unlike the com_mem textures (created at boot and in the menu), the
            // flare textures are created in play: InitSunFlare 0x210d62 calls CreateALTexture(txm, true, false) for the whole texture directory of the run's first flare
            // diagram, after MenuEnd 0x1ef644 has set ALTextureImp::ConvTextureUse16 = 1, so ALTextureImpGLES::SetImageMain 0x38a296 uploads every one of them (the PSM_T8
            // blobs as well) as RGBA / UNSIGNED_SHORT_4_4_4_4: each channel keeps its top 4 bits and expands as c4 * 17. (The original's Tokaido 44 start frame shows
            // it: the olive disc (22, 26, 5) adds (17, 17, 0), the neutral (15, 15, 15) disc adds nothing.)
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
            const uintptr_t tex = gfx::s_comMemUpload ? gfx::s_comMemUpload(rgba.data(), w, h) : 0;
            auto& e = gfx::comMemTexRegistry()[blob.data()];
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

// ── The flare objects' assets (InitSunFlare 0x210cd4 -> DALObjectAdd 0x19b0b8 -> ALAssemble::AssembleTry: Effect.aar, see sun_flare_effect.h) ───────────────────────────────────
struct EffectObj {
    bool ok = false;
    EffectMeshData mesh;
    uintptr_t gl = 0;       // the ALIG image as 4444 (the original's upload of the Tokaido 44 start frame equals it bit for bit)
    uintptr_t glMask = 0;   // its alpha channel (0: the image is opaque, the renderer's white mask applies)
};
inline EffectObj (&effectObjs())[5] {
    static EffectObj e[5];
    return e;
}
// Decodes the five flare assets of <dataPath>/Effect.aar (once, at the boot, in the GL context window of registerTextures). A missing archive or a block that is not of the verified
// layout leaves that object undrawn (nothing is substituted).
inline EffectObj& trainFrontFlareObj() {
    static EffectObj e;
    return e;
}
inline size_t registerEffectModels(const std::string& dataPath) {
    std::ifstream f(dataPath + "/Effect.aar", std::ios::binary);
    if (!f) return 0;
    const std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    std::vector<ArchiveEntry> entries;
    try {
        entries = loadAlar(raw.data(), raw.size());
    } catch (const std::exception&) {
        return 0;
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
    auto load = [&](uint32_t id, EffectObj& eo) {
        eo = EffectObj{};
        std::vector<uint8_t> ams, aig;
        std::string why;
        if (!entryBytes(0x44000000u | id, ams) || !decodeFlareAms(ams.data(), ams.size(), eo.mesh, &why)) {
            std::fprintf(stderr, "[sunflare] Effect.aar asset 0x%06x: %s\n", id, why.empty() ? "mesh missing" : why.c_str());
            return false;
        }
        int w = 0, h = 0;
        std::vector<uint8_t> rgba, mask;
        if (!entryBytes(0x42000000u | eo.mesh.texId, aig) || !decodeAlig4444(aig.data(), aig.size(), w, h, rgba, mask)) {
            std::fprintf(stderr, "[sunflare] Effect.aar asset 0x%06x: texture 0x%06x missing or not BGRA\n", id, eo.mesh.texId);
            return false;
        }
        eo.gl = gfx::s_comMemUpload ? gfx::s_comMemUpload(rgba.data(), w, h) : 0;
        bool opaque = true;
        for (size_t i = 3; i < rgba.size(); i += 4) opaque = opaque && rgba[i] == 255;
        if (!opaque) eo.glMask = gfx::s_comMemUpload ? gfx::s_comMemUpload(mask.data(), w, h) : 0;
        eo.ok = eo.gl != 0 && (opaque || eo.glMask != 0);
        return eo.ok;
    };
    size_t ok = 0;
    for (int k = 0; k < 5; ++k)
        if (load(flareAssetId(k), effectObjs()[k])) ++ok;
    if (load(kTrainFrontFlareAsset, trainFrontFlareObj())) ++ok;
    return ok;
}
// The headlight patch's model and texture for the renderer (colour / alpha are the renderer's: LightAlpha / 128).
inline DrawObj trainFrontFlareDraw() {
    DrawObj o;
    const EffectObj& eo = trainFrontFlareObj();
    if (!eo.ok) return o;
    o.gl = static_cast<uint32_t>(eo.gl);
    o.glMask = static_cast<uint32_t>(eo.glMask);
    o.tri = eo.mesh.tri;
    o.raw = eo.mesh.raw;   // the raw s16 positions and the mesh law for the direct draw (the renderer's headlight block)
    o.lawS = eo.mesh.lawS;
    for (int q = 0; q < 3; ++q) o.lawOff[q] = eo.mesh.lawOff[q];
    return o;
}

inline void releasePoly() {
    if (polySlot() != nullptr) cancelPoly(&polySlot());
    gfx::spritedrain::polyDrainSkip() = nullptr;
}
inline void releaseSprites() {
    auto& s = spriteSlots();
    for (auto& row : s)
        for (void*& rec : row)
            if (rec != nullptr) cancelSprite(&rec);
}

// The _regpoly of InitSunFlare (0x210cd4): words as the decompile stores them (DAT_0060f220.. = flags, priority, then x / y / colour per vertex).
inline void registerPoly(const Run& r) {
    uint32_t p[19] = {};
    p[0] = 0x1000;
    p[1] = 0x78;
    const int32_t x0 = -75, x1 = 0x2a2, y0 = 0, y1 = 0x1a5;
    p[2] = static_cast<uint32_t>(x0);  p[3] = static_cast<uint32_t>(y0); p[4] = r.polyColour;
    p[5] = static_cast<uint32_t>(x1);  p[6] = static_cast<uint32_t>(y0); p[7] = r.polyColour;
    p[8] = static_cast<uint32_t>(x0);  p[9] = static_cast<uint32_t>(y1); p[10] = r.polyColour;
    p[11] = static_cast<uint32_t>(x1); p[12] = static_cast<uint32_t>(y1); p[13] = r.polyColour;
    releasePoly();
    polySlot() = entryFastBox(nullptr, p);
    // The original draws the sprites and the boxes in ONE list (DALPrimAdd of sortPoly / DALSpriteAdd of sortSprite), the larger priority value first: the veil's box (priority 0x78) comes AFTER
    // the ghost sprites (0x79), over them, and BEFORE the HUD sprites (0x41..0x4d, smaller values, drawn later). The Tokaido 44 start frame's original draw stream shows it: the 23 additive ghost
    // sprites are draws 177..199, the veil (prog 4, uColor (0.91, 1, 1, 20/128), SRC_ALPHA / ONE_MINUS_SRC_ALPHA) is draw 200, and the HUD follows; a replay of the original's own 23 sprite draws
    // adds exactly what the port added, while the original's picture shows 0.80 times that (orig - port without sprites, least squares R 0.81 / G 0.82 over 20497 pixels): the veil's alpha 0.157
    // darkens the discs by 1 - 0.157. The 2D prim path draws a box under the whole sprite batch, i.e. under the ghost sprites; the HUD box drain's owner decision (hudsp::polyDrain: a box
    // with a sprite behind it goes to the batch, the prim command is withdrawn) puts it in the original's place. DGF_SUN_POLY_ORDER=0 keeps the earlier prim-path-only draw.
    static const bool orderKnob = [] { const char* v = std::getenv("DGF_SUN_POLY_ORDER"); return !(v != nullptr && v[0] == '0'); }();
    if (!orderKnob) gfx::spritedrain::polyDrainSkip() = polySlot();
}

// The sprites (InitSunFlare 0x210f9e..0x211040): one hidden additive sprite per entry (four turned copies for the entries of type 0).
inline void registerSprites(const Run& r) {
    releaseSprites();
    if (r.set < 0) return;
    const FlareSet& fs = kFlareSets[r.set];
    auto& slots = spriteSlots();
    for (int e = 0; e < fs.entryCount && e < kMaxEntries; ++e) {
        const FlareEntry& en = kFlareEntries[fs.firstEntry + e];
        if (en.tex < 0 || static_cast<size_t>(en.tex) >= flareBlobs().size()) continue;
        void* blob = flareBlobs()[static_cast<size_t>(en.tex)].data();
        RegSprite sp{};
        sp.flags = 0xc0000000u;   // local_c8.flags: hidden (bit 31) and additive (bit 30)
        sp.field04 = 0x79;        // draw priority
        sp.field08 = 200;
        sp.field0c = 200;
        sp.field10 = 0x808080;
        sp.field14 = 0;
        sp.field20 = (en.scale << 12) / 100;
        sp.field24 = sp.field20;
        sp.field28 = 0;
        if (en.type == 0) {
            sp.cropWidth = 0x40;
            sp.cropHeight = 0x40;
            for (int k = 0; k < 4; ++k) {
                slots[e][k] = entrySprite(nullptr, blob, &sp);
                sp.field28 += 0x400;   // the quarter turns of the four copies
            }
        } else {
            sp.cropWidth = 0x20;
            sp.cropHeight = 0x20;
            slots[e][0] = entrySprite(nullptr, blob, &sp);
        }
    }
}

// The SunPoly alpha rewrite (DispSunFlare 0x2113ea..0x2113f2): vertex colours +0x1c / +0x28 / +0x34 / +0x40.
inline void writePolyAlpha(const Run& r) {
    void* slot = polySlot();
    if (slot == nullptr) return;
    namespace sd = dgf::gfx::spritedrain;
    const uint32_t a = static_cast<uint32_t>(r.polyAlpha) << 24;
    static const uint32_t off[4] = {0x1c, 0x28, 0x34, 0x40};
    for (uint32_t o : off) sd::recStore(slot, o, a | (sd::recLoad(slot, o) & 0xffffffu));
}

// The sprite rewrite (DispSunFlare 0x21141c..0x211608 / the hide loop 0x2113fa..0x211446). A, B = the sun object's screen coordinates.
inline void writeSprites(const Run& r) {
    namespace sd = dgf::gfx::spritedrain;
    if (r.set < 0) return;
    const FlareSet& fs = kFlareSets[r.set];
    auto& slots = spriteSlots();
    auto hide = [&](void* rec) { if (rec) sd::recStore(rec, 0x0c, sd::recLoad(rec, 0x0c) | 0x80000000u); };
    // DGF_SUN_SPR=0 hides the ghost sprites (audit aid).
    static const bool sprOff = [] { const char* e = std::getenv("DGF_SUN_SPR"); return e != nullptr && e[0] == '0'; }();
    if (r.alphaTrace == 0 || sprOff) {   // the sun is gone: every sprite hidden
        for (int e = 0; e < fs.entryCount && e < kMaxEntries; ++e) {
            hide(slots[e][0]);
            if (kFlareEntries[fs.firstEntry + e].type == 0)
                for (int k = 1; k < 4; ++k) hide(slots[e][k]);
        }
        return;
    }
    const int32_t A = r.sunA, B = r.sunB;
    const int32_t ax = 0x268 - A - (A - 0x10);   // the line through the screen centre: from the sun to its mirror image
    const int32_t ay = 0x1b4 - B - (B - 0x10);
    const float trace8 = static_cast<float>(r.alphaTrace) * 0.8f;
    for (int e = 0; e < fs.entryCount && e < kMaxEntries; ++e) {
        const FlareEntry& en = kFlareEntries[fs.firstEntry + e];
        const int32_t alpha = static_cast<int32_t>(trace8 * en.bright);   // vcvt.s32.f32: truncation
        const uint32_t colour = (static_cast<uint32_t>(alpha) << 24) | (static_cast<uint32_t>(en.b) << 16) | (static_cast<uint32_t>(en.g) << 8) |
                                static_cast<uint32_t>(en.r);
        const int32_t x = (ax * en.pos) / 100 + A - 0x10;
        const int32_t y = (en.pos * ay) / 100 + B - 0x10;
        const int copies = en.type == 0 ? 4 : 1;
        for (int k = 0; k < copies; ++k) {
            void* rec = slots[e][k];
            if (rec == nullptr) continue;
            static const uint32_t off[4] = {0x30, 0x38, 0x40, 0x48};
            for (uint32_t o : off) {
                sd::recStore(rec, o, colour);
                sd::recStore(rec, o + 4, 0);
            }
            sd::recStore(rec, 0x18, static_cast<uint32_t>(x));
            sd::recStore(rec, 0x1c, static_cast<uint32_t>(y));
            sd::recStore(rec, 0x0c, sd::recLoad(rec, 0x0c) & 0x7fffffffu);
        }
    }
}

// The flare objects of the frame as draw lists (the renderer places them as billboards at the sun position): object k's model is the Effect.aar asset its definition's model index
// names, its colour objRGB / 128 times the vertex colour and its alpha objAlpha / 128 times the vertex colour alpha, with the alpha of DispSunFlare's chain (object 0 keeps the
// InitSunFlare value 128). The original's uColor on the Tokaido 44 start frame: (0.9375, 0.9375, 0.8984) = LightColor, alpha 1.0 / 0.984 / 0.984 (128 / 128, 126 / 128, 126 / 128).
// Nothing is drawn while the sun is behind the camera (the GS depth gate of the object's screen coordinates).
inline void buildDrawObjects(const Run& r, std::vector<DrawObj>& out) {
    out.clear();
    if (!r.flareFlg || r.sunC != 0) return;
    static const int objMask = [] { const char* e = std::getenv("DGF_SUN_OBJ"); return e ? std::atoi(e) : 7; }();   // audit aid: bit k = draw object k
    for (int k = 0; k < r.objCount; ++k) {
        if (!(objMask & (1 << k))) continue;
        const FlareObjDef& d = kFlareObjDefs[r.objDef[k]];
        if (d.pdb < 0 || d.pdb >= 5) continue;
        const EffectObj& eo = effectObjs()[d.pdb];
        if (!eo.ok || eo.mesh.tri.empty()) continue;
        DrawObj o;
        o.gl = static_cast<uint32_t>(eo.gl);
        o.glMask = static_cast<uint32_t>(eo.glMask);
        o.col[0] = static_cast<float>(d.r) * (1.0f / 128.0f) * eo.mesh.vcol[0];
        o.col[1] = static_cast<float>(d.g) * (1.0f / 128.0f) * eo.mesh.vcol[1];
        o.col[2] = static_cast<float>(d.b) * (1.0f / 128.0f) * eo.mesh.vcol[2];
        o.alpha = static_cast<float>(r.objAlphaOf[k]) * (1.0f / 128.0f) * eo.mesh.vcol[3];
        o.tri = eo.mesh.tri;
        o.raw = eo.mesh.raw;
        o.lawS = eo.mesh.lawS;
        for (int q = 0; q < 3; ++q) o.lawOff[q] = eo.mesh.lawOff[q];
        out.push_back(std::move(o));
    }
}

// The sun direction the renderer projects (SunPos of the run); valid only while a flare run is live.
inline bool sunDirection(float out[3]) {
    const Run& r = runState();
    if (!r.flareFlg) return false;
    for (int k = 0; k < 3; ++k) out[k] = r.sunDir[k];
    return true;
}

// One frame of the flare. `A`, `B`, `C` = the flare object's screen coordinates of the frame before (gl_renderer.h sunScreen()).
inline void frameStep(GameState& s, int32_t A, int32_t B, int32_t C) {
    Run& r = runState();
    if (!knob()) return;
    const bool playing = s.menuFlow.screen == GameScreen::Playing;
    if (!playing) {   // the scene is not shown: the box and the sprites go, the next run starts clean (FlarDispFlg 0: mapFade 1 / fadeOutMap)
        if (r.flareFlg || polySlot() != nullptr) {
            releasePoly();
            releaseSprites();
            r = Run{};
        }
        return;
    }
    if (r.serial != s.runSerial) {   // a new run: InitSunFlare (the original's initMapMainAfter)
        const int policy = s.timeZonePolicy04;
        init(r, s.runSerial, s.diagramIndex, policy);
        releasePoly();
        releaseSprites();
        if (r.flareFlg) {
            registerPoly(r);
            registerSprites(r);
        }
    }
    if (!r.flareFlg) return;
    r.dispFlg = 1;   // mapFade(0) (0x1e7f40) SetFlareDispFlg(1) at the fade-in of the map
    r.sunA = A;
    r.sunB = B;
    r.sunC = C;
    Inputs in;
    in.viewType = s.viewType;
    in.segment = s.changeGameDataNo;
    in.runDir = s.train.runDir < 0.0f ? -1 : 1;
    in.replay = (s.gameCondition & GameCond::REPLAY) != 0;
    in.mainRailTag = s.mainRailTagID;
    frame(r, in);
    writePolyAlpha(r);
    writeSprites(r);
}

}  // namespace sunflare
}  // namespace dgf
