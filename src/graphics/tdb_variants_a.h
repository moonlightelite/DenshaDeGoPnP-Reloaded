// src/graphics/tdb_variants_a.h — the TdbRendModel* leaf variants (part A),
// ported byte-exact from the original (Ghidra program `dgf`, ARM/little/32):
//
//   TdbRendModel           0x196f58  (H_WIN*, ALMatrix*, int, void*, void*)
//   TdbRendModel0_Specular 0x196ff0  (H_WIN*, ALMatrix*, int, void*)
//   TdbRendModelSis0_Spec  0x197040  (H_WIN*, ALMatrix*, int, void*)
//   TdbRendModelSis0       0x197098  (H_WIN*, ALMatrix*, int, void*)
//   TdbRendModelSisST      0x1970d8  (H_WIN*, ALMatrix*, int, void*, float, float)
//
// (The original symbol names, from the binary's symbol table: _Z12TdbRendModelP5
// H_WINP8ALMatrixiPvS3_, _Z22TdbRendModel0_SpecularP5H_WINP8ALMatrixiPv,
// _Z25TdbRendModelSis0_SpecularP5H_WINP8ALMatrixiPv, _Z16TdbRendModelSis0P5H_WIN
// P8ALMatrixiPv, _Z17TdbRendModelSisSTP5H_WINP8ALMatrixiPvff — the trailing
// `ff` confirms the two float args of TdbRendModelSisST.)
//
// All five share the family's cull gate + header-size logic, instruction-for-
// instruction identical to TdbRendModel0 (0x196fb0, ported in tdb_render.h):
//   passTable = DatGetTag(modelPtr)
//   if (passTable[pass].size == 0) return          // the cull gate
//   raw = passTable[pass].ptr
//   header = (raw[1]*6 + 0x11) & 0xff0             // smlabb + and #0xff0
//   if ((raw[0] & 1) == 0) header += 0x80          // lsls #0x1f + it pl/addpl
//   tailcall WinAddDB2*(win, matrix, raw + header[, floats...])
// The `it pl / addpl r2, #0x80` (bytes 58 bf 80 32 — the disassembler merges
// the 2-byte addpl into the `it` line; capstone-decoded) = "add 0x80 when N is
// clear after lsls #0x1f" = "raw[0] bit 0 CLEAR (even)". Same as the verified
// tdbRendModel0 decode.
//
// The per-function differences (disassembly-verified):
//
//   TdbRendModel (0x196f58, 33 insns):
//     r7 = win (r0); r8 = matrix (r1); r5 = pass (r2); r0 = modelPtr (r3);
//     r6 = the 5th param (the decompiler's arg5 - the texture head), loaded
//     by `ldr r6, [sp, #0x18]` after the 6-reg push. The sole caller
//     PdbRendModelWin (0x202f4c) seeds that slot with its own [entry+0]
//     (a return-address slot) via `str r5,[sp]` before the bl/tail-b, so the
//     texture table resolved from it is caller-specific in the original.
//     The decompiler's arg flow (TdbRendModel(win, matrix, pass, model,
//     texHead)) is the parameter-mapping ground truth; the port takes
//     signature order. passTable = DatGetTag(modelPtr); texTable =
//     DatGetTag(texHead) -- both BEFORE the gate. [gate] raw =
//     passTable[pass].ptr.
//
//   TdbRendModel0_Specular (0x196ff0, 27 insns):
//     vldr s0, [pc, #0x28] = 0.1f    (literal pool 0x197038: cd cc cc 3d)
//     vldr s1, [pc, #0x28] = 10.0f   (0x19703c: 00 00 48 42)
//     [gate/header]
//     tailcall WinAddDB2_Specular(win, matrix, raw+header, s0, s1) // 0x19619c
//     The sink (presetDBInfo type 6, disassembly-verified) stores s1 at the
//     ModelInfoBuffer slot+0x48, slot+0x40 = *(float*)0x6c83ac (the
//     specular-coefficient global; the literal pools at 0x196218/0x1962a0),
//     slot+0x44 = 0, slot+0x4c = 0 — s0 (0.1f) is passed but NEVER stored
//     (the sink has exactly one vstr). The port records every float passed at
//     the seam (f0/f1), mirroring the call, not the sink's store set.
//
//   TdbRendModelSis0_Specular (0x197040, 28 insns):
//     vldr s0, [pc, #0x2c] = 0.1f    (0x19708c: cd cc cc 3d)
//     vldr s1, [pc, #0x2c] = 20.0f   (0x197090: 00 00 c8 42)
//     vldr s2, [pc, #0x28] = 100.0f  (0x197094: 00 00 7a 44)
//     tailcall WinAddDB2_SisSpecular(win, matrix, raw+header, s0, s1, s2)
//     // 0x19621c
//     The sink (presetDBInfo type 7) stores s1 at slot+0x48, s2 at slot+0x4c,
//     slot+0x40 = *(float*)0x6c83ac, slot+0x44 = 0 — s0 unused as above.
//
//   TdbRendModelSis0 (0x197098, 25 insns):
//     Byte-identical to TdbRendModel0 (0x196fb0) except the tail target:
//     WinAddDB2_Sis (0x195f34) instead of WinAddDB2 (0x195e20). Ported as a
//     tdbRendModel0(..., DB2_SIS) delegation per the family convention
//     (tdb_render.h: "differing only in the downstream WinAddDB2* shading
//     variant — captured here as `variant`"; the Pdb ports already delegate
//     their Sis calls to tdbRendModel0 with DB2_SIS).
//
//   TdbRendModelSisST (0x1970d8, 34 insns):
//     6 params; float args 5/6 arrive in s0/s1 (AAPCS). Prologue:
//     vpush {d8} (saves the caller's s16/s17), vmov s17, s0; vmov s16, s1
//     (park the args), ... then before the tail: vldr s2, [pc, #0x38] = 0.0f
//     (literal pool 0x19713c: 00 00 00 00), vmov s0, s17; vmov s1, s16
//     (restore the args into s0/s1); vpop {d8}; vmov s3, s2:
//     tailcall WinAddDB2_SisOfsSTZ(win, matrix, raw+header, uv0, uv1, 0.0f,
//     0.0f)  // 0x196114
//     The sink (presetDBInfo type 2) stores ALL FOUR floats at slot+0x40/+0x44/
//     +0x48/+0x4c (the ST uv-offset block). The two trailing 0.0f floats are
//     compile-time constants and are NOT carried in the Db2Command record —
//     the same sink is modeled with uv0/uv1 only by the pdbRendETexSTOffset
//     port (DB2_SIS_OFS_STZ), so SisST records into the same queue/shape.
//     NO CALLERS exist in this binary (xrefs: the synthetic entry-point ref
//     only) — ported for family completeness.
//
// Dead-caller note: the Specular pair's only callers sit inside
// PdbRend0Specular (0x2031fc) behind `WinGetCommonPacket` (0x195c94,
// `return 0` in this ARM port — the `cbz r0, +return` at 0x20324e skips the
// whole Tdb body), so those call sites are dead in the original. The leaves
// themselves contain NO WinGetCommonPacket gate (verified: each is a single
// DatGetTag + cull + header + tailcall) — they are LIVE emitters when called
// and are ported as such (the pdbRend0Specular port in tdb_render.h documents
// the dead caller gate).
//
// The L4 sinks (WinAddDB2 0x195e20 / WinAddDB2_Sis 0x195f34 /
// WinAddDB2_Specular 0x19619c / WinAddDB2_SisSpecular 0x19621c /
// WinAddDB2_SisOfsSTZ 0x196114) are the seams: the no-float emitters record
// into the existing Db2Command queue (tdb_render.h db2Add); the Specular pair
// (whose sinks take extra float args the base Db2Command does not model)
// records into the Db2SpecCommand queue below. No GL.

