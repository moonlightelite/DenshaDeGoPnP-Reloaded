// src/graphics/pdb_model_variants.h — the Pdb MODEL-INDEXING variants (L4),
// ported byte-exact from the original's PdbRendModel0Flare (0x2029e8) +
// PdbRendModelFlare (0x202b6c) / PdbRendModel0Flicker (0x202da0) /
// PdbRendModel0Win (0x202ed4) / PdbRendModel0FlareWin (0x203054) /
// PdbRendModelWin (0x202f4c) / PdbRendSTOffset (0x204a30) /
// PdbRendModelSTOffset (0x204c60).
//
// These are the PdbRendModel* variants that INDEX A MODEL TABLE (DatGetTag +
// modelTable[modelIdx].ptr) before rendering — the model-table analogue of the
// already-ported PdbRend* DIRECT variants in tdb_render.h (where the model is
// passed already-resolved). The logic, confirmed against the ARM disassembly:
//
//   All eight share the prologue:  modelTable = DatGetTag(datHead);
//   modelPtr = modelTable[modelIdx].ptr;   (the model-table index)
//   ...except PdbRendSTOffset / PdbRendModelSTOffset, which take the
//   (already-resolved) dat / modelPtr directly and index a different way.
//
//   The eight combine the same four independent axes over the shared
//   TdbRendModel0/TdbRendModelSis0/TdbRendModelT/TdbRendModelSisT primitives
//   and the WinAddDB2 family (see tdb_render.h for those cores):
//     "0"     = no texture (the TdbRendModel0/Sis0 cores)
//     "Flare" = a GL-state "common packet" (opcode 0x29) wrap — in this ARM
//               port WinGetCommonPacket (0x195c94) is `return 0`, so the whole
//               packet-gated body is UNREACHABLE (dead) — same pattern as the
//               tdb_render.h PdbRend0Flare/PdbRendFlare ports.
//     "Flicker" = a live VFP prelude that modulates the DB base colour by a
//               flicker alpha before the window setup (WinSetDBBaseColorF).
//     "Win"   = the caller passes a resolved H_WIN* (uint32_t win) directly
//               (no H_WINGROUP*), and the variant calls WinAddVuCode (0x196338)
//               explicitly.
//
//   Which are LIVE emitters and which are dead-body (Flare-gated):
//     PdbRendModel0Flare    : DEAD body (WinGetCommonPacket-gated). Live = the
//                             model index + WgpGetWin(9/10).
//     PdbRendModelFlare     : DEAD body. Live = model index + WgpGetWin(0)
//                             (master) + WgpGetWin(9/10).
//     PdbRendModel0Flicker  : DEAD body (pass 1 ONLY). Live = the VFP flicker
//                             prelude (WinSetDBBaseColorF) + model index +
//                             WgpGetWin(9/10).
//     PdbRendModel0Win      : LIVE emitter. WinAddVuCode + TdbRendModelSis0
//                             (flag!=0) / TdbRendModel0 (flag==0), passes 1/2/3.
//                             NOT gated on WinGetCommonPacket.
//     PdbRendModelWin       : LIVE emitter — the far-window afar-model pass
//                             (the original's MapAnim_AfaeModel 0x1ef161
//                             renders every afar model with it). 6-arg
//                             (win, matrix, modelIdx, datHead, texHead,
//                             flag): WinAddVuCode(win, flag==0 ? 3 : 0) +
//                             no-texture (texHead==null) TdbRendModelSis0
//                             (flag!=0) / TdbRendModel0 (flag==0) passes
//                             1/2/3, or textured TdbRendModelSis (flag!=0) /
//                             TdbRendModel (flag==0) passes 1/2/3.
//     PdbRendModel0FlareWin : DEAD body. Live = model index + WinAddVuCode.
//     PdbRendSTOffset       : LIVE emitter. The STOffset textured walk
//                             (TdbTransTexAll + TdbGetModelAddress) + the
//                             WinAddDB2[_Sis]OfsSTZ emit (uv0/uv1), per sub-
//                             entry 1..3. (DIRECT — no model-table index.)
//     PdbRendModelSTOffset  : LIVE wrapper. Resolves modelPtr and tail-calls
//                             pdbRendSTOffset.
//
// The L4 sink for the live emitters is the shared Db2Command queue (db2Add)
// from tdb_render.h; the "Win"-axis variants additionally drive the new
// WinAddVuCode seam, and the Flicker variant drives the new WinSetDBBaseColorF
// seam + the FlareAlpha/_BaseColor bindables.

