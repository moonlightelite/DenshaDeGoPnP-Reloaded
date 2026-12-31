// src/graphics/tree_render.h - the trRil tree-family renderers (L4), ported
// byte-exact from the original ARM game (Ghidra program `dgf`):
//
//   * TreeComRend        @ 0x1ffee4 (222 insns) - the shared tree-command
//     interpreter. Walks a chain of 8-byte TREE_COMMAND records; each command
//     accumulates a translation vector (sp+0x10..0x18) and the rotation
//     registers (s16=rotY, s18=rotX, s17=rotZ), and on RENDER builds
//     m = parent * (T(t) * (RotY * RotX * RotZ)), culls via PdbCheckBound,
//     and emits via PdbRendModel (the tdb_render.h port -> the Db2Command
//     queue). SUBTREE recurses with the built matrix as the new parent and
//     the next record as the continuation.
//   * trRilSetRendWindow @ 0x205d94 (31 insns)  - fills the 7-token render-
//     window table from a window group. LIVE: called twice from MapInit
//     (0x1ed6ae/0x1ed6b4) with *HwgpMain (0x6f05a4) then *0x6f0558.
//   * trRilRendOkiTree   @ 0x1ef048             - EMPTY STUB (single `bx lr`).
//   * trRilRendOkiTreeEX @ 0x1ef044             - EMPTY STUB (single `bx lr`).
//   * trRilRendOkiChild  @ 0x1ef04c             - EMPTY STUB (single `bx lr`).
//
// DEAD-PERIPHERAL NOTE (the tdb_render.h precedent). In THIS ARM build the
// whole tree family is unreachable: the three trRilRendOki* entry points are
// `bx lr` no-ops, and TreeComRend has no external callers (its only code
// reference is its own self-recursion at 0x200172; a binary search for the
// 0x1ffee5 function-pointer found no data references). The interpreter body
// itself is complete and live-logic — it is ported byte-exact so the
// reimplementation has the shared body ready; the tests drive it directly.
//
// Source of truth: Ghidra program `dgf` - TreeComRend @ 0x1ffee4 (222
// instructions; disassembly + MLIL + the TBH table bytes at 0x1fff3e, all
// cross-checked), trRilSetRendWindow @ 0x205d94 (31 insns). The float
// literal-pool constants (read from the MLIL's resolved loads): s19 =
// 0xc0490fdb (~ -pi, the wrap threshold), s20 = 0x40c90fdb (~ +2pi, the wrap
// increment), s21 = 0x3c8efa36 (~ pi/180, the degree->radian factor).
//
// ── TREE_COMMAND LAYOUT (8 bytes per record, the walk advances by 8) ──────
//   +0x00  int16  cmd  (ldrsh; 1..16 are commands, anything else is skipped)
//   +0x02  int16  idx  (ldrsh; the animation-index / model-index field used
//                       by commands 10..16)
//   +0x04  float  val  (vldr.32; the value field used by commands 4..9)
//
// ── THE COMMAND TABLE (the TBH at 0x1fff3a; target = 0x1fff3e + 2*table[i],
//    table byte-verified) ──────────────────────────────────────────────────
//   1  SUBTREE  (0x20011a): build m = parent * (T(t) * (RotY*RotX*RotZ))
//      (Unit; RotZ(s17); RotX(s18); RotY(s16); T=Unit+SetTranslation(t);
//      m = T*m; m = parent*m) and recurse: r = TreeComRend(m, cmd+8, anim);
//      if (r == 0) return 0; cmd = r; continue.
//   2  END      (0x20010c): return cmd + 8 (the continuation pointer).
//   3  STOP     (0x1fff68): return 0.
//   4          (0x1fff5e): t.x = val; advance.
//   5          (0x2000fe): t.y = val; advance.
//   6          (0x2000f0): t.z = val; advance.
//   7          (0x2000e2): rotY (s16) = val; advance.
//   8          (0x2000d4): rotX (s18) = val; advance.
//   9          (0x2000c6): rotZ (s17) = val; advance.
//   10         (0x2000b2): if (anim) t.x = anim[idx]; advance.
//   11         (0x20009e): if (anim) t.y = anim[idx]; advance.
//   12         (0x20008a): if (anim) t.z = anim[idx]; advance.
//   13         (0x200064): if (anim) rotY = anim[idx] * s21; wrap(rotY);
//      advance. The wrap (`vcmpe s16,s19; bmi: vadd s16,s16,s20`) runs
//      UNCONDITIONALLY (the cbz falls through into it): while (rotY < s19)
//      rotY += s20.
//   14         (0x20003e): if (anim) rotX = anim[idx] * s21; wrap(rotX);
//      advance.
//   15         (0x200018): if (anim) rotZ = anim[idx] * s21; wrap(rotZ);
//      advance.
//   16 RENDER   (0x1fff74): build m as in SUBTREE (same 8-call sequence);
//      idx = ldrsh(cmd+2); datHead = *(mapAnimModDatTag + idx*8) (the first
//      word of the (ptr,size) entry; signed idx arithmetic); win0 =
//      WgpGetWin0(*HwgpMain); if (PdbCheckBound(win0, m, datHead) >= 0)
//      PdbRendModel(*HwgpMain, m, idx, *MapAnimModDatHead,
//      *SectionTextureDatHead, 1); advance.
//   other:      advance (skip 8 bytes).
//
// "advance" is the shared tail (0x200010): cmd += 8; if (cmd == 0) return 0.
// (The cmd == 0 test is the 32-bit wraparound guard; the practical terminators
// are STOP and END.)
//
// INPUT SEAM. The original reads process globals directly (0x6f0510
// _MapAnimModDatTag, 0x6f0518 _MapAnimModDatHead, 0x6f0568
// _SectionTextureDatHead, 0x6f05a4 HwgpMain) and calls WgpGetWin0 (0x196e1c)
// + PdbCheckBound (0x1a99c8) + PdbRendModel (0x202568). This port reads the
// globals from a TreeComRenderState so the reimplementation (or the tests)
// can drive it. PdbRendModel is the ALREADY-PORTED tdb_render.h emitter
// (called directly, like oki/wall call DALModelAdd); its texture path needs
// the frame counters, so the call passes tdb_render.h's s_systemTime /
// s_sysCount globals (the original's PdbRendModel reads _SystemTime/
// _SysCount itself). WgpGetWin0 + PdbCheckBound are NOT yet ported (the
// window-system / bound-box helpers), so they are bindable seams with
// wall/oki-style no-cull defaults.

