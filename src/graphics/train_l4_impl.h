// src/graphics/train_l4_impl.h - the ported implementations of the L4
// train-render seams declared in train_seams.h, the host-side L5 state the
// ports read, and the bindL4Seams() helper that wires the bindable slots.
//
// Source of truth: Ghidra program `dgf` (decompiled 2026-09-01):
//   PdbCheckBound (0x1a99c8)   -> pdbCheckBoundReal   (the REAL frustum cull)
//   Vu0RotTransPersF (0x223fa0)-> vu0RotTransPersF
//   Vu0mic_CheckBoundBox3 (0x199a7c)        -> vu0micCheckBoundBox3      (shipped no-op stub)
//   Vu0mic_CheckBoundBoxFloor_nz (0x199a84) -> vu0micCheckBoundBoxFloorNz (shipped no-op stub)
//   Vu0mic_CheckBoundBox3_nz (0x199a80)     -> vu0micCheckBoundBox3Nz    (shipped no-op stub)
//   PdbOnTexture  (0x2049a8) -> pdbOnTextureReal  (via db2ModelTextureFlag /
//                                  DB2ModelOnTexture 0x195070)
//   PdbOffTexture (0x2049ec) -> pdbOffTextureReal (via db2ModelTextureFlag /
//                                  DB2ModelOffTexture 0x195030)
//   PdbOnLight    (0x204920) -> pdbOnLightReal    (via db2ModelLightFlag /
//                                  DB2ModelOnLight 0x1950d0)
//   PdbOffLight   (0x204964) -> pdbOffLightReal   (via db2ModelLightFlag /
//                                  DB2ModelOffLight 0x1950b0)
//   WinSetDBBaseColorRGBF (0x196e38) -> winSetDBBaseColorRGBFReal (writes
//                                  s_dbBaseColor)
//   WinSetSpecularS (0x196e5c)       -> winSetSpecularSReal (writes
//                                  s_dbSpecularS)
//
// L5 state the __rendobj (0x201478) port reads through the train_seams.h
// seams:
//   ConvTextureUse16 - the original global byte 0x735954 (ALTextureImp::
//       ConvTextureUse16) -> the host byte g_convTextureUse16Byte. The
//       original's writers (MenuEnd 0x1ef629 sets it to 1 on menu exit;
//       native_ports.h:2284) are not yet ported; until they land the host
//       value is the image initial 0. The ALScreen* write chain is the AL
//       subagents' seam (a follow-up - see local/research/layer_briefs/).
//   getGameStatus()+0x354 - the host already has the real field
//       (GameState::gameStatus354, game_loop.h:1035); the binding to the
//       seam slot lives in main.cpp (the gamelogic dependency).
//
// Camera / screen adapters: the original PdbCheckBound takes an H_WIN* (the
// view at cam+0x30, the proj at cam+0x70, the screen block at
// win->screenPtr). The ported cull goes through the existing wgpGetCamera /
// winScreenPtr seams; the host adapters here read the camHost() singleton
// (the single main window - all window-group tokens map to it, the same
// convention as resolveWinGroupMain). camHost() self-inits on first use
// (token seams + the screen.proj = 480.0 image value).

#pragma once

#include "../assets/dat_loader.h"  // DatHeader + pdbGetBoundBallSize/BoxType/BoxAddress
#include "camera.h"          // ScreenState (scr->proj = the first float of the screen block)
#include "camera_host.h"     // camHost()
#include "train_seams.h"     // the seam slots + the CameraMatrices/WinGroup types
#include "pdb_model_variants.h"  // winSetDBBaseAlphaFReal (the WinSetDBBaseAlphaF port)