#pragma once
#include <cstring>
#include <cstddef>
#include <cstdint>
#include <vector>
#include "tdb_render.h"  // ALMatrix, Db2Pair, datGetTag, WinGroup, tdbRendModel0,
                         // DB2_*, db2Add, tdbTransTexAll, tdbGetModelAddress,
                         // s_systemTime/s_sysCount, BindSystemTime/BindSysCount
#include "tdb_variants_a.h"  // tdbRendModel (0x196f58, the 5-arg textured base)
#include "tdb_variants_b.h"  // tdbRendModelSis (0x197140, the 5-arg textured Sis)

namespace dgf {
namespace gfx {

// ── The "Win"-axis VU-program-selection seam ────────────────────────────────
// WinAddVuCode (0x196338): explicit VU (vector-unit) shader-program selection.
// The "Win"-axis variants call it with (win, code) before the model passes;
// code is 3 (the base TdbRendModel0 path) or 0 (the Sis TdbRendModelSis0
// path). Producer-side seam; the VU-program consumer (sceVu0SetProgram) is
// separate. Records the call so the live (win, code) is observable.
struct VuCodeCall {
    uint32_t win;  // the destination window token (H_WIN*)
    int code;      // the VU program code (3 base / 0 sis)
};
inline std::vector<VuCodeCall>& vuCodeCallList() {
    static std::vector<VuCodeCall> list;
    return list;
}
inline void vuCodeAdd(const VuCodeCall& c) { vuCodeCallList().push_back(c); }
inline void clearVuCodeCalls() { vuCodeCallList().clear(); }
inline size_t vuCodeCallCount() { return vuCodeCallList().size(); }
inline void winAddVuCode(uint32_t win, int code) { vuCodeAdd({win, code}); }

// ── The "Flicker"-axis DB base-colour seam + inputs ─────────────────────────
// WinSetDBBaseColorF (0x195c70): the VFP base-colour setter the Flicker
// variant calls with (r, r, r, 128.0). Producer-side seam; the DAL base-colour
// packet consumer is separate. Records the (r,g,b,a) so the live modulation is
// observable.
struct DBBaseColorCall {
    float r, g, b, a;
};
inline std::vector<DBBaseColorCall>& dbBaseColorCallList() {
    static std::vector<DBBaseColorCall> list;
    return list;
}
inline void dbBaseColorAdd(const DBBaseColorCall& c) {
    dbBaseColorCallList().push_back(c);
}
inline void clearDBBaseColorCalls() { dbBaseColorCallList().clear(); }
inline size_t dbBaseColorCallCount() { return dbBaseColorCallList().size(); }
inline void winSetDBBaseColorF(float r, float g, float b, float a) {
    dbBaseColorAdd({r, g, b, a});
}

// FlareAlpha (0x6e2558): the flicker alpha (0..255) the Flicker variant reads
// and folds at 127/128. Bindable; the host/tests set it each frame.
inline int s_flareAlpha = 0;
inline void BindFlareAlpha(int a) { s_flareAlpha = a; }

// _BaseColor._12_4_ (0x6c83a8 = 0x6c839c + 0xc): the base-colour scalar the
// Flicker variant scales by (result = _BaseColor._12_4_ * 0.0078125 * fold).
// Bindable; the host/tests set it.
inline float s_baseColor12_4 = 0.0f;
inline void BindBaseColor12_4(float c) { s_baseColor12_4 = c; }
// WinSetDBBaseAlphaF (0x195c64): the DB base-alpha setter — stores the alpha
// float into _BaseColor._12_4_ (0x6c83a8 = s_baseColor12_4). Byte-exact port
// (the original is a single float store).
inline void winSetDBBaseAlphaFReal(float a) { s_baseColor12_4 = a; }

// PdbRendModel0Flare (0x2029e8): the model-indexing flare variant.
//   LIVE: DatGetTag(datHead) + modelTable[modelIdx].ptr (the model index) +
//     WgpGetWin(winGroup, cull==0 ? 9 : 10).
//   DEAD (WinGetCommonPacket 0x195c94 is `return 0` in this ARM port, so the
//     `packet != 0` gate is never taken): the packet->0x29 write,
//     WinAddCommonPacketDirectHLF (0x195cb0), and the TdbRendModel0 (cull==0)
//     / TdbRendModelSis0 (cull!=0) passes 1/2/3, and the trailing
//     WinGetCommonPacket + WinAddCommonPacketDirectHLF.
inline void pdbRendModel0Flare(const WinGroup& winGroup, const ALMatrix&,
                               int modelIdx, const void* datHead, int cull) {
    const Db2Pair* modelTable = datGetTag(datHead);
    (void)modelTable[modelIdx].ptr;  // modelPtr (feeds the dead emission)
    (void)winGroup.winArray[cull == 0 ? 9 : 10];  // WgpGetWin(winGroup, 9/10)
}

// PdbRendModelFlare (0x202b6c): the textured model-indexing flare variant.
//   LIVE: DatGetTag(datHead) + modelTable[modelIdx].ptr + WgpGetWin(winGroup,
//     0) (the master/texture window) + WgpGetWin(winGroup, cull==0 ? 9 : 10).
//   DEAD (WinGetCommonPacket 0x195c94 is `return 0`): the packet->0x29 write,
//     WinAddCommonPacketDirectHLF, and the TdbRendModelT (cull==0) /
//     TdbRendModelSisT (cull!=0) passes 1/2/3 — called with
//     (win, masterWin, matrix, pass, modelPtr, texHead) — and the trailing
//     WinGetCommonPacket + WinAddCommonPacketDirectHLF.
inline void pdbRendModelFlare(const WinGroup& winGroup, const ALMatrix&,
                              int modelIdx, const void* datHead, const void*,
                              int cull) {
    const Db2Pair* modelTable = datGetTag(datHead);
    (void)modelTable[modelIdx].ptr;  // modelPtr (feeds the dead emission)
    (void)winGroup.winArray[0];      // WgpGetWin(winGroup, 0) master window
    (void)winGroup.winArray[cull == 0 ? 9 : 10];  // WgpGetWin(winGroup, 9/10)
}

// PdbRendModel0Flicker (0x202da0): the flickering model-indexing flare
// variant. The LIVE VFP prelude (the flicker modulation) runs BEFORE the
// window setup:
//     a = FlareAlpha (0x6e2558); if (a > 0x7f) a = 0x100 - a;   (fold @127/128)
//     r = _BaseColor._12_4_ (0x6c83a8) * 0.0078125 * (float)a
//     WinSetDBBaseColorF(r, r, r, 128.0)   (0x195c70)
//   Then the model index + WgpGetWin(9/10) as in the other flare variants.
//   The fold is `cmp r,#0x7f` + `it gt` / `rsb.gt r,r,#0x100`; the scale is
//   `s15 = base * 0.0078125` then `s0 = s15 * (float)a` (left-associative,
//   decompile-verified).
//   DEAD (WinGetCommonPacket 0x195c94 is `return 0`): the packet->0x29 write,
//     WinAddCommonPacketDirectHLF, and the TdbRendModel0 (cull==0) /
//     TdbRendModelSis0 (cull!=0) PASS 1 ONLY (contrast the other flare
//     variants' passes 1/2/3), and the trailing WinGetCommonPacket +
//     WinAddCommonPacketDirectHLF.
inline void pdbRendModel0Flicker(const WinGroup& winGroup, const ALMatrix&,
                                 int modelIdx, const void* datHead, int cull) {
    int a = s_flareAlpha;
    if (a > 0x7f) a = 0x100 - a;
    const float r = (s_baseColor12_4 * 0.0078125f) * static_cast<float>(a);
    winSetDBBaseColorF(r, r, r, 128.0f);
    const Db2Pair* modelTable = datGetTag(datHead);
    (void)modelTable[modelIdx].ptr;  // modelPtr (feeds the dead emission)
    (void)winGroup.winArray[cull == 0 ? 9 : 10];  // WgpGetWin(winGroup, 9/10)
}

// PdbRendModel0Win (0x202ed4): the "Win"-axis model-indexing variant — the
// caller passes a resolved window token (uint32_t win) directly (no
// H_WINGROUP), and the variant calls WinAddVuCode (0x196338) explicitly before
// the model passes. Unlike the Flare/Flicker variants, these emissions are NOT
// gated on WinGetCommonPacket — they are LIVE DB2 emitters:
//   flag != 0: WinAddVuCode(win, 0); TdbRendModelSis0(win, m, 1/2/3, modelPtr)
//   flag == 0: WinAddVuCode(win, 3); TdbRendModel0   (win, m, 1/2/3, modelPtr)
// (TdbRendModelSis0 = 0x197098 -> DB2_SIS; TdbRendModel0 = 0x196fb0 ->
// DB2_BASE; the size==0 cull gate lives in the tdbRendModel0 leaf.)
inline void pdbRendModel0Win(uint32_t win, const ALMatrix& matrix,
                             int modelIdx, const void* datHead, int flag) {
    const Db2Pair* modelTable = datGetTag(datHead);
    const void* modelPtr =
        reinterpret_cast<const void*>(static_cast<uintptr_t>(modelTable[modelIdx].ptr));
    if (flag != 0) {
        winAddVuCode(win, 0);
        tdbRendModel0(win, matrix, 1, modelPtr, DB2_SIS);
        tdbRendModel0(win, matrix, 2, modelPtr, DB2_SIS);
        tdbRendModel0(win, matrix, 3, modelPtr, DB2_SIS);
    } else {
        winAddVuCode(win, 3);
        tdbRendModel0(win, matrix, 1, modelPtr, DB2_BASE);
        tdbRendModel0(win, matrix, 2, modelPtr, DB2_BASE);
        tdbRendModel0(win, matrix, 3, modelPtr, DB2_BASE);
    }
}

// PdbRendModelWin (0x202f4c): the "Win"-axis MODEL-INDEXING variant with the
//   6-arg ABI (win, matrix, modelIdx, datHead, texHead, flag) — the original's
//   far-window afar-model pass (MapAnim_AfaeModel 0x1ef161, ported as
//   impl_MapAnim_AfaeModel in map_anim_afae_model.h) renders every afar model
//   with this function (the port always passes flag = 1, the Sis selection).
//   Byte-exact against Ghidra `dgf` AND BinaryNinja `dgf.bndb`:
//     modelPtr = DatGetTag(datHead)[modelIdx].ptr;
//     texHead == null:
//       flag != 0: WinAddVuCode(win, 0); TdbRendModelSis0 (0x197098, the
//         WinAddDB2_Sis twin of TdbRendModel0 — the ported tdbRendModel0 with
//         DB2_SIS per the family convention) passes 1/2/3, modelPtr.
//       flag == 0: WinAddVuCode(win, 3); TdbRendModel0 (0x196fb0, DB2_BASE)
//         passes 1/2/3, modelPtr.
//     texHead != null:
//       flag != 0: WinAddVuCode(win, 0); TdbRendModelSis (0x197140) passes
//         1/2/3, (modelPtr, texHead).
//       flag == 0: WinAddVuCode(win, 3); TdbRendModel (0x196f58) passes
//         1/2/3, (modelPtr, texHead).
//   (The BN pseudo-C folds the WinAddVuCode store into the branch; the Ghidra
//   output + the disassembly bl 0x196338 are the ground truth for the seam
//   order: DatGetTag + the pair index, then WinAddVuCode, then the passes.)
inline void pdbRendModelWin(uint32_t win, const ALMatrix& matrix,
                            int modelIdx, const void* datHead,
                            const void* texHead, int flag) {
    const Db2Pair* modelTable = datGetTag(datHead);
    const void* modelPtr =
        reinterpret_cast<const void*>(static_cast<uintptr_t>(modelTable[modelIdx].ptr));
    if (texHead == nullptr) {
        if (flag != 0) {
            winAddVuCode(win, 0);
            tdbRendModel0(win, matrix, 1, modelPtr, DB2_SIS);
            tdbRendModel0(win, matrix, 2, modelPtr, DB2_SIS);
            tdbRendModel0(win, matrix, 3, modelPtr, DB2_SIS);
        } else {
            winAddVuCode(win, 3);
            tdbRendModel0(win, matrix, 1, modelPtr, DB2_BASE);
            tdbRendModel0(win, matrix, 2, modelPtr, DB2_BASE);
            tdbRendModel0(win, matrix, 3, modelPtr, DB2_BASE);
        }
        return;
    }
    if (flag != 0) {
        winAddVuCode(win, 0);
        tdbRendModelSis(win, matrix, 1, modelPtr, texHead, s_systemTime, s_sysCount);
        tdbRendModelSis(win, matrix, 2, modelPtr, texHead, s_systemTime, s_sysCount);
        tdbRendModelSis(win, matrix, 3, modelPtr, texHead, s_systemTime, s_sysCount);
    } else {
        winAddVuCode(win, 3);
        tdbRendModel(win, matrix, 1, modelPtr, texHead);
        tdbRendModel(win, matrix, 2, modelPtr, texHead);
        tdbRendModel(win, matrix, 3, modelPtr, texHead);
    }
}

// PdbRendModel0FlareWin (0x203054): the "Win"+"Flare" model-indexing variant.
//   LIVE: DatGetTag(datHead) + modelTable[modelIdx].ptr + WinAddVuCode(win,
//     flag==0 ? 3 : 0) (0x196338).
//   DEAD (WinGetCommonPacket 0x195c94 is `return 0`, so the `packet != 0`
//     gate is never taken): the packet->0x29 write,
//     WinAddCommonPacketDirectHLF, and the TdbRendModel0 (flag==0) /
//     TdbRendModelSis0 (flag!=0) passes 1/2/3, and the trailing
//     WinGetCommonPacket + WinAddCommonPacketDirectHLF.
inline void pdbRendModel0FlareWin(uint32_t win, const ALMatrix&,
                                  int modelIdx, const void* datHead, int flag) {
    const Db2Pair* modelTable = datGetTag(datHead);
    (void)modelTable[modelIdx].ptr;  // modelPtr (feeds the dead emission)
    winAddVuCode(win, flag == 0 ? 3 : 0);  // WinAddVuCode (LIVE)
    // WinGetCommonPacket(0) -> 0; the packet-gated body is unreachable.
}

// PdbRendSTOffset (0x204a30): the live STOffset textured emitter (DIRECT —
// `dat` is the resolved DAT; no model-table index). WgpGetWin(winGroup, 0)
// (the master/texture window) unconditionally; cull == 0: window 0xb +
// WinAddDB2_OfsSTZ (0x196010); cull != 0: window 0xc + WinAddDB2_SisOfsSTZ
// (0x196114). The 3 dat sub-entries (pairs[1..3]: the size gate at the pair's
// +4, the TDB_HEAD ptr at the pair's +0) each walk TdbTransTexAll (0x196e68 —
// the TXM stamp/dedup walk, the ported tdbTransTexAll reusing _SystemTime/
// _SysCount) then TdbGetModelAddress (0x196f1c) + the OfsSTZ emit with uv0/uv1.
// The original also calls TdbGetTexTag/TdbGetTexMax (0x196f3c/0x196f40) before
// TdbTransTexAll with the results unused; they are observable no-ops (their
// work is re-derived inside TdbTransTexAll) and are not modeled. The emit is
// the shared Db2Command queue via the DB2_OFS_STZ / DB2_SIS_OFS_STZ variants
// (same sink as the tdb_render.h pdbRendETexSTOffset port — both call the
// identical WinAddDB2[_Sis]OfsSTZ at 0x196010/0x196114).
inline void pdbRendSTOffset(const WinGroup& winGroup, const ALMatrix& matrix,
                            const void* dat, const void* texDir, float uv0,
                            float uv1, int cull) {
    const uint32_t master = winGroup.winArray[0];  // WgpGetWin(wg, 0)
    const Db2Pair* datPairs = datGetTag(dat);
    const Db2Pair* texPairs = datGetTag(texDir);
    const uint32_t win = winGroup.winArray[cull != 0 ? 0xc : 0xb];
    const uint32_t variant = (cull != 0) ? DB2_SIS_OFS_STZ : DB2_OFS_STZ;
    for (int e = 0; e < 3; e++) {
        const Db2Pair& entry = datPairs[1 + e];
        if (entry.size == 0) continue;
        const uint8_t* tdb =
            reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(entry.ptr));
        tdbTransTexAll(master, tdb, const_cast<Db2Pair*>(texPairs),
                       s_systemTime, s_sysCount);
        const uint8_t* model = tdbGetModelAddress(tdb);
        db2Add({win, matrix, model, 0, variant, uv0, uv1});
    }
}

// PdbRendModelSTOffset (0x204c60): the model-indexing wrapper — resolves
// modelPtr = datGetTag(datHead)[modelIdx].ptr and delegates to pdbRendSTOffset
// (the 8-param thin wrapper; a tail call in the disassembly). The 8-param
// signature is (winGroup, matrix, modelIdx, datHead, texDir, uv0, uv1, cull) —
// the uv0/uv1 floats occupy s0/s1 and the texDir/cull ints the first two stack
// slots (AAPCS), so texDir precedes the floats in declaration order.
inline void pdbRendModelSTOffset(const WinGroup& winGroup, const ALMatrix& matrix,
                                 int modelIdx, const void* datHead,
                                 const void* texDir, float uv0, float uv1,
                                 int cull) {
    const Db2Pair* modelTable = datGetTag(datHead);
    const void* modelPtr =
        reinterpret_cast<const void*>(static_cast<uintptr_t>(modelTable[modelIdx].ptr));
    pdbRendSTOffset(winGroup, matrix, modelPtr, texDir, uv0, uv1, cull);
}

}  // namespace gfx
}  // namespace dgf
