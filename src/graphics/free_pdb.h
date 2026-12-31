// src/graphics/free_pdb.h — the byte-exact port of freePdb (0x2055d5), the
// single _pdbctl teardown: it cancels the two queued CD files of one _pdbctl
// block — the data file (fileID1 @ +0x14, out-slot dataPtr1 @ +0x4) and the
// texture-direction file (fileID2 @ +0x18, out-slot texDirPtr @ +0x8) — via
// CdCancelQueueFileByID, in that order.
//
// Source of truth: Ghidra program `dgf` — freePdb @ 0x2055d5 (Thumb label;
// the disassembly lists the entry at 0x2055d4, 9 instructions, body to
// 0x2055ea, 22 bytes). Raw disassembly (GROUND TRUTH) verified
// instruction-by-instruction:
//
//   002055d4: push {r4,lr}
//   002055d6: mov r4, r0          r4 = param (_pdbctl*)
//   002055d8: adds r1, r4, #0x4   r1 = r4 + 4   (out-slot 1, computed FIRST)
//   002055da: ldr r0, [r0,#0x14]  r0 = *(r4 + 0x14)  (fileID1)
//   002055dc: bl 0x001acca8       CdCancelQueueFileByID(fileID1, r4+4)
//   002055e0: ldr r0, [r4,#0x18]  r0 = *(r4 + 0x18)  (fileID2)
//   002055e2: add.w r1, r4, #0x8  r1 = r4 + 8   (out-slot 2)
//   002055e6: pop.w {r4,lr}
//   002055ea: b.w 0x001acca8      CdCancelQueueFileByID(fileID2, r4+8)  [TAIL]
//
// Decompiler output (control flow identical to the disassembly above):
//
//   void freePdb(_pdbctl *param_1)
//   {
//     CdCancelQueueFileByID(param_1->fileID1, &param_1->dataPtr1);  // +0x14, &+0x4
//     CdCancelQueueFileByID(param_1->fileID2, &param_1->texDirPtr); // +0x18, &+0x8
//   }
//
// ── The _pdbctl fields touched (32-bit ARM offsets) ─────────────────────────
// The block is the 0x30-byte _pdbctl described in pdb_link.h (gfx::PdbCtl):
// texDirPtr @ +0x8, dataTag @ +0xc, dataCount @ +0x1c, loadVariant @ +0x2c.
// freePdb additionally reads two fields pdb_link.h leaves as padding — the
// two CD file IDs — and hands XfreeN-reachable out-slots at +0x4 and +0x8:
//
//   +0x04  dataPtr1   ptr  — the data buffer pointer word; its ADDRESS is
//                            passed to CdCancelQueueFileByID (which XfreeN's
//                            / nulls it on the no-match path)
//   +0x08  texDirPtr  ptr  — the texture-direction table pointer word; its
//                            ADDRESS is passed to the 2nd call
//   +0x14  fileID1    u32  — the CD file ID of the data file (by VALUE)
//   +0x18  fileID2    u32  — the CD file ID of the texture-direction file
//
// ── Callee side-effects (verified against the 0x1acca8 disassembly) ──────────
//   CdCancelQueueFileByID(uint file_id, void** out) @ 0x1acca8 (100 instrs):
//   walks _FileQueueTable (base 0x6ce5c0; _FileQueueNumber at +0x04; record
//   stride 0x28; file_id at +0x20; state at +0x24). On a matching record:
//   state 3 → mark cancel-pending (state 4), *out is untouched, return -1;
//   otherwise clear the record (state 0), XfreeN the record buffer, and if
//   *out != 0, *out = 0, return 1. On no match: XfreeN(out) (frees + nulls
//   *out), return 0. In EVERY path *out ends up 0 when it was non-zero.
//   freePdb IGNORES the return value (no use of r0 between the bl and the
//   tail b.w). Documented in detail by src/graphics/map_cancel.h.
//
// ── Porting conventions (matching map_free.h / map_cancel.h) ─────────────────
//  * The original is a 32-bit ARM binary; the 32-bit addresses above are the
//    audit trail. What is preserved byte-exactly is the BEHAVIOUR (control
//    flow + the exact sequence of operations and their arguments).
//  * CdCancelQueueFileByID is a STATIC function: a SEAM — a bindable function
//    pointer (the map_cancel.h pattern). The host binds it to the real
//    native_ports.h target; the byte-exact test binds a recording fixture. An
//    unbound seam is skipped (the original always calls; the bindings are the
//    port's wiring).
//  * The _pdbctl block arrives as the PARAMETER (void*): there are no
//    process-globals to seam here — the slot pointers (+0x4, +0x8) are
//    computed from the parameter, exactly as the original computes r1 =
//    r4 + 4 / r4 + 8.
//  * The out-slots (+0x4, +0x8) hold 32-bit pointers in the original; the
//    host passes the host mirror addresses instead (the map_cancel.h
//    convention) — the seam argument is "the address of the +0x4/+0x8 word".
//  * Hardening (not in the original, noted): a null parameter skips both
//    calls instead of faulting; the original always dereferences.
//
// ── UNBOUND in the host (not live teardown) ─────────────────────────────────
//  The stub dgf::freePdb(void*) in native_ports.h:1640 is replaced by a
//  forwarder to impl_freePdb at integration; the seam is bound there (the
//  real native_ports.h CdCancelQueueFileByID). Until then the byte-exact
//  test (tests/free_pdb_test.cpp) is the only consumer; it supplies a
//  recording fixture for the seam.
#pragma once