namespace dgf {
namespace gfx {

// ── PdbCheckBound (0x1a99c8) - the REAL frustum cull ───────────────────────
//
// The original signature: (H_WIN* win, ALMatrix* world, DAT_HEAD* dat).
// Byte-exact flow (decompile 2026-09-01):
//   v = the world translation (world+0x0c/+0x1c/+0x2c)
//   o = sceVu0ApplyMatrix(view, v) - the 4x4 thunk (0x199230 ->
//       ALVectorImp::Transform3_44 0x282124), called with the 4x4 view at
//       cam+0x30; only the top 3 rows are ever read.
//   ballSize = PdbGetBoundBallSize(dat) (the DAT entry count, a float)
//   Part 1 (o.z <= ballSize): the ball passes the near cull.
//       boxType 1 or 2 -> 0 (in bounds; PdbGetBoundBoxAddress is still
//       called, its result discarded); otherwise the (shipped no-op)
//       Vu0mic_CheckBoundBox3 result decides: bit 0 set -> 0xffffffff,
//       else (bits 1 AND 2 both set) ? 1 : 0.
//   Part 2 (o.z > ballSize): screenPos = Vu0RotTransPersF(proj, v) (the
//       proj at cam+0x70); r = ballSize * *(float*)win->screenPtr / o.z.
//       Fully outside the screen rectangle [1148..2948] x [1790..2306] at
//       radius r -> 0xffffffff; fully inside -> 0; straddling -> the
//       near (o.z <= 100) Vu0mic_CheckBoundBox3 / far Vu0mic_CheckBoundBox
//       {Floor_nz, 3_nz} tests per boxType (bit 0 set -> 0xffffffff, else
//       (bits 1 AND 2 both set) ? 1 : 0; boxType 1 near / boxType 2 far
//       fall through to 0).
//
// The ported implementation reads the camera through the wgpGetCamera seam
// and the screen scale through winScreenPtr -> winResolveScreen; a null
// screen (unbound token) returns 0 - the documented in-bounds fallback,
// the same value as the unbound pdbCheckBound seam.

// Vu0RotTransPersF (0x223fa0): out = (M * (v,1)).xyz / w. Composed from the
// op-ordered math.h primitives (ALVector4Assign 0x282568, ALVector4Imp::
// Transform4_44 0x2815fc - vmul seed + 3 fused vmla per row, ALVectorImp::
// Scaling 0x281f70 - plain multiplies), matching the original's op order
// (one vdiv for the 1/w, three plain multiplies).
inline void vu0RotTransPersF(ALVector& out, const ALMatrix44& m,
                             const ALVector& v) {
    ALVector4 t1{};
    vector4Assign(t1, v);
    ALVector4 t2{};
    vector4Transform44(t2, t1, m);
    ALVector p{};
    vectorAssign4(p, t2);
    sceVu0ScaleVector(out, p, 1.0f / t2.v[3]);
}

// The three Vu0mic bound-box tests ship as no-op stubs in the original
// (each body is `return 0;` - confirmed by decompile). The cull's box paths
// are therefore never discriminating in the shipping binary; the effective
// cull is the ball test (part 1) and the screen-rectangle test (part 2).
// Ported byte-exact (i.e. also no-ops) so the cull's control flow stays
// faithful if the stubs are ever replaced.
inline uint32_t vu0micCheckBoundBox3(const ALMatrix&, const ALMatrix44&,
                                     const ALVector*) {
    return 0;
}
inline uint32_t vu0micCheckBoundBoxFloorNz(const ALMatrix&, const ALMatrix44&,
                                           const ALVector*) {
    return 0;
}
inline uint32_t vu0micCheckBoundBox3Nz(const ALMatrix&, const ALMatrix44&,
                                       const ALVector*) {
    return 0;
}

// The real cull (PdbCheckBound 0x1a99c8) - see the block comment above.
inline int pdbCheckBoundReal(uint32_t hWinGroup, const ALMatrix& world,
                             uint32_t datPtr) {
    const CameraMatrices& cam = wgpGetCamera(hWinGroup);
    const DatHeader* h = reinterpret_cast<const DatHeader*>(
        static_cast<uintptr_t>(datPtr));

    const ScreenState* scr = winResolveScreen(winScreenPtr(hWinGroup));
    if (scr == nullptr) return 0;  // screen not wired: documented in-bounds

    // v = the world translation.
    const ALVector v{world.m[0][3], world.m[1][3], world.m[2][3]};

    // o = view * v - the original calls the 4x4 thunk with the 4x4 view at
    // cam+0x30; only the top 3 rows are read, so lift them into an
    // ALMatrix44 (row 3 zeroed - the ported 4x4 ops never read it).
    ALMatrix44 view44{};
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 4; ++c)
            view44.m[r][c] = cam.view.m[r][c];
    ALVector o{};
    sceVu0ApplyMatrix44(o, view44, v);

