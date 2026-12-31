// src/graphics/tdb_variants_b.h — the textured TdbRendModel* B-family variants
// (L4), ported byte-exact from the original's four functions:
//
//   TdbRendModelSis     (0x197140)  5 args
//   TdbRendModelNorOffT (0x1971f4)  6 args
//   TdbRendModelSisTT   (0x1972ac)  6 args
//   TdbRendModelTexOfs  (0x197308)  6 args
//
// All four are LIVE textured emitters (NOT WinGetCommonPacket-gated — unlike
// the Specular/Flare family). Confirmed against the ARM disassembly, each is
// the SAME core as the already-ported TdbRendModelT (0x197198) /
// TdbRendModelSisT (0x197250) in tdb_render.h — i.e. the textured Tdb core —
// differing only in (a) which window feeds TdbTransTexAll, (b) the WinAddDB2*
// variant, and (c) the argument list. The shared core, disassembly-grounded:
//
//   iVar1    = DatGetTag(modelPtr);          // the (ptr,size) pass table
//   texTable = DatGetTag(texHead);           // the (ptr,size) texture table
//   if (passTable[pass].size == 0) return;   // the cull gate (cbnz)
//   tdbHead  = passTable[pass].ptr;          // the TDB_HEAD (raw data)
//   TdbTransTexAll(<winArg>, tdbHead, texTable);   // 0x196e68, 3 args
//   header   = (tdbHead[1]*6 + 0x11) & 0xff0;
//   if ((uint)tdbHead[0] << 0x1f < 0) header += 0x80;   // raw[0] bit 0 CLEAR
//   WinAddDB2*(win, matrix, tdbHead + header);          // tail call (b.w)
//
// `TdbTransTexAll` (0x196e68) reads _SystemTime (0x6f0418) and _SysCount
// (0x6f05a8) DIRECTLY as globals (movw/movt in the disassembly) — it is a
// 3-arg function (win, tdbHead, texTable); the port re-parameterizes those
// global reads as the `systemTime`/`sysCount` args (the tdbRendModelT
// convention). The `+0x80` is gated on `lsls r3,r3,#0x1f` + `it pl / add.pl`
// = "add if the N flag is clear" = "add if tdbHead[0] bit 0 is 0" (EVEN).
//
// The per-function differences, disassembly-verified (register -> arg):
//
//   TdbRendModelSis (0x197140): 5 args (win, matrix, pass, modelPtr, texHead).
//     TdbTransTexAll(r0=win)   -> win-based;  WinAddDB2_Sis (0x195f34).
//   TdbRendModelNorOffT (0x1971f4): 6 args (win, texWin, matrix, pass,
//     modelPtr, texHead). TdbTransTexAll(r0=texWin) -> texWin-based;
//     WinAddDB2_NorOff (0x195ed8).
//   TdbRendModelSisTT (0x1972ac): 6 args (win, texWin, matrix, pass, modelPtr,
//     texHead). TdbTransTexAll(r0=texWin) -> texWin-based; WinAddDB2_Sis
//     (0x195f34). BYTE-IDENTICAL to TdbRendModelSisT (0x197250) — the original
//     duplicated the core at two adjacent addresses; both consolidate into the
//     parameterized tdbRendModelT (DB2_SIS).
//   TdbRendModelTexOfs (0x197308): 6 args (win, matrix, pass, modelPtr, texHead,
//     ofs). TdbTransTexAll(r0=win) -> win-based; WinAddDB2 (0x195e20, base).
//     ofs (param_6, sp+0x1c) is NEVER loaded in the body — a dead argument.
//
// The L4 sink is the shared Db2Command queue (db2Add) + the TxmTransPacket
// queue (txmTransAdd, via TdbTransTexAll) from tdb_render.h.
//
// Each port below is a thin, documented delegation to the already-ported,
// byte-exact tdbRendModelT core (tdb_render.h): tdbRendModelT(win, texWin,
// matrix, pass, modelPtr, texHead, systemTime, sysCount, variant) emits
// TdbTransTexAll(texWin, ...) + db2Add({win, matrix, data, pass, variant}).
// Mapping the original's (<winArg>) to tdbRendModelT's `texWin` param and the
// original's emit window to its `win` param reproduces each function exactly.

