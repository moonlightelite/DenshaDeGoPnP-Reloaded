// src/graphics/rendobj.h — the byte-exact port of __rendobj (0x201478),
// the per-object L4 render-command producer, as a self-contained seam
// module (the map_cancel.h pattern: bindable function-pointer seams +
// bindable global-data slot pointers, every seam null-guarded).
//
// __rendobj(_objctl*) reads one 0x130-byte _objctl (train_objctl.h), runs
// the L4 matrix/cull unit (objCalcCoord, 0x200ff0), and — depending on the
// cull gate and the object's flag bits — applies the Pdb side effects
// (texture/light on/off, and the ×0.25 colour scale in the PdbOffLight
// branch), sets the window base colour + specular, and emits a 112-byte
// DALObjectCommand (object_cmd.h) via DALObjectAdd. In every non-cull case
// it also drives the Pdb-direct renderer (rendPdbDirectWithAttr, 0x2056e4).
//
// Source of truth: Ghidra program `dgf` — __rendobj @ 0x201478 (231
// instructions, body to 0x201742; literal pool from 0x201744). The RAW
// DISASSEMBLY (GROUND TRUTH) was verified instruction-by-instruction
// against the decompiler; where they disagree, the disassembly wins.
// Float constants, from the pool / inline immediates: 1/128f = 0x3C000000
// (pool word at 0x201744, read by the vldr's at 0x2014cc / 0x20163c),
// 0.25f = 0x3E800000 (the inline `vmov.f32 s15, 0x3e800000` at 0x2016da),
// 0.0001f (the IsEquals epsilon, pool read at 0x201572).
//
// ── Decompiler traps found in this port (disasm is ground truth) ──────────
//  1. The colour-mode gate constant: the decompiler renders `0x8030000` —
//     a typo. The disasm is `movs r1,#0; movt r1,#0x803` (0x201592/96) =
//     0x80300000. Likewise the base-colour gate is `movs r2,#0; movt
//     r2,#0x802` (0x2014b8/ba) = 0x80200000, not the decompiler's
//     0x8020000. The 0x30000 uv-pair `tst` (0x2015c4) is as rendered.
//  2. The Pdb* bit cascade is a one-pass sequential chain (21 → 20 → 19 →
//     18), NOT a loop: each bit is tested once from the ORIGINAL attr word
//     (r3, loaded once at 0x20148c); when set, the branch calls its Pdb
//     seam, bics that bit out of a FRESH [obj+0] read, stores it back, and
//     jumps to re-test the next lower bit. The bics are at 0x20172c
//     (0x200000), 0x201718 (0x100000), 0x201704 (0x80000). The PdbOffLight
//     branch (bit 18, 0x2016ba-0x2016f8) has NO bic — bit 18 (0x40000) is
//     never cleared in [obj+0], so it still participates in the 0x80200000
//     base-colour gate and in the rendPdb attr word.
//  3. The [obj+0xe8..0xf0] ×0.25 write-back (PdbOffLight branch only):
//     `ldr r3,[0x735954]; cbnz r3, 0x201734` — when ConvTextureUse16 == 0
//     the code falls THROUGH into the ×0.25 block at 0x2016ce; when != 0
//     it calls getGameStatus and `beq 0x2016ce` when [status+0x354] == 1.
//     So the ×0.25 applies when (ConvTextureUse16 == 0) OR
//     ([status+0x354] == 1); it is SKIPPED only when (ConvTextureUse16 != 0
//     AND [status+0x354] != 1). (The decompiler's
//     `if ((CTU16 != 0) && (status != 1)) goto plain;` encodes exactly
//     this; the cbnz/beq pair is unambiguous.)
//  4. rendPdbDirectWithAttr takes 9 args: r0-r3 + s0-s2 + two stack words
//     (`stm sp, {r4,r6}` at 0x2015f4) — the last two are the RE-READ attr
//     ([obj+0], 0x2015f2) and the objCalcCoord result (r6).
//  5. The full DALObjectCommand is built in place on the producer's stack
//     (base sp+0x48; the 0x70-byte field map is object_cmd.h). The
//     Decompose OUT vector IS the command's scale field (sp+0x5c =
//     cmd+0x14); the IsEquals compares that field against ALVector::One
//     (0x7335f8); the Assign writes the command's quat field (sp+0x6c =
//     cmd+0x24). The words the original never writes (+0x10, +0x20, the
//     +0x59..0x5b gaps) hold stack garbage there — deterministically zero
//     here (the port zero-inits the command).
//
// ── Control flow (byte-exact) ──────────────────────────────────────────────
//   coord = objCalcCoord(obj)                                    // 0x201482
//   attr0 = [obj+0]                                              // 0x20148c
//   if (coord < 0) || (attr0 & 0x20000000):                      // 0x201488/90
//       if ([obj+0x118] == 0) return;                            // 0x201604-0a
//       emit MINIMAL command: +0x00=0, +0x34=&obj[0x118], +0x54=0,
//              +0x56=0, +0x57=0, +0x58=0, +0x60=0, +0x6c=3       // 0x20160c-2e
//       DALObjectAdd; return                                     // 0x201630
//   if (attr0 & 0x200000) { PdbOnTexture([0xd8]);  [0] &= ~0x200000 }  // 0x201722
//   if (attr0 & 0x100000) { PdbOffTexture([0xd8]); [0] &= ~0x100000 }  // 0x20170e
//   if (attr0 & 0x80000)  { PdbOnLight([0xd8]);    [0] &= ~0x80000  }  // 0x2016fa
//   if (attr0 & 0x40000) {                                                 // 0x2016ba
//       PdbOffLight([0xd8]);                                 // (NO bit clear)
//       if (ConvTextureUse16 == 0 || getGameStatus()[0x354] == 1)
//           [0xe8..0xf0] *= 0.25f (read, multiply, write back)  // 0x2016ce
//   }
//   flag = [obj+0] (re-read)                                    // 0x2014ca/0x201658
//   if ((flag & 0x80200000) == 0)
//       WinSetDBBaseColorRGBF([0xe8],[0xec],[0xf0])             // 0x2014c6
//   else {  s = [0xf4] * 1/128f;                                  // 0x20163c-44
//           WinSetDBBaseColorRGBF(s*[0xe8], s*[0xec], s*[0xf0]) } // 0x201648-54
//   if (flag & 0x20000) WinSetSpecularS([0x110])                 // 0x201680-84
//   if ([0x118] == 0 && [0x11c] == 0) → rendPdb only             // 0x201696-a0
//   else emit FULL command (object_cmd.h map; seam order below)  // 0x20151e-d6
//   rendPdbDirectWithAttr([0x4],[0xd4],[0xd8],obj+0x80,[0xf4],
//                         [0x110],[0x114],[obj+0] re-read,coord) // 0x2015da-f8
//
// ── The full command's seam-call order (the disasm order) ─────────────────
//   subObjSlot(&obj)  [0x201522/0x201546]
//   → matrixDecompose(&cmd.scale, tmpQuat, obj+0x80)  [0x201558]
//   → (pos stores from obj+0x8c/+0x9c/+0xac)  [0x201576-7c]
//   → vectorIsEquals(&cmd.scale, ALVector::One, 0.0001f); flag58 = !result
//     [0x20157e-84]
//   → quatAssign(&cmd.quat, tmpQuat)  [0x20158c]
//   → winScreenPtr([obj+4])  [0x201590-aa; the original's inlined
//     *( *( *(H_WINGROUP+8) ) + 0x334 ) chain]
//   → dalObjectAdd(&cmd)  [0x2015d6]
//
// ── Seams (the map_cancel.h convention) ────────────────────────────────────
//  * Sub-calls: bindable function pointers (the 13 distinct bl targets).
//    Unbound: the call is skipped; the documented default applies.
//  * The two inlined 32-bit ADDRESS results the original stores into the
//    command (the &obj[0x118] sub-object address, cmd+0x34; and the
//    *( *( *(wg+8) ) + 0x334 ) screen pointer, cmd+0x48) are 32-bit
//    addresses that a 64-bit host cannot represent — they are bindable
//    token seams (the pdb_link.h token-0 = null convention); unbound → 0.
//  * Process-global DATA: bindable slot pointers (the ConvTextureUse16
//    byte @ 0x735954; the ALVector::One 3-float @ 0x7335f8).
//
// UNBOUND in the host (not a live renderer yet): the stub forwarder in
// native_ports.h is replaced by a call to impl__rendobj at integration,
// binding the real ports. Until then the byte-exact test
// (tests/rendobj_test.cpp) is the only consumer; it binds a recording
// fixture for every seam. FLAG FOR MAIN (do not act from this file): the
// separate live port train_rendobj.h (rendObj — a DIFFERENT function at
// 0xb16249) uses the gate constants 0x8020000 / 0x8030000, versus the
// 0x80200000 / 0x80300000 this function's disasm (0x2014b8-ba /
// 0x201592-96) shows. Verify against 0xb16249's own disasm; the values
// above are correct for THIS function regardless.