    const float ballSize = static_cast<float>(pdbGetBoundBallSize(h));
    // The 32-bit box address is a host pointer (the host maps the original
    // address space; the stubs ignore it, so a 0 word is a null, not a read).
    const ALVector* box = static_cast<const ALVector*>(
        reinterpret_cast<const void*>(
            static_cast<uintptr_t>(pdbGetBoundBoxAddress(h))));

    if (o.z <= ballSize) {
        // Part 1 - the ball is inside the near cull range.
        const int boxType = static_cast<int>(pdbGetBoundBoxType(h));
        if (boxType == 1 || (boxType != 0 && boxType == 2)) {
            (void)box;  // the original still dereferences (side effect only)
            return 0;
        }
        const uint32_t r3 = vu0micCheckBoundBox3(world, view44, box);
        if (r3 >> 31) return 0xffffffff;
        return (r3 & 6u) == 6u ? 1 : 0;
    }

    // Part 2 - project the origin and test the screen rectangle.
    ALVector screenPos{};
    vu0RotTransPersF(screenPos, cam.proj, v);
    const float rad = (ballSize * scr->proj) / o.z;
    const float x = screenPos.x, y = screenPos.y;
    if (rad + x < 1148.0f) return 0xffffffff;
    if (2948.0f < x - rad) return 0xffffffff;
    if (rad + y < 1790.0f) return 0xffffffff;
    if (2306.0f < y - rad) return 0xffffffff;
    if (1148.0f <= x - rad && rad + x <= 2948.0f &&
        1790.0f <= y - rad && rad + y <= 2306.0f) {
        return 0;
    }
    // Straddling the rectangle edge:
    const int boxType = static_cast<int>(pdbGetBoundBoxType(h));
    if (o.z <= 100.0f) {
        if (boxType != 1 && (boxType == 0 || boxType != 2)) {
            const uint32_t r3 = vu0micCheckBoundBox3(world, view44, box);
            if (r3 & 1u) return 0xffffffff;
            return (r3 & 6u) == 6u ? 1 : 0;
        }
    } else {
        if (boxType == 1) {
            const uint32_t r3 = vu0micCheckBoundBoxFloorNz(world, view44, box);
            if (r3 & 1u) return 0xffffffff;
            return (r3 & 6u) == 6u ? 1 : 0;
        }
        if (boxType == 0 || boxType != 2) {
            const uint32_t r3 = vu0micCheckBoundBox3Nz(world, view44, box);
            if (r3 & 1u) return 0xffffffff;
            return (r3 & 6u) == 6u ? 1 : 0;
        }
    }
    (void)box;
    return 0;
}

// ── The Pdb On/Off side-effect routines ────────────────────────────────────
//
// PdbOnTexture (0x2049a8) / PdbOffTexture (0x2049ec): for DAT tags 1..3
// (dat+0x10..+0x24 - tag[0] is the bound box), if the tag's size word != 0
// resolve the TDB model address (PdbGetTdbModelAddress 0x1c9274: the word at
// tdb+8 nonzero -> tdb + 8 + (tdb+0xc)*0x10 + 0x48, else the tdb itself) and
// walk its display list setting / clearing the texture bit (0x80000) on the
// per-mesh flag words. PdbOnLight (0x204920) / PdbOffLight (0x204964) walk
// the same lists toggling the light bit (0x1000) on the node flag word.

// PdbGetTdbModelAddress (0x1c9274).
inline const uint8_t* pdbGetTdbModelAddress(const uint8_t* tdb) {
    const uint32_t* w = reinterpret_cast<const uint32_t*>(tdb);
    if (w[2] != 0)
        return tdb + 8 + static_cast<size_t>(w[3]) * 0x10 + 0x48;
    return tdb;
}

// DB2ModelOnTexture (0x195070) / DB2ModelOffTexture (0x195030) - the texture
// flag walker. Node stride = 4 + n*4 words (n = the node's first word); the
// per-mesh target is the node + 4 words (or + n*4 + 8 when (flags & 0xf) !=
// 0); the mutation hits target+1 and target+5. The link word (2 words before
// the next node) is a 32-bit address - a host pointer on this target.
inline void db2ModelTextureFlag(uint8_t* model, bool on) {
    uint32_t* p1 = reinterpret_cast<uint32_t*>(model) + 8;
    uint32_t* p2 = p1;
    while (p2 != nullptr) {
        p2 = p1 + 4;
        if ((p1[1] & 0xfu) != 0)
            p2 = p1 + (p1[1] & 0xfu) * 4u + 8u;
        if (on) {
            p2[1] |= 0x80000u;
            p2[5] |= 0x80000u;
        } else {
            p2[1] &= 0xfff7ffffu;
            p2[5] &= 0xfff7ffffu;
        }
        p1 = p1 + p1[0] * 4u + 4u;
        p2 = reinterpret_cast<uint32_t*>(p1[-2]);
    }
}

// DB2ModelOnLight (0x1950d0) / DB2ModelOffLight (0x1950b0) - the light flag
// walker: ON clears bit 12 of the node flag word, OFF sets it (the bit's
// meaning is inverted relative to the names - the binary is authoritative).
inline void db2ModelLightFlag(uint8_t* model, bool on) {
    uint32_t* p1 = reinterpret_cast<uint32_t*>(model) + 8;
    uint32_t* p2 = p1;
    while (p2 != nullptr) {
        if (on)
            p1[1] &= 0xffffefffu;
        else
            p1[1] |= 0x1000u;
        p1 = p1 + p1[0] * 4u + 4u;
        p2 = reinterpret_cast<uint32_t*>(p1[-2]);
    }
}

// The four Pdb wrappers (one tag loop each; the original re-calls DatGetTag
// per tag - a pure function, same result).
inline void pdbOnTextureReal(uint32_t datPtr) {
    const void* dat = reinterpret_cast<const void*>(static_cast<uintptr_t>(datPtr));
    const Db2Pair* tag = datGetTag(dat);
    for (int i = 1; i <= 3; ++i) {
        if (tag[i].size != 0)
            db2ModelTextureFlag(
                const_cast<uint8_t*>(pdbGetTdbModelAddress(
                    reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(tag[i].ptr)))),
                true);
    }
}
inline void pdbOffTextureReal(uint32_t datPtr) {
    const void* dat = reinterpret_cast<const void*>(static_cast<uintptr_t>(datPtr));
    const Db2Pair* tag = datGetTag(dat);
    for (int i = 1; i <= 3; ++i) {
        if (tag[i].size != 0)
            db2ModelTextureFlag(
                const_cast<uint8_t*>(pdbGetTdbModelAddress(
                    reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(tag[i].ptr)))),
                false);
    }
}
inline void pdbOnLightReal(uint32_t datPtr) {
    const void* dat = reinterpret_cast<const void*>(static_cast<uintptr_t>(datPtr));
    const Db2Pair* tag = datGetTag(dat);
    for (int i = 1; i <= 3; ++i) {
        if (tag[i].size != 0)
            db2ModelLightFlag(
                const_cast<uint8_t*>(pdbGetTdbModelAddress(
                    reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(tag[i].ptr)))),
                true);
    }
}
inline void pdbOffLightReal(uint32_t datPtr) {
    const void* dat = reinterpret_cast<const void*>(static_cast<uintptr_t>(datPtr));
    const Db2Pair* tag = datGetTag(dat);
    for (int i = 1; i <= 3; ++i) {
        if (tag[i].size != 0)
            db2ModelLightFlag(
                const_cast<uint8_t*>(pdbGetTdbModelAddress(
                    reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(tag[i].ptr)))),
                false);
    }
}

