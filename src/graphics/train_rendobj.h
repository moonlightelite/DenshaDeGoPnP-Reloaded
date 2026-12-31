// src/graphics/train_rendobj.h — the byte-exact port of __rendobj (0x201478),
// the per-object L4 render-command producer.
//
// __rendobj(_objctl*) reads one 0x130-byte _objctl (train_objctl.h), runs the
// L4 matrix/cull unit (objCalcCoord, 0x200ff0), and — depending on the cull
// gate and the object's flag bits — applies the Pdb side effects (texture/light
// on/off with the colour ×0.25 scale), sets the window base colour + specular,
// and emits a 112-byte DALObjectCommand (object_cmd.h) via DALObjectAdd. In
// every non-cull case it also drives the Pdb-direct renderer
// (rendPdbDirectWithAttr, 0x2056e4).
//
// Source of truth: Ghidra program `dgf` — __rendobj @ 0x201478 (231
// instructions), disassembly + decompile cross-checked against the field map in
// object_cmd.h and the _objctl layout in train_objctl.h.
//
// ── Control flow (byte-exact) ──────────────────────────────────────────────
//   cull = objCalcCoord(obj)
//   if (cull < 0) || (obj.flags bit 29 set):            // CULL GATE
//       if (obj.subHandle == 0) return;                  // no command at all
//       emit HIDE command: objectId=0, light=0, modeIndex=3, visible=0,
//                          texFlag=0, active=0, flag58=0, subObjPtr=token(&obj)
//       (consumer DALObjectExecCommand routes active=0, objectId=0, visible=0
//        to ShowHide(0) — a HIDE, not a remove/destroy; active is never 1 here)
//       return                                           // (no rendPdb call)
//   if (bit 21) { pdbOnTexture(dat);  clear bit 21 }     // 0x200000
//   if (bit 20) { pdbOffTexture(dat); clear bit 20 }     // 0x100000
//   if (bit 19) { pdbOnLight(dat);    clear bit 19 }     // 0x80000
//   if (bit 18) { pdbOffLight(dat);                                    // 0x40000
//                 if (!convTextureUse16() || gameStatusWord354() == 1)
//                     obj.color[0..2] *= 0.25 (written back) }  // NO flag clear
//   // bits 21/20/19 clears are written back to obj.flags; bit 18 is NOT.
//   c0..c2 = obj.color[0..2] (post ×0.25);  c3 = obj.color[3]
//   if ((flag & 0x8020000) == 0)  winSetDBBaseColorRGBF(c0, c1, c2)
//   else                         winSetDBBaseColorRGBF(c0*(c3/128), c1*(c3/128), c2*(c3/128))
//   if (flag bit 17) winSetSpecularS(obj.uvOffset[0])
//   if (obj.subHandle == 0 && obj.objectId == 0) { rendPdbDirectWithAttr(...); return; }
//   emit RENDER command (the full 112-byte build — object_cmd.h field map)
//   rendPdbDirectWithAttr(...)   // in EVERY non-cull case
//
// ── The subObjPtr / screenPtr 32-bit token design ──────────────────────────
// The original's cmd.subObjPtr is `_objctl + 0x118` — a live 32-bit ARM pointer
// into the object pool (Xcalloc'd at runtime, so its base is not a fixed binary
// constant). On a 64-bit host a direct reinterpret_cast of &obj.subHandle would
// truncate/invalidate the pointer, so the producer emits a DETERMINISTIC SLOT
// TOKEN instead:
//     token = poolBaseToken + slotIndex * 0x130 + 0x118
// where poolBaseToken is a bindable constant (default 0) and slotIndex is the
// object's index in the host pool. The executor (DALObjectExecCommand, ported
// later) resolves the token back to a host TrainObjCtl* via objFromSubObjToken.
// This preserves the original's 32-bit representation (a pool base + a
// slot-strided +0x118 offset) so the command stream stays comparable to an
// original trace. screenPtr (a 32-bit window-state pointer) is a plain
// bindable seam (winScreenPtr) for the same reason.

#pragma once

#include "object_cmd.h"
#include "train_objcalc.h"   // brings in math.h + train_objctl.h + objCalcCoord