#pragma once
#include "tdb_render.h"

namespace dgf {
namespace gfx {

// The WinAddDB2*_Specular sink selection (the only WinAddDB2* family members
// whose signature carries float args beyond (win, matrix, data)).
enum Db2SpecVariant : uint32_t {
    DB2_SPECULAR = 0,       // WinAddDB2_Specular (0x19619c), presetDBInfo type 6
    DB2_SIS_SPECULAR = 1,   // WinAddDB2_SisSpecular (0x19621c), presetDBInfo type 7
};

// One Specular-sink submission: the exact inputs the original passes to
// WinAddDB2*_Specular. f0/f1 = s0/s1; f2 = s2 (the SisSpecular sink only —
// the base Specular sink takes two floats). The sinks store only s1 (and s2
// for SisSpecular) at slot+0x48/+0x4c plus the 0x6c83ac global at slot+0x40;
// s0 is passed but unused by the sinks — recorded anyway (the seam mirrors
// the call, not the sink's store set).
struct Db2SpecCommand {
    uint32_t win;           // destination sub-window token (H_WIN*)
    ALMatrix matrix;        // the transform (sceVu0CopyMatrix'd by the sink)
    const uint8_t* data;    // raw display-list pointer (rawPtr + header)
    uint32_t pass;          // the pass index (1/2/3)
    uint32_t variant;       // Db2SpecVariant
    float f0 = 0.0f;
    float f1 = 0.0f;
    float f2 = 0.0f;
};

inline std::vector<Db2SpecCommand>& db2SpecCommandList() {
    static std::vector<Db2SpecCommand> list;
    return list;
}
inline void db2SpecAdd(const Db2SpecCommand& cmd) { db2SpecCommandList().push_back(cmd); }
inline void clearDb2SpecCommands() { db2SpecCommandList().clear(); }
inline size_t db2SpecCommandCount() { return db2SpecCommandList().size(); }

// TdbRendModel (0x196f58): resolve BOTH the model pass table and the texture
// pass table (DatGetTag, before the cull gate); if the pass's size != 0,
// transmit the pass's TDB texture set (TdbTransTexAll with the EMIT window as
// the texture window — the original reads the _SystemTime/_SysCount globals
// inside TdbTransTexAll, mirrored here as the bindable s_systemTime/s_sysCount),
// compute the header size and emit to WinAddDB2 (BASE).
inline void tdbRendModel(uint32_t win, const ALMatrix& matrix, int pass,
                         const void* modelPtr, const void* texHead) {
    const Db2Pair* passTable = datGetTag(modelPtr);
    const Db2Pair* texTable = datGetTag(texHead);
    const Db2Pair& e = passTable[pass];
    if (e.size == 0) return;
    const uint8_t* p = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(e.ptr));
    tdbTransTexAll(win, p, const_cast<Db2Pair*>(texTable), s_systemTime, s_sysCount);
    uint32_t header = (static_cast<uint32_t>(p[1]) * 6u + 0x11u) & 0xff0u;
    if ((p[0] & 1u) == 0u) header += 0x80u;  // raw[0] EVEN -> +0x80
    Db2Command cmd{};
    cmd.win = win;
    cmd.matrix = matrix;
    cmd.data = p + header;
    cmd.pass = static_cast<uint32_t>(pass);
    cmd.variant = DB2_BASE;
    db2Add(cmd);
}

// TdbRendModel0_Specular (0x196ff0): the cull gate + header logic, then the
// WinAddDB2_Specular emit with the sink's float args (s0 = 0.1f, s1 = 10.0f
// — the vldr literal-pool constants; the sink stores only s1).
inline void tdbRendModel0_Specular(uint32_t win, const ALMatrix& matrix, int pass,
                                   const void* modelPtr) {
    const Db2Pair* passTable = datGetTag(modelPtr);
    const Db2Pair& e = passTable[pass];
    if (e.size == 0) return;
    const uint8_t* p = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(e.ptr));
    uint32_t header = (static_cast<uint32_t>(p[1]) * 6u + 0x11u) & 0xff0u;
    if ((p[0] & 1u) == 0u) header += 0x80u;
    Db2SpecCommand cmd{};
    cmd.win = win;
    cmd.matrix = matrix;
    cmd.data = p + header;
    cmd.pass = static_cast<uint32_t>(pass);
    cmd.variant = DB2_SPECULAR;
    cmd.f0 = 0.1f;
    cmd.f1 = 10.0f;
    db2SpecAdd(cmd);
}