// ── The L5 window state (WinSetDBBaseColorRGBF / WinSetSpecularS) ──────────
//
// The original writes the global _BaseColor (4 floats: R, G, B, A) /
// specular_s (1 float); the L5 window renderer reads them. The host keeps
// the same values in these inline globals; the getters serve the future L5
// consumers.

inline float s_dbBaseColor[4] = {0.0f, 0.0f, 0.0f, 0.0f};  // _BaseColor (RGBA)
inline float s_dbSpecularS = 0.0f;                          // specular_s

// WinSetDBBaseColorRGBF (0x196e38): _BaseColor = {r, g, b} (three plain
// stores; alpha untouched).
inline void winSetDBBaseColorRGBFReal(float r, float g, float b) {
    s_dbBaseColor[0] = r;
    s_dbBaseColor[1] = g;
    s_dbBaseColor[2] = b;
}
// WinSetDBBaseColorF (0x195c70): _BaseColor = {r, g, b, a} (four plain
// stores — the full RGBA setter used by RendMap).
inline void winSetDBBaseColorFReal(float r, float g, float b, float a) {
    s_dbBaseColor[0] = r;
    s_dbBaseColor[1] = g;
    s_dbBaseColor[2] = b;
    s_dbBaseColor[3] = a;
}
// WinSetSpecularS (0x196e5c): specular_s = s (one plain store).
inline void winSetSpecularSReal(float s) { s_dbSpecularS = s; }