#pragma once
#include "tdb_render.h"  // ALMatrix, Db2Pair, datGetTag, tdbTransTexAll,
                         // tdbGetModelAddress, tdbRendModelT, DB2_*, db2Add,
                         // s_systemTime/s_sysCount, BindSystemTime/BindSysCount

namespace dgf {
namespace gfx {

// TdbRendModelSis (0x197140): the 5-arg textured Sis variant — win-based.
//   (win, matrix, pass, modelPtr, texHead) [+ systemTime/sysCount reparam].
//   TdbTransTexAll receives `win` (the same token as the emit window —
//   disassembly `mov r0, r7` with r7 = param_1); the emit is WinAddDB2_Sis
//   (0x195f34) -> DB2_SIS. Delegates to the tdbRendModelT core with
//   texWin = win (the win-based selection) and variant DB2_SIS.
inline void tdbRendModelSis(uint32_t win, const ALMatrix& matrix, int pass,
                            const void* modelPtr, const void* texHead,
                            int systemTime, int sysCount) {
    tdbRendModelT(win, win, matrix, pass, modelPtr, texHead, systemTime,
                  sysCount, DB2_SIS);
}

// TdbRendModelNorOffT (0x1971f4): the 6-arg textured NorOff variant —
//   texWin-based. (win, texWin, matrix, pass, modelPtr, texHead) [+
//   systemTime/sysCount reparam]. TdbTransTexAll receives `texWin` (a separate
//   texture window, disassembly `mov r0, r9` with r9 = param_2); the emit is
//   WinAddDB2_NorOff (0x195ed8) -> DB2_NOR_OFF. Delegates to the tdbRendModelT
//   core with the distinct texWin and variant DB2_NOR_OFF.
inline void tdbRendModelNorOffT(uint32_t win, uint32_t texWin,
                                const ALMatrix& matrix, int pass,
                                const void* modelPtr, const void* texHead,
                                int systemTime, int sysCount) {
    tdbRendModelT(win, texWin, matrix, pass, modelPtr, texHead, systemTime,
                  sysCount, DB2_NOR_OFF);
}

// TdbRendModelSisTT (0x1972ac): the 6-arg textured Sis variant — texWin-based.
//   (win, texWin, matrix, pass, modelPtr, texHead) [+ systemTime/sysCount
//   reparam]. TdbTransTexAll receives `texWin` (disassembly `mov r0, r9` with
//   r9 = param_2); the emit is WinAddDB2_Sis (0x195f34) -> DB2_SIS. This is a
//   BYTE-IDENTICAL duplicate of the already-ported TdbRendModelSisT (0x197250)
//   — the original compiler emitted the same core at two adjacent addresses
//   (0x197250 and 0x1972ac). Both map to the parameterized tdbRendModelT core
//   with variant DB2_SIS; this wrapper preserves the original's distinct
//   name/address 1:1.
inline void tdbRendModelSisTT(uint32_t win, uint32_t texWin,
                              const ALMatrix& matrix, int pass,
                              const void* modelPtr, const void* texHead,
                              int systemTime, int sysCount) {
    tdbRendModelT(win, texWin, matrix, pass, modelPtr, texHead, systemTime,
                  sysCount, DB2_SIS);
}

// TdbRendModelTexOfs (0x197308): the 6-arg textured base variant — win-based,
//   with a DEAD 6th argument. (win, matrix, pass, modelPtr, texHead, ofs) [+
//   systemTime/sysCount reparam]. TdbTransTexAll receives `win` (the same
//   token as the emit window, disassembly `mov r0, r7` with r7 = param_1); the
//   emit is WinAddDB2 (0x195e20, base) -> DB2_BASE. `ofs` (param_6, sp+0x1c)
//   is NEVER loaded in the body — the original's texture-offset argument is
//   unused (documented dead argument, kept in the signature to mirror the
//   6-arg original ABI). Delegates to the tdbRendModelT core with texWin = win
//   and variant DB2_BASE.
inline void tdbRendModelTexOfs(uint32_t win, const ALMatrix& matrix, int pass,
                               const void* modelPtr, const void* texHead,
                               int ofs, int systemTime, int sysCount) {
    (void)ofs;  // param_6 is a dead argument (never read in the original).
    tdbRendModelT(win, win, matrix, pass, modelPtr, texHead, systemTime,
                  sysCount, DB2_BASE);
}

}  // namespace gfx
}  // namespace dgf