// TdbRendModelSis0_Specular (0x197040): same, WinAddDB2_SisSpecular with
// (s0 = 0.1f, s1 = 20.0f, s2 = 100.0f; the sink stores s1/s2).
inline void tdbRendModelSis0_Specular(uint32_t win, const ALMatrix& matrix, int pass,
                                      const void* modelPtr) {
    const Db2Pair* passTable = datGetTag(modelPtr);
    const Db2Pair& e = passTable[pass];
    if (e.size == 0) return;
    const uint8_t* p = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(e.ptr));
    uint32_t header = (static_cast<uint32_t>(p[1]) * 6u + 0x11u) & 0xff0u;
    if ((p[0] & 1u) == 0u) header += 0x80u;
    Db2SpecCommand cmd{};
    cmd.win = win;
    cmd.matrix = matrix;
    cmd.data = p + header;
    cmd.pass = static_cast<uint32_t>(pass);
    cmd.variant = DB2_SIS_SPECULAR;
    cmd.f0 = 0.1f;
    cmd.f1 = 20.0f;
    cmd.f2 = 100.0f;
    db2SpecAdd(cmd);
}

// TdbRendModelSis0 (0x197098): the WinAddDB2_Sis twin of TdbRendModel0
// (0x196fb0) — identical body, tail target 0x195f34.
inline void tdbRendModelSis0(uint32_t win, const ALMatrix& matrix, int pass,
                             const void* modelPtr) {
    tdbRendModel0(win, matrix, pass, modelPtr, DB2_SIS);
}

// TdbRendModelSisST (0x1970d8): the WinAddDB2_SisOfsSTZ (0x196114) emit with
// the ST uv offsets — the float args 5/6 pass through unchanged (the
// original parks them in s17/s16 and restores them into s0/s1 for the
// tailcall) and the two remaining STZ floats are the literal 0.0f constants
// (s2/s3). Records into the shared Db2Command queue as DB2_SIS_OFS_STZ (the
// same sink/shape the pdbRendETexSTOffset port uses; the constant 0.0f s2/s3
// are not carried — see the header note).
inline void tdbRendModelSisST(uint32_t win, const ALMatrix& matrix, int pass,
                              const void* modelPtr, float uv0, float uv1) {
    const Db2Pair* passTable = datGetTag(modelPtr);
    const Db2Pair& e = passTable[pass];
    if (e.size == 0) return;
    const uint8_t* p = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(e.ptr));
    uint32_t header = (static_cast<uint32_t>(p[1]) * 6u + 0x11u) & 0xff0u;
    if ((p[0] & 1u) == 0u) header += 0x80u;
    Db2Command cmd{};
    cmd.win = win;
    cmd.matrix = matrix;
    cmd.data = p + header;
    cmd.pass = static_cast<uint32_t>(pass);
    cmd.variant = DB2_SIS_OFS_STZ;
    cmd.uv0 = uv0;
    cmd.uv1 = uv1;
    db2Add(cmd);
}

}  // namespace gfx
}  // namespace dgf