// The getters (host-side L5 consumers / tests).
inline const float* dbBaseColor() { return s_dbBaseColor; }
inline float dbSpecularS() { return s_dbSpecularS; }

// ── The L5 ConvTextureUse16 byte (original global 0x735954) ────────────────
//
// The __rendobj ×0.25 colour-scale gate reads this through the
// train_seams.h convTextureUse16() seam. The original's writers (MenuEnd
// 0x1ef629 -> 1 on menu exit; the ALScreen* chain) are not yet ported; the
// host value is the image initial 0 until they land (they will call
// setConvTextureUse16 - a follow-up with the AL subagents).
inline uint8_t g_convTextureUse16Byte = 0;
inline void setConvTextureUse16(uint8_t v) { g_convTextureUse16Byte = v; }

// ── The host camera / screen adapters + the L4 bind ────────────────────────
//
// wgpGetCamera (the seam): the original reads the window's camera block
// (view @ +0x30, proj @ +0x70). The host has one main window (camHost().cam);
// all window-group tokens map to it. The process-static CameraMatrices is
// refreshed on each call (the game loop is single-threaded).
inline const CameraMatrices* wgpGetCameraHost(uint32_t) {
    static CameraMatrices cm{};
    const Camera& c = camHost().cam;
    for (int r = 0; r < 3; ++r)
        for (int cc = 0; cc < 4; ++cc)
            cm.view.m[r][cc] = c.view.m[r][cc];
    cm.proj = c.proj;
    return &cm;
}
// winScreenPtr (the seam): the original's *( *( *(H_WINGROUP+8) ) + 0x334 )
// chain - the main window's 32-bit screen token.
inline uint32_t winScreenPtrHost(uint32_t) {
    return camHost().mainWin.screen;
}

// Bind every L4 seam slot this header owns (idempotent; the host calls it
// during init). The s_gameStatusWord354 slot is bound in main.cpp (it needs
// the gamelogic layer); the rendPdbDirectWithAttr variant slots stay as
// documented no-ops until their L5 window functions are ported (the ALScreen*
// chain - the AL subagents' follow-up).
inline void bindL4Seams() {
    BindPdbCheckBound(&pdbCheckBoundReal);
    BindPdbOnTexture(&pdbOnTextureReal);
    BindPdbOffTexture(&pdbOffTextureReal);
    BindPdbOnLight(&pdbOnLightReal);
    BindPdbOffLight(&pdbOffLightReal);
    BindConvTextureUse16([]() { return g_convTextureUse16Byte != 0; });
    BindWinSetDBBaseColorRGBF(&winSetDBBaseColorRGBFReal);
    BindWinSetDBBaseAlphaF(&winSetDBBaseAlphaFReal);
    BindWinSetSpecularS(&winSetSpecularSReal);
    BindWgpGetCamera(&wgpGetCameraHost);
    BindWinScreenPtr(&winScreenPtrHost);
}

}  // namespace gfx
}  // namespace dgf