#pragma once

#include <cstdint>

#include "object_cmd.h"      // gfx::DALObjectCommand (the 0x70-byte command)
#include "train_objctl.h"    // gfx::TrainObjCtl (the 0x130-byte _objctl)

namespace dgf {

namespace rendobj_detail {

// ── Function seams (the 13 distinct bl targets of __rendobj) ───────────────
// objCalcCoord @ 0x200ff0 — the L4 matrix/cull unit. Returns a signed int:
// < 0 = culled (the early-out gate); the result is also rendPdb's 9th arg.
// Unbound: 0 (a documented in-bounds result, matching the train_seams.h
// fallback).
using ObjCalcCoordFn = int32_t (*)(gfx::TrainObjCtl& obj);
inline ObjCalcCoordFn s_objCalcCoord = nullptr;  // 0x200ff0
inline void bindObjCalcCoord(ObjCalcCoordFn f) { s_objCalcCoord = f; }

// PdbOnTexture @ 0x2049a8 — the bit-21 (0x200000) side effect.
// arg = [obj+0xd8] (the DAT word, by value; a 32-bit pointer in the original).
using PdbOnTextureFn = void (*)(uint32_t datPtr);
inline PdbOnTextureFn s_pdbOnTexture = nullptr;  // 0x2049a8
inline void bindPdbOnTexture(PdbOnTextureFn f) { s_pdbOnTexture = f; }

// PdbOffTexture @ 0x2049ec — the bit-20 (0x100000) side effect.
using PdbOffTextureFn = void (*)(uint32_t datPtr);
inline PdbOffTextureFn s_pdbOffTexture = nullptr;  // 0x2049ec
inline void bindPdbOffTexture(PdbOffTextureFn f) { s_pdbOffTexture = f; }

// PdbOnLight @ 0x204920 — the bit-19 (0x80000) side effect.
using PdbOnLightFn = void (*)(uint32_t datPtr);
inline PdbOnLightFn s_pdbOnLight = nullptr;  // 0x204920
inline void bindPdbOnLight(PdbOnLightFn f) { s_pdbOnLight = f; }

// PdbOffLight @ 0x204964 — the bit-18 (0x40000) side effect (no bit clear).
using PdbOffLightFn = void (*)(uint32_t datPtr);
inline PdbOffLightFn s_pdbOffLight = nullptr;  // 0x204964
inline void bindPdbOffLight(PdbOffLightFn f) { s_pdbOffLight = f; }

// getGameStatus @ 0x1c3d50 — returns the game-status block; __rendobj reads
// the word at +0x354 of it (inlined here, as in the original). Called only
// when ConvTextureUse16 != 0 (0x201734). Unbound: the word reads 0.
using GetGameStatusFn = void* (*)();
inline GetGameStatusFn s_getGameStatus = nullptr;  // 0x1c3d50
inline void bindGetGameStatus(GetGameStatusFn f) { s_getGameStatus = f; }

// WinSetDBBaseColorRGBF @ 0x196e38 — two call sites: the plain
// ([0xe8],[0xec],[0xf0]) and the ×([0xf4]·1/128)-scaled variant.
using WinSetDBBaseColorRGBFFn = void (*)(float r, float g, float b);
inline WinSetDBBaseColorRGBFFn s_winSetDBBaseColorRGBF = nullptr;  // 0x196e38
inline void bindWinSetDBBaseColorRGBF(WinSetDBBaseColorRGBFFn f) {
    s_winSetDBBaseColorRGBF = f;
}

// WinSetSpecularS @ 0x196e5c — when flag bit 17 (0x20000) is set; arg =
// [obj+0x110].
using WinSetSpecularSFn = void (*)(float s);
inline WinSetSpecularSFn s_winSetSpecularS = nullptr;  // 0x196e5c
inline void bindWinSetSpecularS(WinSetSpecularSFn f) { s_winSetSpecularS = f; }

// ALMatrixImp::Decompose @ 0x288c74 — (scale-out 3f, quat-out 4f, matrix).
// The original's scale out IS the command's scale field (sp+0x5c = cmd+0x14);
// the quat out is a stack temp (sp+0x18) later Assign'd into cmd+0x24.
using MatrixDecomposeFn = void (*)(float* scale, float* quat, const float* matrix);
inline MatrixDecomposeFn s_matrixDecompose = nullptr;  // 0x288c74
inline void bindMatrixDecompose(MatrixDecomposeFn f) { s_matrixDecompose = f; }

// ALVectorImp::IsEquals @ 0x281cc8 — (a, b, eps) → 0/1. The original's call:
// (the command's scale field, ALVector::One @ 0x7335f8, 0.0001f).
using VectorIsEqualsFn = int32_t (*)(const float* a, const float* b, float eps);
inline VectorIsEqualsFn s_vectorIsEquals = nullptr;  // 0x281cc8
inline void bindVectorIsEquals(VectorIsEqualsFn f) { s_vectorIsEquals = f; }

// ALQuatImp::Assign @ 0x29704c — (dst, src). The original's call: (the
// command's quat field, the Decompose quat temp).
using QuatAssignFn = void (*)(float* dst, const float* src);
inline QuatAssignFn s_quatAssign = nullptr;  // 0x29704c
inline void bindQuatAssign(QuatAssignFn f) { s_quatAssign = f; }

// DALObjectAdd @ 0x19b0b8 — two call sites (the minimal early-out command,
// the full command). The original passes sp+0x48 = &cmd by pointer.
using DalObjectAddFn = void (*)(const gfx::DALObjectCommand* cmd);
inline DalObjectAddFn s_dalObjectAdd = nullptr;  // 0x19b0b8
inline void bindDalObjectAdd(DalObjectAddFn f) { s_dalObjectAdd = f; }

// rendPdbDirectWithAttr @ 0x2056e4 — the final call, 9 args in the original
// register/stack order (r0-r3, s0-s2, [sp+0], [sp+4]):
using RendPdbDirectWithAttrFn = void (*)(
    uint32_t hWinGroup,   // r0   [obj+4]
    uint32_t modelPtr,    // r1   [obj+0xd4]
    uint32_t datPtr,      // r2   [obj+0xd8]
    const float* world,   // r3   obj+0x80 (the world matrix)
    float color3,         // s0   [obj+0xf4]
    float uv0,            // s1   [obj+0x110]
    float uv1,            // s2   [obj+0x114]
    uint32_t attr,        // [sp+0]   [obj+0], re-read at the call site
    int32_t coord);       // [sp+4]   the objCalcCoord result
inline RendPdbDirectWithAttrFn s_rendPdbDirectWithAttr = nullptr;  // 0x2056e4
inline void bindRendPdbDirectWithAttr(RendPdbDirectWithAttrFn f) {
    s_rendPdbDirectWithAttr = f;
}

// ── Host-pointer-promotion seams (the 32-bit → 64-bit pointer-width change) ─
// The original's inlined *( *( *(H_WINGROUP+8) ) + 0x334 ) screen chain
// (0x201590-0x2015a2; the result stored at cmd+0x48) and the &obj[0x118]
// sub-object address (0x201522 / 0x201612; stored at cmd+0x34) are 32-bit
// addresses. On a 64-bit host they become deterministic tokens (the
// pdb_link.h token-0 = null convention). Unbound → 0.
using WinScreenPtrFn = uint32_t (*)(uint32_t hWinGroup);
inline WinScreenPtrFn s_winScreenPtr = nullptr;  // *( *( *(wg+8) ) + 0x334 )
inline void bindWinScreenPtr(WinScreenPtrFn f) { s_winScreenPtr = f; }

using SubObjSlotFn = uint32_t (*)(const gfx::TrainObjCtl& obj);
inline SubObjSlotFn s_subObjSlot = nullptr;  // &obj[0x118]
inline void bindSubObjSlot(SubObjSlotFn f) { s_subObjSlot = f; }

// ── Global-data seams (bindable slot pointers; 32-bit addresses in comments) ─
// ConvTextureUse16 @ 0x735954 — the ALTextureImp global byte the PdbOffLight
// branch reads (0x2016c2-ca). Unbound: reads 0 (→ the ×0.25 applies).
inline uint8_t* p_convTextureUse16 = nullptr;  // 0x735954
// ALVector::One @ 0x7335f8 — the 3-float identity vector the IsEquals call
// compares against (0x201560/0x20156e). Unbound: nullptr is passed.
inline float* p_alVectorOne = nullptr;  // 0x7335f8

}  // namespace rendobj_detail

// ── __rendobj (0x201478) — the byte-exact port ─────────────────────────────
// Original: void __rendobj(_objctl*). Reads/writes only the one object (via
// the TrainObjCtl verified layout) and the process-globals above; the host
// forwarder calls impl__rendobj(obj) as-is.
inline void impl__rendobj(gfx::TrainObjCtl& obj) {
    namespace ro = rendobj_detail;

    // 0x201482-86: r6 = objCalcCoord(obj).
    const int32_t coord = ro::s_objCalcCoord ? ro::s_objCalcCoord(obj) : 0;

    // 0x20148c: attr0 = [obj+0]. The original keeps this word in r3 through
    // the whole cascade — every per-stage BIT TEST uses it (the register
    // value), while each store-back reads [obj+0] FRESH, bics, and stores.
    const uint32_t attr0 = obj.flags;

    // 0x201488/0x201490: the cull gate — coord < 0 OR attr bit 29.
    if (coord < 0 || (attr0 & 0x20000000u) != 0) {
        // 0x201604-0a: [obj+0x118] == 0 → return (no command at all).
        if (obj.subHandle == 0) return;
        // 0x20160c-2e: the minimal DALObjectCommand.
        gfx::DALObjectCommand cmd{};
        cmd.subObjPtr = ro::s_subObjSlot ? ro::s_subObjSlot(obj) : 0;  // 0x201612+18
        cmd.objectId = 0;   // 0x20161c  (+0x00)
        cmd.light = 0.0f;   // 0x20161a  (+0x60)
        cmd.texFlag = 0;    // 0x20161e  (+0x56)
        cmd.active = 0;     // 0x201622  (+0x57)
        cmd.flag58 = 0;     // 0x201626  (+0x58)
        cmd.visible = 0;    // 0x20162a  (+0x54)
        cmd.modeIndex = 3;  // 0x20162e  (+0x6c)
        if (ro::s_dalObjectAdd) ro::s_dalObjectAdd(&cmd);  // 0x201630
        return;
    }

    // ── The Pdb bit cascade (21 → 20 → 19 → 18; one-pass, not a loop) ─────
    if (attr0 & 0x200000u) {  // 0x201494/96
        if (ro::s_pdbOnTexture) ro::s_pdbOnTexture(obj.datPtr);  // 0x201722/26
        obj.flags = obj.flags & ~0x200000u;  // 0x20172a-30 (fresh read, bic, store)
    }
    if (attr0 & 0x100000u) {  // 0x20149a/9c
        if (ro::s_pdbOffTexture) ro::s_pdbOffTexture(obj.datPtr);  // 0x20170e/12
        obj.flags = obj.flags & ~0x100000u;  // 0x201716-1e
    }
    if (attr0 & 0x80000u) {  // 0x2014a0/a2
        if (ro::s_pdbOnLight) ro::s_pdbOnLight(obj.datPtr);  // 0x2016fa/fe
        obj.flags = obj.flags & ~0x80000u;  // 0x201702-0a
    }
    if (attr0 & 0x40000u) {  // 0x2014a6/a8
        if (ro::s_pdbOffLight) ro::s_pdbOffLight(obj.datPtr);  // 0x2016ba/be
        // (NO bic — bit 18 is never cleared in [obj+0].)
        // 0x2016c2-ca: r3 = ConvTextureUse16; 0x2016cc: cbnz r3 → status check.
        const uint8_t ctu = ro::p_convTextureUse16 ? *ro::p_convTextureUse16 : 0;
        bool mulQuarter = (ctu == 0);  // fall through at 0x2016cc → the ×0.25 block
        if (ctu != 0) {
            // 0x201734-3e: getGameStatus; beq 0x2016ce when [status+0x354] == 1.
            void* gs = ro::s_getGameStatus ? ro::s_getGameStatus() : nullptr;
            const int32_t st = gs ? reinterpret_cast<int32_t*>(gs)[0x354 / 4] : 0;
            mulQuarter = (st == 1);
        }
        if (mulQuarter) {  // 0x2016ce-f4: the ×0.25 write-back (RGB only)
            obj.color[0] *= 0.25f;  // [0xe8] = [0xe8] * 0.25f
            obj.color[1] *= 0.25f;  // [0xec]
            obj.color[2] *= 0.25f;  // [0xf0]
        }
    }

    // 0x2014ca/0x201658: flag = [obj+0] re-read (post-cascade).
    const uint32_t flag = obj.flags;
    // 0x2014ac-b4: c0..c2 = [0xe8],[0xec],[0xf0] (post ×0.25).
    const float c0 = obj.color[0];
    const float c1 = obj.color[1];
    const float c2 = obj.color[2];
    const float c3 = obj.color[3];  // [0xf4]

    // 0x2014b8-c2: the base-colour gate ((flag & 0x80200000) == 0).
    if ((flag & 0x80200000u) == 0) {
        if (ro::s_winSetDBBaseColorRGBF) ro::s_winSetDBBaseColorRGBF(c0, c1, c2);  // 0x2014c6
    } else {
        const float sc = c3 * 0.0078125f;  // 0x20163c-44: s15 = [0xf4] * 1/128f
        if (ro::s_winSetDBBaseColorRGBF)
            ro::s_winSetDBBaseColorRGBF(sc * c0, sc * c1, sc * c2);  // 0x201648-54
    }

    // 0x2014d8/f2 (scaled-path twin 0x201666/0x201680): flag bit 17 (0x20000).
    if ((flag & 0x20000u) != 0) {
        if (ro::s_winSetSpecularS) ro::s_winSetSpecularS(obj.uvOffset[0]);  // 0x201680-84
    }

    // 0x2014f6-fc / 0x201696-a0: [0x118] == 0 && [0x11c] == 0 → NO full
    // command (rendPdb only). Otherwise the full build.
    if (obj.subHandle != 0 || obj.objectId != 0) {
        // ── The full DALObjectCommand (0x20151e-d6; map: object_cmd.h) ─────
        gfx::DALObjectCommand cmd{};  // +0x10/+0x20 and the gaps: zero (the
                                      // original leaves them as stack garbage)
        // The mode fields (0x20150a-16 / 0x201696-b8): [0x11c]/[0x120]/
        // [0x124] when [0x11c] != 0, else 0/0/3.
        cmd.objectId = obj.objectId;  // +0x00 ([0x11c]; 0 when [0x11c] == 0)
        cmd.light = (obj.objectId != 0) ? obj.light : 0.0f;  // +0x60
        cmd.modeIndex = (obj.objectId != 0) ? obj.modeIndex : 3;  // +0x6c
        cmd.active = 0;    // +0x57 (0x20150e / 0x2016a2)
        cmd.flag58 = 0;    // +0x58 (0x201512 / 0x2016a6)
        cmd.subObjPtr = ro::s_subObjSlot ? ro::s_subObjSlot(obj) : 0;  // 0x201522+46
        // The colour × 1/128 (0x2014d0-ee / 0x20165a-78; stored 0x201528-38,
        // 0x201548/4c):
        cmd.color0 = c0 * 0.0078125f;  // +0x38
        cmd.color1 = c1 * 0.0078125f;  // +0x3c
        cmd.color2 = c2 * 0.0078125f;  // +0x40
        cmd.color3 = c3 * 0.0078125f;  // +0x44
        cmd.visible = 1;   // +0x54 (0x201550)
        cmd.texFlag = 1;   // +0x56 (0x201554)
        // Decompose (0x201558): scale → the command's scale field (cmd+0x14),
        // quat → a stack temp (sp+0x18).
        float tmpQuat[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        if (ro::s_matrixDecompose)
            ro::s_matrixDecompose(&cmd.scaleX, tmpQuat, obj.worldMatrix);
        // The pos (0x20155c/64/6a loads; 0x201576-7c stores):
        cmd.posX = obj.worldMatrix[3];   // +0x04 = [0x8c]
        cmd.posY = obj.worldMatrix[7];   // +0x08 = [0x9c]
        cmd.posZ = obj.worldMatrix[11];  // +0x0c = [0xac]
        // IsEquals (0x20157e): the command's scale vs ALVector::One @ 0x7335f8.
        if (ro::s_vectorIsEquals) {
            const int32_t eq =
                ro::s_vectorIsEquals(&cmd.scaleX, ro::p_alVectorOne, 0.0001f);
            if (eq == 0) cmd.flag58 = 1;  // 0x201582-84 (cbnz skips the strb)
        }
        // Assign (0x20158c): the Decompose quat → the command's quat field
        // (cmd+0x24).
        if (ro::s_quatAssign)
            ro::s_quatAssign(reinterpret_cast<float*>(&cmd.quatX), tmpQuat);
        // The screen chain (0x201590-0x2015a2 → 0x2015aa): cmd+0x48.
        cmd.screenPtr = ro::s_winScreenPtr ? ro::s_winScreenPtr(obj.hWinGroup) : 0;
        // The uv zeros + the reserved word (0x2015a6/a8/ac):
        cmd.uvOffsetX = 0.0f;   // +0x64
        cmd.uvOffsetY = 0.0f;   // +0x68
        cmd._reserved0x5C = 0;  // +0x5c
        // The colour-mode gate (0x201594/9e: attr & 0x80300000):
        if ((flag & 0x80300000u) == 0) {  // colour-mode A (0x20168a-94)
            cmd.drawPrio = 0.0f;  // +0x4c = 0
            cmd.flag50 = 0;       // +0x50 = 0
            cmd.useScale = 1;     // +0x55 = 1
        } else {  // colour-mode B (0x2015b2-c0)
            cmd.drawPrio = -1.0f;  // +0x4c = 0xbf800000 (=-1.0f)
            cmd.flag50 = 1;        // +0x50 = 1
            cmd.useScale = 0;      // +0x55 = 0
        }
        // The [0x110] pair (0x2015c4-c8: tst r3, #0x30000):
        if ((flag & 0x30000u) != 0) {
            cmd.uvOffsetX = obj.uvOffset[0];  // +0x64
            cmd.uvOffsetY = obj.uvOffset[1];  // +0x68
        }
        if (ro::s_dalObjectAdd) ro::s_dalObjectAdd(&cmd);  // 0x2015d6
    }

    // ── rendPdbDirectWithAttr (0x2015da-f8) — every non-cull case ──────────
    if (ro::s_rendPdbDirectWithAttr)
        ro::s_rendPdbDirectWithAttr(
            obj.hWinGroup,      // r0   [0x4]
            obj.modelPtr,       // r1   [0xd4]
            obj.datPtr,         // r2   [0xd8]
            obj.worldMatrix,    // r3   obj+0x80
            obj.color[3],       // s0   [0xf4]
            obj.uvOffset[0],    // s1   [0x110]
            obj.uvOffset[1],    // s2   [0x114]
            obj.flags,          // [sp+0]   [0x0], re-read at the call site
            coord);             // [sp+4]   the objCalcCoord result (r6)
}

}  // namespace dgf