#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "math.h"           // ALVector, ALMatrix, the sceVu0* L0 ops
#include "tdb_render.h"     // WinGroup, pdbRendModel, s_systemTime / s_sysCount
#include "train_objcalc.h"  // setTranslation34 (ALMatrixImp::SetTranslation 0x287f7c)
#include "../gamelogic/game_loop.h"  // GameState (the buildTreeComRenderState input)

namespace dgf {
namespace gfx {

// ── TreeComRenderState - the explicit input seam ──────────────────────────
struct TreeComRenderState {
    // *_MapAnimModDatTag (0x6f0510): the (ptr,size) table base; entry idx's
    // FIRST word (ptr) is the model's DAT head passed to PdbCheckBound.
    // Stride 8 bytes, signed idx offset (the original's ldr [r3, r10, lsl #3]
    // with the sign-extended r10).
    const void* mapAnimModDatTag;
    // *_MapAnimModDatHead (0x6f0518): the DAT head of the model table
    // (PdbRendModel's 4th arg: datGetTag -> modelTable[idx].ptr).
    const void* mapAnimModDatHead;
    // *_SectionTextureDatHead (0x6f0568): the section-texture DAT head
    // (PdbRendModel's 5th arg; null = the no-texture core).
    const void* sectionTextureDatHead;
    // *HwgpMain (0x6f05a4): the H_WINGROUP* token. The original re-reads the
    // global at the call site (the per-RENDER `ldr r0, [r6]`); the state
    // carries the token the host resolved from that global.
    uint32_t hWinGroup;
    // hWinGroup->winArray (H_WINGROUP+0x08), host-resolved (PdbRendModel
    // indexes winArray[2]/[4]/[8] through it). PENDING (null) until the map
    // passes land their host bindings.
    const uint32_t* winArray;
    // WgpGetWin0 (0x196e1c): winArray[0] of the group.
    uint32_t (*wgpGetWin0)(uint32_t hWinGroup);
    // PdbCheckBound (0x1a99c8): (win0, worldMatrix, datHead) -> int
    // (< 0 = cull; the RENDER cull gate is `blt` = signed < 0).
    int (*pdbCheckBound)(uint32_t win0, const ALMatrix& m, const void* datHead);
};

// The default helper seams (wall/oki convention: identity window resolution,
// no cull - the bound-box helper is not yet ported).
inline uint32_t treeDefaultWgpGetWin0(uint32_t wg) { return wg; }
inline int treeDefaultPdbCheckBound(uint32_t, const ALMatrix&, const void*) {
    return 0;
}

// buildTreeComRenderState - the TreeComRenderState CONSTRUCTION SITE. Maps
// the reimplementation's game state onto the tree emitter's inputs. The
// PENDING seams (the tree data tables, the window group + winArray) are left
// null/0/default EXPLICITLY - the tree emitter is not wired until the map
// passes land their host bindings. (In this ARM build the tree entry points
// are no-op stubs, so nothing reaches this emitter through the live game
// path yet; see the header's DEAD-PERIPHERAL NOTE.)
inline TreeComRenderState buildTreeComRenderState(const GameState& s) {
    TreeComRenderState st{};
    st.mapAnimModDatTag = nullptr;
    st.mapAnimModDatHead = nullptr;
    // *_SectionTextureDatHead (0x6f0568): the section-texture DAT head —
    // the original's TreeComRend case 0x10 passes it to PdbRendModel
    // unconditionally (the textured branch is live once the head is
    // non-null — the per-line load, section_tex_load.h).
    st.sectionTextureDatHead = s.sectionTextureDatHead;
    st.hWinGroup = 0;
    st.winArray = nullptr;
    // The default helper seams.
    st.wgpGetWin0 = treeDefaultWgpGetWin0;
    st.pdbCheckBound = treeDefaultPdbCheckBound;
    return st;
}

namespace detail {
// C++17-safe bit-pattern <-> float punning (a trivially-copyable union; no
// std::bit_cast until C++20). The original's constants come from the
// literal pool (0x20018c/0x200198/0x20019a - the exact bits, not re-rounded
// decimal literals):
union FloatBits {
    uint32_t u;
    float f;
};
// s19: the wrap threshold (vcmpe) - ~ -pi (0xc0490fdb).
inline constexpr FloatBits kTreeNegPi = {0xc0490fdbu};
// s20: the wrap increment (vadd) - ~ +2pi (0x40c90fdb).
inline constexpr FloatBits kTreeTwoPi = {0x40c90fdbu};
// s21: the degree->radian factor (vmul) - ~ pi/180 (0x3c8efa36).
inline constexpr FloatBits kTreeDegToRad = {0x3c8efa36u};

// The shared matrix build (the SUBTREE 0x20011a / RENDER 0x1fff74 block,
// the same 8-call sequence in both):
//   m = Unit; m = RotZ(s17)*m; m = RotX(s18)*m; m = RotY(s16)*m;
//   tm = Unit; SetTranslation(tm, t); m = tm*m; m = parent*m;
// i.e. m = parent * T(t) * (RotY * RotX * RotZ). sceVu0MulMatrix is
// alias-safe (math.h snapshots b - the original's d==b alias here).
inline void treeBuildMatrix(ALMatrix& m, const ALMatrix& parent,
                            const ALVector& t, float rotY, float rotX,
                            float rotZ) {
    sceVu0UnitMatrix(m);
    sceVu0RotMatrixZ(rotZ, m, m);
    sceVu0RotMatrixX(rotX, m, m);
    sceVu0RotMatrixY(rotY, m, m);
    ALMatrix tm;
    sceVu0UnitMatrix(tm);
    setTranslation34(tm, t);
    sceVu0MulMatrix(m, tm, m);      // m = T * m
    sceVu0MulMatrix(m, parent, m);  // m = parent * m
}
}  // namespace detail

// TreeComRend (0x1ffee4) - the shared tree-command interpreter, byte-exact.
// `cmd` is the 32-bit command-chain pointer (the original's r4, a raw
// 32-bit address); `parent` is the enclosing transform (the original's
// param_1); `anim` is the per-model animation-value array (the original's
// param_3; null = no animation). Returns the continuation pointer (the
// original's r4) - 0 for STOP / a dead SUBTREE / the initial-null guard.
inline uint32_t TreeComRend(const ALMatrix& parent, uint32_t cmd,
                            const float* anim, const TreeComRenderState& st) {
    // 0x1ffef0: cmp r1, #0; beq epilogue.
    if (cmd == 0) return 0;

    // 0x1ffef4..0x1fff2e: the initial state (r3 = 0 broadcast):
    float rotY = 0.0f, rotX = 0.0f, rotZ = 0.0f;  // s16, s18, s17
    ALVector t{0.0f, 0.0f, 0.0f};                 // sp+0x10..0x18

    while (true) {
        // 0x1fff30: r3 = ldrsh [r4, #0]; r3 -= 1; cmp r3, #15; bhi advance.
        const int16_t c = *reinterpret_cast<const int16_t*>(
            reinterpret_cast<const uint8_t*>(cmd));
        if (c < 1 || c > 16) {
            cmd += 8;
            if (cmd == 0) return 0;
            continue;
        }
        const uint8_t* p = reinterpret_cast<const uint8_t*>(cmd);
        switch (c) {
        case 1: {  // SUBTREE (0x20011a).
            ALMatrix m;
            detail::treeBuildMatrix(m, parent, t, rotY, rotX, rotZ);
            const uint32_t r = TreeComRend(m, cmd + 8, anim, st);
            // 0x200176..0x200182: if (r != 0) cmd = r; continue; else return 0.
            if (r == 0) return 0;
            cmd = r;
            continue;
        }
        case 2:  // END (0x20010c): add r0, r4, #8; epilogue (r0 is NOT zeroed).
            return cmd + 8;
        case 3:  // STOP (0x1fff68): the epilogue (r0 = 0).
            return 0;
        case 4:  // 0x1fff5e: t.x = val.
            t.x = *reinterpret_cast<const float*>(p + 4);
            cmd += 8;
            if (cmd == 0) return 0;
            continue;
        case 5:  // 0x2000fe: t.y = val.
            t.y = *reinterpret_cast<const float*>(p + 4);
            cmd += 8;
            if (cmd == 0) return 0;
            continue;
        case 6:  // 0x2000f0: t.z = val.
            t.z = *reinterpret_cast<const float*>(p + 4);
            cmd += 8;
            if (cmd == 0) return 0;
            continue;
        case 7:  // 0x2000e2: rotY (s16) = val.
            rotY = *reinterpret_cast<const float*>(p + 4);
            cmd += 8;
            if (cmd == 0) return 0;
            continue;
        case 8:  // 0x2000d4: rotX (s18) = val.
            rotX = *reinterpret_cast<const float*>(p + 4);
            cmd += 8;
            if (cmd == 0) return 0;
            continue;
        case 9:  // 0x2000c6: rotZ (s17) = val.
            rotZ = *reinterpret_cast<const float*>(p + 4);
            cmd += 8;
            if (cmd == 0) return 0;
            continue;
        case 10:  // 0x2000b2: if (anim) t.x = anim[idx].
            if (anim != nullptr) {
                const int idx = *reinterpret_cast<const int16_t*>(p + 2);
                t.x = anim[idx];
            }
            cmd += 8;
            if (cmd == 0) return 0;
            continue;
        case 11:  // 0x20009e: if (anim) t.y = anim[idx].
            if (anim != nullptr) {
                const int idx = *reinterpret_cast<const int16_t*>(p + 2);
                t.y = anim[idx];
            }
            cmd += 8;
            if (cmd == 0) return 0;
            continue;
        case 12:  // 0x20008a: if (anim) t.z = anim[idx].
            if (anim != nullptr) {
                const int idx = *reinterpret_cast<const int16_t*>(p + 2);
                t.z = anim[idx];
            }
            cmd += 8;
            if (cmd == 0) return 0;
            continue;
        case 13:  // 0x200064: if (anim) rotY = anim[idx] * s21; wrap(rotY).
            if (anim != nullptr) {
                const int idx = *reinterpret_cast<const int16_t*>(p + 2);
                rotY = anim[idx] * detail::kTreeDegToRad.f;
            }
            while (rotY < detail::kTreeNegPi.f) rotY += detail::kTreeTwoPi.f;
            cmd += 8;
            if (cmd == 0) return 0;
            continue;
        case 14:  // 0x20003e: if (anim) rotX = anim[idx] * s21; wrap(rotX).
            if (anim != nullptr) {
                const int idx = *reinterpret_cast<const int16_t*>(p + 2);
                rotX = anim[idx] * detail::kTreeDegToRad.f;
            }
            while (rotX < detail::kTreeNegPi.f) rotX += detail::kTreeTwoPi.f;
            cmd += 8;
            if (cmd == 0) return 0;
            continue;
        case 15:  // 0x200018: if (anim) rotZ = anim[idx] * s21; wrap(rotZ).
            if (anim != nullptr) {
                const int idx = *reinterpret_cast<const int16_t*>(p + 2);
                rotZ = anim[idx] * detail::kTreeDegToRad.f;
            }
            while (rotZ < detail::kTreeNegPi.f) rotZ += detail::kTreeTwoPi.f;
            cmd += 8;
            if (cmd == 0) return 0;
            continue;
        case 16: {  // RENDER (0x1fff74).
            ALMatrix m;
            detail::treeBuildMatrix(m, parent, t, rotY, rotX, rotZ);
            // 0x1fffc8: r10 = ldrsh [r4, #2] (the model index).
            const int16_t idx = *reinterpret_cast<const int16_t*>(p + 2);
            // 0x1fffce..0x1fffd2: r3 = *_MapAnimModDatTag;
            // r11 = *(r3 + r10*8) (signed idx; the entry's ptr word).
            const uint32_t datHead = *reinterpret_cast<const uint32_t*>(
                reinterpret_cast<const uint8_t*>(st.mapAnimModDatTag) +
                static_cast<size_t>(static_cast<int32_t>(idx)) * 8);
            // 0x1fffcc..0x1fffde: win0 = WgpGetWin0(*HwgpMain);
            // r0 = PdbCheckBound(win0, m, datHead); cmp r0, #0; blt skip.
            const uint32_t win0 = st.wgpGetWin0(st.hWinGroup);
            const int r = st.pdbCheckBound(win0, m,
                                           reinterpret_cast<const void*>(
                                               static_cast<uintptr_t>(datHead)));
            // 0x1fffea..0x200008: PdbRendModel(*HwgpMain, m, idx,
            // *_MapAnimModDatHead, *_SectionTextureDatHead, 1). The port's
            // pdbRendModel also takes the frame counters (the original reads
            // _SystemTime/_SysCount inside 0x202568): the tdb globals.
            if (r >= 0) {
                const WinGroup wg{st.winArray};
                pdbRendModel(wg, m, idx, st.mapAnimModDatHead,
                             st.sectionTextureDatHead, 1,
                             s_systemTime, s_sysCount);
            }
            cmd += 8;
            if (cmd == 0) return 0;
            continue;
        }
        }
    }
}

// ── trRilSetRendWindow (0x205d94): the render-window table setter ─────────
// The original (31 insns, verified against the disassembly):
//   r4 = 0x6e6ca0 (the table global); r5 = arg0 (the H_WINGROUP* token);
//   table[+0x1c] = WgpGetWin0(r5)          (0x196e1c, bl before the first store)
//   table[+0x20] = WgpGetWin(r5, 1)        (0x196d38)
//   table[+0x24] = WgpGetWin(r5, 3)
//   table[+0x28] = WgpGetWin(r5, 2)
//   table[+0x30] = WgpGetWin(r5, 4)
//   table[+0x34] = WgpGetWin(r5, 8)
//   table[+0x38] = WgpGetWin(r5, 8)        (the original REUSES r1 = 8 - no new
//                                           movw before the last call; the same
//                                           window is stored twice)
// WgpGetWin (0x196d38) = `ldr r3,[r0,#8]; ldr r0,[r3,r1,lsl#2]` = winArray[idx]
// (H_WINGROUP+0x08 = the winArray, confirmed). WgpGetWin0 (0x196e1c) =
// winArray[0].
//
// MapInit (0x1ed6ae/0x1ed6b4) calls it twice - once with *HwgpMain
// (0x6f05a4) and once with *0x6f0558 (the HwgpHuman group created at
// 0x1ed68c) - so the second call OVERWRITES the first (same table).
//
// INPUT SEAM: the table base + the window-group token + the two window
// getters (not yet ported - bindable seams with identity defaults, the
// wall/oki convention).
struct TreeWindowState {
    // The H_WINGROUP* token (the original's arg0 = *HwgpMain or *0x6f0558).
    uint32_t hWinGroup;
    // The 7-token render-window table (the original's 0x6e6ca0+0x1c..+0x38,
    // in the original's fill order: win0, win1, win3, win2, win4, win8, win8).
    uint32_t* rendWindowTable;
    // WgpGetWin0 (0x196e1c).
    uint32_t (*wgpGetWin0)(uint32_t hWinGroup);
    // WgpGetWin (0x196d38).
    uint32_t (*wgpGetWin)(uint32_t hWinGroup, int idx);
};

// The default helper seams (identity - the window-system getters are not yet
// ported; the host binds the real resolvers).
inline uint32_t treeSetDefaultWgpGetWin0(uint32_t wg) { return wg; }
inline uint32_t treeSetDefaultWgpGetWin(uint32_t wg, int) { return wg; }

// trRilSetRendWindow (0x205d94), byte-exact.
inline void trRilSetRendWindow(const TreeWindowState& st) {
    st.rendWindowTable[0] = st.wgpGetWin0(st.hWinGroup);   // +0x1c
    st.rendWindowTable[1] = st.wgpGetWin(st.hWinGroup, 1); // +0x20
    st.rendWindowTable[2] = st.wgpGetWin(st.hWinGroup, 3); // +0x24
    st.rendWindowTable[3] = st.wgpGetWin(st.hWinGroup, 2); // +0x28
    st.rendWindowTable[4] = st.wgpGetWin(st.hWinGroup, 4); // +0x30
    st.rendWindowTable[5] = st.wgpGetWin(st.hWinGroup, 8); // +0x34
    st.rendWindowTable[6] = st.wgpGetWin(st.hWinGroup, 8); // +0x38 (reuses r1=8)
}

// ── The trRilRendOki* tree entry points: EMPTY STUBS in this ARM build ────
// Each is a single `bx lr` (verified against the disassembly):
//   trRilRendOkiTree   @ 0x1ef048: bx lr
//   trRilRendOkiTreeEX @ 0x1ef044: bx lr
//   trRilRendOkiChild  @ 0x1ef04c: bx lr
// (Ghidra types them as 2-parameter functions; the params are dead.) The
// tree renderers were not compiled into this ARM port - the shared body
// (TreeComRend) is implemented but unreachable (no external callers; see the
// header's DEAD-PERIPHERAL NOTE). The byte-exact behaviour of a `bx lr`
// stub: no side effects, immediate return. The signatures are kept for
// host-binding symmetry (the original's calling convention).
inline void trRilRendOkiTree(uint32_t, uint32_t) {}
inline void trRilRendOkiTreeEX(uint32_t, uint32_t) {}
inline void trRilRendOkiChild(uint32_t, uint32_t) {}

}  // namespace gfx
}  // namespace dgf
