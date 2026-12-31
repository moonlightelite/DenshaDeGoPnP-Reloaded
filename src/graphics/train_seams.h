// src/graphics/train_seams.h — the RUNTIME definitions of the L4 train-object
// seams declared in train_objcalc.h.
//
// train_objcalc.h DECLARES the four input seams (wgpGetCamera, pdbCheckBound,
// resolveObj, resolveSubArray). This header DEFINES them using C++17 `inline`
// variables as the bindable slots (a single instance shared across every
// translation unit, so a Bind* call in the host's TU reaches the inline
// objCalcCoord / calccoord callers in any TU). This is the "global state"
// pattern from scene.h, upgraded to `inline` variables so the binding is
// process-wide rather than per-TU.
//
// Include this header (NOT train_objcalc.h alone) in the translation unit that
// drives the L4 pipeline at runtime. The byte-exact unit test
// (tests/gfx_train_objcalc_test.cpp) provides its OWN seam definitions with
// fixed fixtures and does NOT include this header, so there is no symbol
// clash between the two.
//
// ── What is wired vs. what is still an explicit seam ────────────────────────
//   wgpGetCamera    — WIRED to a bindable camera slot. The host binds the real
//                     window-group camera (view @ cam+0x30, proj @ cam+0x70)
//                     once the window-group facility is ported. Until then the
//                     default is an identity camera (a fallback, NOT the real
//                     camera — binding is REQUIRED before the L4 layer renders).
//   pdbCheckBound   — EXPLICIT UNPORTED SEAM. The original PdbCheckBound
//                     (0x1a99c8) is a separate routine with its own
//                     dependencies (PdbGetBoundBallSize, PdbGetBoundBoxType,
//                     PdbGetBoundBoxAddress, Vu0mic_CheckBoundBox3,
//                     Vu0RotTransPersF, Vu0mic_CheckBoundBoxFloor_nz,
//                     Vu0mic_CheckBoundBox3_nz — see
//                     local/research/dumps/train_object_pipeline.md:193-197).
//                     It is NOT a point-in-frustum test, so this default must
//                     NOT be presented as equivalent to it. The unbound
//                     fallback returns 0 (a documented in-bounds result:
//                     objCalcCoord's `static_cast<int>(bound) > -1` gate
//                     passes, it renders the object, and returns 0). This is
//                     a visibility-optimization default, NOT the real cull;
//                     the host MUST bind the real PdbCheckBound port before
//                     the L4 cull is meaningful.
//   resolveObj      — WIRED to a bindable resolver. The host binds the
//                     original's 32-bit _objctl* -> host TrainObjCtl* map.
//   resolveSubArray — WIRED to a bindable resolver. The host binds the
//                     original's 32-bit sub-object-array* -> host uint32_t*
//                     map.
//
// All four Bind* accessors are idempotent and may be called from any thread
// before the L4 pipeline runs; the slots are plain function pointers (no
// locking — the host binds them once during init, before any frame).
//
// The __rendobj (0x201478) seams — the ten input seams declared in
// train_rendobj.h (the Pdb side-effect routines, the engine-state reads, the
// window-state functions, the Pdb-direct renderer) plus the object-pool
// slot-token registry. All are EXPLICIT UNPORTED SEAMS: the originals
// (PdbOnTexture 0x2049a8, PdbOffTexture 0x2049ec, PdbOnLight 0x204920,
// PdbOffLight 0x204964, WinSetDBBaseColorRGBF 0x196e38, WinSetSpecularS
// 0x196e5c, rendPdbDirectWithAttr 0x2056e4) and the L5 state (the
// ConvTextureUse16 byte at 0x735954, getGameStatus()+0x354, the ALScreen*
// chain) are not yet ported. The unbound fallbacks are documented per seam
// below; the host MUST bind them (Bind*) before the L4 layer renders.

#pragma once

#include "pdb_link.h"
#include "train_objcalc.h"
#include "train_rendobj.h"
#include "tdb_render.h"  // the PdbRend* family (the dispatcher's ported variants)