namespace dgf {
namespace gfx {

// ── Seams (declared here; defined in train_seams.h) ────────────────────────
// Each is an unported original routine (address noted) or an L5 engine-state
// read. The host binds the real ports; until then each has a documented
// fallback (see train_seams.h).

// PdbOnTexture (0x2049a8) — the flag bit 21 side effect. arg = the object's
// DAT_HEAD* (the +0xd8 slot, passed by value).
void pdbOnTexture(uint32_t datPtr);
// PdbOffTexture (0x2049ec) — the flag bit 20 side effect.
void pdbOffTexture(uint32_t datPtr);
// PdbOnLight (0x204920) — the flag bit 19 side effect.
void pdbOnLight(uint32_t datPtr);
// PdbOffLight (0x204964) — the flag bit 18 side effect.
void pdbOffLight(uint32_t datPtr);

// ALTextureImp::ConvTextureUse16 — a global byte (the 0x735954 slot). The ×0.25
// colour scale is SKIPPED only when this is nonzero AND the game-status word at
// +0x354 is not 1.
bool convTextureUse16();
// getGameStatus() + 0x354 — the game-status word the ×0.25 scale checks.
int gameStatusWord354();

// WinSetDBBaseColorRGBF (0x196e38) — set the current window's base colour
// (3 floats). A global window function (no H_WINGROUP arg).
void winSetDBBaseColorRGBF(float r, float g, float b);
// WinSetSpecularS (0x196e5c) — set the current window's specular (1 float).
void winSetSpecularS(float s);

// The destination ALScreen* chain: *( *( *(H_WINGROUP + 8) ) + 0x334 ). L5
// window state; returned as a 32-bit token.
uint32_t winScreenPtr(uint32_t hWinGroup);

// rendPdbDirectWithAttr (0x2056e4) — the Pdb-direct renderer. 9 args in the
// original register/stack order:
//   (H_WINGROUP, _pdbctl*, DAT*, ALMatrix* world, color3, uv0, uv1, flags, cull)
void rendPdbDirectWithAttr(uint32_t hWinGroup, uint32_t pdbCtl, uint32_t datPtr,
                           const ALMatrix& world, float color3, float uv0, float uv1,
                           uint32_t flags, int cullResult);

// ── The object-pool slot-token registry (cmd.subObjPtr) ────────────────────
// The host binds the pool (base pointer + count) before the L4 producer runs.
// baseToken is the deterministic 32-bit pool base (default 0); it stands in
// for the original's runtime Xcalloc'd base.
void bindObjPool(TrainObjCtl* base, uint32_t count, uint32_t baseToken);
// The subObjPtr token for a pool object: baseToken + slot*0x130 + 0x118.
// Returns 0 if the pool is unbound or obj is outside it (a documented
// no-sub-object result).
uint32_t subObjToken(const TrainObjCtl* obj);
// The inverse (for the executor): token -> host TrainObjCtl* (nullptr if the
// pool is unbound or the token is out of range / misaligned).
TrainObjCtl* objFromSubObjToken(uint32_t token);

// ── __procobjectall (0x20174c) — the per-frame object-pool consumer ────────
// Drives rendObj over every active, non-hidden pool object, then resets the
// per-frame computed/bound words (defined in train_seams.h, where the pool
// slots live). The original is a never-returning task entry (it loops
// forever, ttDelayTask(1) per iteration, registered at runtime with no
// static reference); the port exposes the per-frame body only and the host
// frame loop calls it once per frame.
void procObjectAll();

// ── __rendobj (0x201478) — the per-object render-command producer ──────────
inline void rendObj(TrainObjCtl& obj) {
    // 1. The L4 matrix/cull unit (0x200ff0).
    const int cull = static_cast<int>(objCalcCoord(obj));
    uint32_t flag = obj.flags;
    // 2. Cull gate: cull < 0 OR flags bit 29 (0x20000000).
    if (cull < 0 || (flag & 0x20000000u) != 0) {
        if (obj.subHandle == 0) return;  // no command, no rendPdb.
        DALObjectCommand cmd{};
        cmd.subObjPtr = subObjToken(&obj);
        cmd.objectId = 0;
        cmd.light = 0.0f;
        cmd.modeIndex = 3;
        cmd.visible = 0;
        cmd.texFlag = 0;
        cmd.active = 0;
        cmd.flag58 = 0;
        DALObjectAdd(cmd);
        return;
    }
    // 3. The Pdb side-effect bits — tested/applied in the order 21, 20, 19, 18.
    //    The first three clear their bit (written back to obj.flags); bit 18
    //    does NOT (so it still participates in the 0x8030000 / 0x30000 gates).
    if (flag & 0x200000u) { pdbOnTexture(obj.datPtr); flag &= ~0x200000u; obj.flags = flag; }
    if (flag & 0x100000u) { pdbOffTexture(obj.datPtr); flag &= ~0x100000u; obj.flags = flag; }
    if (flag & 0x80000u)  { pdbOnLight(obj.datPtr);   flag &= ~0x80000u;  obj.flags = flag; }
    if (flag & 0x40000u) {
        pdbOffLight(obj.datPtr);
        // ×0.25 the RGB (NOT the 4th component) when ConvTextureUse16 == 0 OR
        // the game-status word +0x354 == 1. Written back to the object.
        if (!convTextureUse16() || gameStatusWord354() == 1) {
            obj.color[0] *= 0.25f;
            obj.color[1] *= 0.25f;
            obj.color[2] *= 0.25f;
        }
    }
    // 4. Re-read the (possibly ×0.25) colour.
    const float c0 = obj.color[0];
    const float c1 = obj.color[1];
    const float c2 = obj.color[2];
    const float c3 = obj.color[3];
    const ALMatrix& world = *reinterpret_cast<const ALMatrix*>(obj.worldMatrix);
    // 5. The window base colour (0x196e38). Specular gate: flag & 0x8020000.
    if ((flag & 0x8020000u) == 0) {
        winSetDBBaseColorRGBF(c0, c1, c2);
    } else {
        const float spec = c3 * 0.0078125f;  // c3 * 1/128
        winSetDBBaseColorRGBF(spec * c0, spec * c1, spec * c2);
    }
    // 6. The window specular (0x196e5c), gated on flag bit 17 (0x20000).
    if (flag & 0x20000u) winSetSpecularS(obj.uvOffset[0]);
    // 7. The objectId/subHandle branch.
    const uint32_t objectId = obj.objectId;
    if (obj.subHandle == 0 && objectId == 0) {
        // No command; still drive the Pdb-direct renderer.
        rendPdbDirectWithAttr(obj.hWinGroup, obj.modelPtr, obj.datPtr, world,
                              c3, obj.uvOffset[0], obj.uvOffset[1], obj.flags, cull);
        return;
    }
    // 8. The render command (the full 112-byte build — object_cmd.h field map).
    DALObjectCommand cmd{};
    cmd.objectId = objectId;
    cmd.light = (objectId != 0) ? obj.light : 0.0f;
    cmd.modeIndex = (objectId != 0) ? obj.modeIndex : 3;
    cmd.subObjPtr = subObjToken(&obj);
    cmd.posX = obj.worldMatrix[3];   // +0x8c
    cmd.posY = obj.worldMatrix[7];   // +0x9c
    cmd.posZ = obj.worldMatrix[11];  // +0xac
    cmd.color0 = c0 * 0.0078125f;
    cmd.color1 = c1 * 0.0078125f;
    cmd.color2 = c2 * 0.0078125f;
    cmd.color3 = c3 * 0.0078125f;
    cmd.visible = 1;
    cmd.texFlag = 1;
    cmd.active = 0;
    // The 0x8030000 flag: useScale / drawPrio / flag50.
    const bool unitScale = (flag & 0x8030000u) == 0;
    cmd.useScale = unitScale ? 1 : 0;
    cmd.drawPrio = unitScale ? 0.0f : -1.0f;
    cmd.flag50 = unitScale ? 0 : 1;
    // Decompose the world matrix: the per-axis scale + the orientation quat.
    ALVector scale{};
    ALMatrix rot{};
    matrixDecompose(scale, rot, world);
    cmd.scaleX = scale.x;
    cmd.scaleY = scale.y;
    cmd.scaleZ = scale.z;
    // flag58: 1 iff the decomposed scale is NOT the identity (within 1e-4).
    cmd.flag58 = vectorIsEquals(scale, vectorOne(), 0.0001f) ? 0 : 1;
    ALQuat q{};
    quatAssign(q, rot);
    cmd.quatX = q.x;
    cmd.quatY = q.y;
    cmd.quatZ = q.z;
    cmd.quatW = q.w;
    // The destination screen (L5 window state, a 32-bit token).
    cmd.screenPtr = winScreenPtr(obj.hWinGroup);
    // The UV offset, set only when flag & 0x30000 (else the zero default).
    if (flag & 0x30000u) {
        cmd.uvOffsetX = obj.uvOffset[0];
        cmd.uvOffsetY = obj.uvOffset[1];
    }
    DALObjectAdd(cmd);
    // 9. The Pdb-direct renderer (every non-cull case), original arg order:
    //    (hWinGroup, modelPtr, datPtr, world, color3, uv0, uv1, flags, cull).
    rendPdbDirectWithAttr(obj.hWinGroup, obj.modelPtr, obj.datPtr, world,
                          c3, obj.uvOffset[0], obj.uvOffset[1], obj.flags, cull);
}

}  // namespace gfx
}  // namespace dgf