#include <cstdint>

namespace dgf {

namespace free_pdb_detail {

// ── Function seam (original address, exact call shape) ──────────────────────
// CdCancelQueueFileByID(uint file_id, void** out) @ 0x1acca8. Returns
// uint32_t (1 matched / 0 not / -1 loading-cancel); freePdb discards it.
using CdCancelQueueFileByIDFn = uint32_t (*)(uint32_t file_id, void** out);
inline CdCancelQueueFileByIDFn s_cdCancelQueueFileByID = nullptr;  // 0x1acca8
inline void bindCdCancelQueueFileByID(CdCancelQueueFileByIDFn f) {
    s_cdCancelQueueFileByID = f;
}

}  // namespace free_pdb_detail

// ── freePdb (0x2055d5) — the byte-exact port ────────────────────────────────
// The two operations in the ORIGINAL's order. The _pdbctl block arrives as
// the parameter (r4); the two out-slot addresses are computed from it, and
// the two file-ID words are read by VALUE at +0x14 / +0x18.
inline void impl_freePdb(void* pdb) {
    namespace fp = free_pdb_detail;

    // Hardening: the original always dereferences r4 (0x2055da ldr
    // [r0,#0x14]); a null parameter would fault. The port skips instead.
    if (pdb == nullptr) return;

    auto* p = static_cast<uint32_t*>(pdb);

    // 002055d8: adds r1,r4,#0x4 — r1 = r4 + 4 (the dataPtr1 slot ADDRESS).
    // 002055da: ldr r0,[r0,#0x14] — r0 = *(r4 + 0x14) (fileID1, BY VALUE).
    // 002055dc: bl 0x1acca8 — CdCancelQueueFileByID(fileID1, r4 + 4).
    if (fp::s_cdCancelQueueFileByID)
        fp::s_cdCancelQueueFileByID(p[0x14 / 4],
                                    reinterpret_cast<void**>(&p[0x4 / 4]));

    // 002055e0: ldr r0,[r4,#0x18] — r0 = *(r4 + 0x18) (fileID2, BY VALUE).
    // 002055e2: add.w r1,r4,#0x8 — r1 = r4 + 8 (the texDirPtr slot ADDRESS).
    // 002055ea: b.w 0x1acca8 — CdCancelQueueFileByID(fileID2, r4 + 8) [TAIL].
    if (fp::s_cdCancelQueueFileByID)
        fp::s_cdCancelQueueFileByID(p[0x18 / 4],
                                    reinterpret_cast<void**>(&p[0x8 / 4]));
}

}  // namespace dgf