namespace dgf {
namespace gfx {

// ── Bindable slots (C++17 inline variables: one instance process-wide) ─────
// Each is a function-pointer slot the host overwrites via the Bind* accessors.
// A null slot means "unbound"; the seam then returns its documented fallback.
inline const CameraMatrices* (*s_wgpGetCamera)(uint32_t) = nullptr;
inline int (*s_pdbCheckBound)(uint32_t, const ALMatrix&, uint32_t) = nullptr;
inline TrainObjCtl* (*s_resolveObj)(uint32_t) = nullptr;
inline uint32_t* (*s_resolveSubArray)(uint32_t) = nullptr;

// The __rendobj (0x201478) seam slots (train_rendobj.h).
inline void (*s_pdbOnTexture)(uint32_t) = nullptr;
inline void (*s_pdbOffTexture)(uint32_t) = nullptr;
inline void (*s_pdbOnLight)(uint32_t) = nullptr;
inline void (*s_pdbOffLight)(uint32_t) = nullptr;
inline bool (*s_convTextureUse16)() = nullptr;
inline int (*s_gameStatusWord354)() = nullptr;
inline void (*s_winSetDBBaseColorRGBF)(float, float, float) = nullptr;
inline void (*s_winSetSpecularS)(float) = nullptr;
inline uint32_t (*s_winScreenPtr)(uint32_t) = nullptr;
// The rendPdbDirectWithAttr (0x2056e4) dispatcher seams. The original's
// PdbRend/PdbRendA (textured) read _SystemTime (0x6f0418) / _SysCount
// (0x6f05a8) from globals via TdbRendModelT; the ported pdbRend/pdbRendA take
// them as explicit args, so the host sets these slots each frame.
// s_resolveWinGroup maps the 32-bit H_WINGROUP token to a host WinGroup
// (nullable; a null result means unbound, and the dispatcher early-returns
// before any variant call). s_winSetDBBaseAlphaF is the WinSetDBBaseAlphaF
// (0x195c64) L5 seam (the unconditional first call). The 8 unported PdbRend*
// variant seams (L5 window-function dependent) are null = no-op; bind them to
// enable those paths (flare/specular/eTex). The dat/texDir args are the 32-bit
// DAT / texture-table addresses (const void* in the port).
inline const WinGroup* (*s_resolveWinGroup)(uint32_t) = nullptr;
inline void (*s_winSetDBBaseAlphaF)(float) = nullptr;
// 4-arg no-texture variants: (winGroup, world, dat, cullResult)
inline void (*s_pdbRend0Flare)(const WinGroup&, const ALMatrix&, const void*, int) = nullptr;
inline void (*s_pdbRend0Specular)(const WinGroup&, const ALMatrix&, const void*, int) = nullptr;
// 5-arg textured variants: (winGroup, world, dat, texDir, cullResult)
inline void (*s_pdbRendFlare)(const WinGroup&, const ALMatrix&, const void*, const void*, int) = nullptr;
inline void (*s_pdbRendETex)(const WinGroup&, const ALMatrix&, const void*, const void*, int) = nullptr;
inline void (*s_pdbRendETexA)(const WinGroup&, const ALMatrix&, const void*, const void*, int) = nullptr;
inline void (*s_pdbRendETexSpecular)(const WinGroup&, const ALMatrix&, const void*, const void*, int) = nullptr;
inline void (*s_pdbRendETexFlare)(const WinGroup&, const ALMatrix&, const void*, const void*, int) = nullptr;
// 7-arg eTex ST-offset variant: (winGroup, world, dat, texDir, uv0, uv1, cullResult)
inline void (*s_pdbRendETexSTOffset)(const WinGroup&, const ALMatrix&, const void*, const void*, float, float, int) = nullptr;

// The object pool backing the subObjPtr slot tokens (train_rendobj.h): the
// host TrainObjCtl array, its count, and the deterministic 32-bit pool base
// token (default 0; stands in for the original's runtime Xcalloc'd base).
inline TrainObjCtl* s_objPool = nullptr;
inline uint32_t s_objPoolCount = 0;
inline uint32_t s_objPoolBaseToken = 0;

// The fallback camera: identity view + identity projection. A placeholder so
// an unbound host still produces a finite (if wrong) camera rather than
// reading uninitialized memory.
inline const CameraMatrices kFallbackCamera = [] {
    CameraMatrices c{};
    sceVu0UnitMatrix(c.view);
    for (int r = 0; r < 4; ++r)
        for (int cc = 0; cc < 4; ++cc)
            c.proj.m[r][cc] = (r == cc) ? 1.0f : 0.0f;
    return c;
}();
inline const CameraMatrices& FallbackCamera() { return kFallbackCamera; }

// ── Bind accessors (the host calls these during init) ──────────────────────
inline void BindWgpGetCamera(const CameraMatrices* (*impl)(uint32_t)) {
    s_wgpGetCamera = impl;
}
inline void BindPdbCheckBound(int (*impl)(uint32_t, const ALMatrix&, uint32_t)) {
    s_pdbCheckBound = impl;
}
inline void BindResolveObj(TrainObjCtl* (*impl)(uint32_t)) {
    s_resolveObj = impl;
}
inline void BindResolveSubArray(uint32_t* (*impl)(uint32_t)) {
    s_resolveSubArray = impl;
}

inline void BindPdbOnTexture(void (*impl)(uint32_t)) { s_pdbOnTexture = impl; }
inline void BindPdbOffTexture(void (*impl)(uint32_t)) { s_pdbOffTexture = impl; }
inline void BindPdbOnLight(void (*impl)(uint32_t)) { s_pdbOnLight = impl; }
inline void BindPdbOffLight(void (*impl)(uint32_t)) { s_pdbOffLight = impl; }
inline void BindConvTextureUse16(bool (*impl)()) { s_convTextureUse16 = impl; }
inline void BindGameStatusWord354(int (*impl)()) { s_gameStatusWord354 = impl; }
inline void BindWinSetDBBaseColorRGBF(void (*impl)(float, float, float)) { s_winSetDBBaseColorRGBF = impl; }
inline void BindWinSetSpecularS(void (*impl)(float)) { s_winSetSpecularS = impl; }
inline void BindWinScreenPtr(uint32_t (*impl)(uint32_t)) { s_winScreenPtr = impl; }
inline void BindResolveWinGroup(const WinGroup* (*impl)(uint32_t)) { s_resolveWinGroup = impl; }
inline void BindWinSetDBBaseAlphaF(void (*impl)(float)) { s_winSetDBBaseAlphaF = impl; }
inline void BindPdbRend0Flare(void (*impl)(const WinGroup&, const ALMatrix&, const void*, int)) { s_pdbRend0Flare = impl; }
inline void BindPdbRend0Specular(void (*impl)(const WinGroup&, const ALMatrix&, const void*, int)) { s_pdbRend0Specular = impl; }
inline void BindPdbRendFlare(void (*impl)(const WinGroup&, const ALMatrix&, const void*, const void*, int)) { s_pdbRendFlare = impl; }
inline void BindPdbRendETex(void (*impl)(const WinGroup&, const ALMatrix&, const void*, const void*, int)) { s_pdbRendETex = impl; }
inline void BindPdbRendETexA(void (*impl)(const WinGroup&, const ALMatrix&, const void*, const void*, int)) { s_pdbRendETexA = impl; }
inline void BindPdbRendETexSpecular(void (*impl)(const WinGroup&, const ALMatrix&, const void*, const void*, int)) { s_pdbRendETexSpecular = impl; }
inline void BindPdbRendETexFlare(void (*impl)(const WinGroup&, const ALMatrix&, const void*, const void*, int)) { s_pdbRendETexFlare = impl; }
inline void BindPdbRendETexSTOffset(void (*impl)(const WinGroup&, const ALMatrix&, const void*, const void*, float, float, int)) { s_pdbRendETexSTOffset = impl; }
// Bind the object pool for the subObjPtr slot tokens. baseToken is the
// deterministic 32-bit pool base (default 0).
inline void bindObjPool(TrainObjCtl* base, uint32_t count, uint32_t baseToken) {
    s_objPool = base;
    s_objPoolCount = count;
    s_objPoolBaseToken = baseToken;
}

// Bind all eight special PdbRend variants (each directly locked:
// gfx_tdb_tex_test locks ETex 0x203c14, ETexA 0x204020 and ETexSTOffset
// 0x203358; gfx_pdb_variants_test locks the five packet-gated ones)
// exist — the tdbRendModelT/TXM queue is an architectural analogue, not
// byte-exact direct-ETex coverage.
inline void bindPdbRendVariants() {
    BindPdbRendETexSTOffset(&gfx::pdbRendETexSTOffset);
    BindPdbRendETexA(&gfx::pdbRendETexA);
    BindPdbRendETex(&gfx::pdbRendETex);
    BindPdbRend0Flare(&gfx::pdbRend0Flare);
    BindPdbRend0Specular(&gfx::pdbRend0Specular);
    BindPdbRendFlare(&gfx::pdbRendFlare);
    BindPdbRendETexSpecular(&gfx::pdbRendETexSpecular);
    BindPdbRendETexFlare(&gfx::pdbRendETexFlare);
}

// ── The seam definitions (the symbols train_objcalc.h declared) ────────────
// The L4 port calls these; they dispatch through the bound slot or fall back.
inline const CameraMatrices& wgpGetCamera(uint32_t hWinGroup) {
    return s_wgpGetCamera ? *s_wgpGetCamera(hWinGroup) : FallbackCamera();
}

inline int pdbCheckBound(uint32_t hWinGroup, const ALMatrix& worldMatrix,
                         uint32_t datPtr) {
    // EXPLICIT UNPORTED SEAM — see the header note. The unbound fallback
    // returns 0 (a documented in-bounds result: objCalcCoord's
    // `static_cast<int>(bound) > -1` gate passes, it renders the object, and
    // returns 0). This is a visibility-optimization default, NOT the real
    // PdbCheckBound (0x1a99c8); the host MUST bind the real port
    // (BindPdbCheckBound) before the L4 cull is meaningful.
    if (s_pdbCheckBound) return s_pdbCheckBound(hWinGroup, worldMatrix, datPtr);
    (void)hWinGroup; (void)worldMatrix; (void)datPtr;
    return 0;
}

inline TrainObjCtl* resolveObj(uint32_t handle) {
    return s_resolveObj ? s_resolveObj(handle) : nullptr;
}

inline uint32_t* resolveSubArray(uint32_t handle) {
    return s_resolveSubArray ? s_resolveSubArray(handle) : nullptr;
}

// ── The __rendobj (0x201478) seam definitions ─────────────────────────────
// EXPLICIT UNPORTED SEAMS — see the header note. The unbound fallbacks are
// the documented no-ops / deterministic defaults below.
inline void pdbOnTexture(uint32_t datPtr) {
    if (s_pdbOnTexture) { s_pdbOnTexture(datPtr); return; }
    (void)datPtr;
}
inline void pdbOffTexture(uint32_t datPtr) {
    if (s_pdbOffTexture) { s_pdbOffTexture(datPtr); return; }
    (void)datPtr;
}
inline void pdbOnLight(uint32_t datPtr) {
    if (s_pdbOnLight) { s_pdbOnLight(datPtr); return; }
    (void)datPtr;
}
inline void pdbOffLight(uint32_t datPtr) {
    if (s_pdbOffLight) { s_pdbOffLight(datPtr); return; }
    (void)datPtr;
}
inline bool convTextureUse16() {
    // Fallback 0: the ×0.25 colour scale (the bit-18 block) then always
    // applies. Bind the real ALTextureImp::ConvTextureUse16 byte.
    return s_convTextureUse16 ? s_convTextureUse16() : false;
}
inline int gameStatusWord354() {
    // Fallback 0: the getGameStatus()+0x354 word reads 0 (the ×0.25 scale
    // decision then rests on convTextureUse16 alone).
    return s_gameStatusWord354 ? s_gameStatusWord354() : 0;
}
inline void winSetDBBaseColorRGBF(float r, float g, float b) {
    if (s_winSetDBBaseColorRGBF) { s_winSetDBBaseColorRGBF(r, g, b); return; }
    (void)r; (void)g; (void)b;
}
inline void winSetSpecularS(float s) {
    if (s_winSetSpecularS) { s_winSetSpecularS(s); return; }
    (void)s;
}
inline uint32_t winScreenPtr(uint32_t hWinGroup) {
    // Fallback 0: a documented null screen token. Bind the real
    // *( *( *(H_WINGROUP+8) ) + 0x334 ) chain.
    if (s_winScreenPtr) return s_winScreenPtr(hWinGroup);
    (void)hWinGroup;
    return 0;
}
inline void winSetDBBaseAlphaF(float alpha) {
    // No effect when unbound (the host has no L5 base-alpha to set).
    if (s_winSetDBBaseAlphaF) s_winSetDBBaseAlphaF(alpha);
}
inline const WinGroup* resolveWinGroup(uint32_t hWinGroup) {
    if (!s_resolveWinGroup) return nullptr;
    return s_resolveWinGroup(hWinGroup);
}
// The rendPdbDirectWithAttr (0x2056e4) dispatcher — the REAL byte-exact port
// (replacing the former no-op seam). The unconditional first call is
// WinSetDBBaseAlphaF (0x195c64); then resolveWinGroup (a null result ->
// unbound -> no-op, before any variant call). Routing (decoded from the
// disassembly), on loadVariant (pdbCtl+0x2c) x flags bits {27,26,22,17,16} x
// (color3==128): the 4 common paths go to the ported PdbRend family — the
// 3rd arg is datPtr (the DAT pass-table, NOT pdbCtl, which is only the
// control object for loadVariant/texDir) — and the 8 special
// (flare/specular/eTex) paths go to the variant seams (no-op when unbound).
// The cullResult is the PdbRend family's sis/flag selector; the textured
// variants also take _SystemTime/_SysCount (s_systemTime/s_sysCount).
inline void rendPdbDirectWithAttr(uint32_t hWinGroup, uint32_t pdbCtl, uint32_t datPtr,
                                  const ALMatrix& world, float color3, float uv0,
                                  float uv1, uint32_t flags, int cullResult) {
    winSetDBBaseAlphaF(color3);
    const WinGroup* wg = resolveWinGroup(hWinGroup);
    if (wg == nullptr) return;  // unbound -> no-op (documented seam)
    // The pdbCtl argument is the registry token objLinkPdb stored into
    // objctl+0xd4 — resolve it (a raw low-32 address is not a valid host
    // pointer on this target).
    const PdbCtl* pdb = pdbFromToken(pdbCtl);
    if (pdb == nullptr) return;  // the unresolved token -> no-op (documented)
    const auto p32 = [](uint32_t v) -> const void* {
        return reinterpret_cast<const void*>(static_cast<uintptr_t>(v));
    };
    const bool is128 = (color3 == 128.0f);
    const uint32_t texDir = pdb->texDirPtr;
    const uint32_t bit27 = (flags >> 27) & 1u;
    const uint32_t bit26 = (flags >> 26) & 1u;
    const uint32_t bit22 = (flags >> 22) & 1u;
    const uint32_t bit17 = (flags >> 17) & 1u;
    const uint32_t bit16 = (flags >> 16) & 1u;
    if (pdb->loadVariant != 0) {
        // loadVariant != 0 (the loaded / extended-texture branch)
        if (bit22) {
            if (bit27) { if (s_pdbRendETexFlare) s_pdbRendETexFlare(*wg, world, p32(datPtr), p32(texDir), cullResult); }
            else if (bit26) { if (s_pdbRendETexA) s_pdbRendETexA(*wg, world, p32(datPtr), p32(texDir), cullResult); }
            else if (bit17) { if (s_pdbRendETexSpecular) s_pdbRendETexSpecular(*wg, world, p32(datPtr), p32(texDir), cullResult); }
            else if (bit16) { if (s_pdbRendETexSTOffset) s_pdbRendETexSTOffset(*wg, world, p32(datPtr), p32(texDir), uv0, uv1, cullResult); }
            else if (is128) { if (s_pdbRendETex) s_pdbRendETex(*wg, world, p32(datPtr), p32(texDir), cullResult); }
            else { if (s_pdbRendETexA) s_pdbRendETexA(*wg, world, p32(datPtr), p32(texDir), cullResult); }
        } else {
            if (bit27) { if (s_pdbRendFlare) s_pdbRendFlare(*wg, world, p32(datPtr), p32(texDir), cullResult); }
            else if (bit26) { pdbRendA(*wg, world, p32(datPtr), p32(texDir), cullResult, s_systemTime, s_sysCount); }
            else if (bit17) { if (s_pdbRend0Specular) s_pdbRend0Specular(*wg, world, p32(datPtr), cullResult); }
            else if (is128) { pdbRend(*wg, world, p32(datPtr), p32(texDir), cullResult, s_systemTime, s_sysCount); }
            else { pdbRendA(*wg, world, p32(datPtr), p32(texDir), cullResult, s_systemTime, s_sysCount); }
        }
    } else {
        // loadVariant == 0 (the common no-load branch)
        if (bit27) { if (s_pdbRend0Flare) s_pdbRend0Flare(*wg, world, p32(datPtr), cullResult); }
        else if (bit26) { pdbRend0A(*wg, world, p32(datPtr), cullResult); }
        else if (is128) { pdbRend0(*wg, world, p32(datPtr), cullResult); }
        else { pdbRend0A(*wg, world, p32(datPtr), cullResult); }
    }
}

// ── The object-pool slot-token registry (cmd.subObjPtr) ───────────────────
// token = baseToken + slot*0x130 + 0x118 — the original's 32-bit form
// (pool base + the slot-strided _objctl+0x118 offset).
inline uint32_t subObjToken(const TrainObjCtl* obj) {
    if (s_objPool == nullptr || obj == nullptr) return 0;
    const ptrdiff_t slot = static_cast<ptrdiff_t>(obj - s_objPool);
    if (slot < 0 || slot >= static_cast<ptrdiff_t>(s_objPoolCount)) return 0;
    return s_objPoolBaseToken + static_cast<uint32_t>(slot) * 0x130 + 0x118;
}
inline TrainObjCtl* objFromSubObjToken(uint32_t token) {
    if (s_objPool == nullptr) return nullptr;
    if (token < s_objPoolBaseToken + 0x118) return nullptr;
    const uint32_t off = token - s_objPoolBaseToken - 0x118;
    if (off % 0x130u != 0) return nullptr;
    const uint32_t slot = off / 0x130u;
    if (slot >= s_objPoolCount) return nullptr;
    return s_objPool + slot;
}

// ── __procobjectall (0x20174c) — the per-frame object-pool consumer ────────
// The original is a never-returning task entry: it loops forever, each pass
// doing exactly the work below then ttDelayTask(1) (a one-frame yield), and
// is registered at runtime (no static code/data reference to 0x20174c). The
// plan's rule (single-threaded deterministic execution, no thread-
// interleaving reproduction) means the port exposes the per-frame body only;
// the host frame loop calls it once per frame.
//
// Byte-exact port of the 0x20174c-0x2017ba body (43 ARM instructions,
// disassembly-verified):
//   objctl  = *(0x6e17c8), obj_end = *(0x6e17cc) — re-read at every frame
//   pass 1: for (p = objctl; p < obj_end; p += 0x130)
//              if (p->flags < 0 && (p->flags & 0x40000000) == 0) __rendobj(p)
//   pass 2: for (p = objctl; p < obj_end; p += 0x130)
//              if (p->flags < 0 && (p->flags & 0x40000000) == 0)
//                  p->+0xc4 = 0; p->+0xdc = 0xfffffffe
// The original reloads obj_end after every __rendobj call (r2 is
// call-clobbered and the pool can grow mid-pass); the port's bound pool is
// fixed for the frame, so one read per pass is behaviourally identical.
inline void procObjectAll() {
    TrainObjCtl* pool = s_objPool;
    if (pool == nullptr) return;
    const uint32_t count = s_objPoolCount;
    // Pass 1 — render the active (bit 31) non-hidden (bit 30 clear) objects.
    for (uint32_t i = 0; i < count; ++i) {
        TrainObjCtl& obj = pool[i];
        if (static_cast<int32_t>(obj.flags) < 0 &&
            (obj.flags & 0x40000000u) == 0) {
            rendObj(obj);
        }
    }
    // Pass 2 — reset the per-frame computed/bound words for the same set.
    for (uint32_t i = 0; i < count; ++i) {
        TrainObjCtl& obj = pool[i];
        if (static_cast<int32_t>(obj.flags) < 0 &&
            (obj.flags & 0x40000000u) == 0) {
            obj.computedFlag = 0;
            obj.bound = 0xfffffffeu;
        }
    }
}

}  // namespace gfx
}  // namespace dgf
