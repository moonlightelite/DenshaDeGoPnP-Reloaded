// src/graphics/free_pdb_ctl.h — the byte-exact port of freePdbCtl (0x204e15),
// the whole-pool PDB teardown. It walks all 128 entries of the _ZL6pdbctl
// pool (base 0x6e2584, 0x30-byte stride, 0x1800 bytes) and, for every live
// entry (first word non-zero), cancels the entry's two queued CD files — the
// data file (fileID @ +0x14, out-slot @ +0x4) and the texture file (fileID
// @ +0x18, out-slot @ +0x8) — via CdCancelQueueFileByID, then clears the
// entry's +0x28 flag (the same in-use/ready flag openPdbID sets at claim
// time). After the pool walk it closes the texture window Htex (0x6e3d84)
// by value and nulls the global.
//
// The pool walk is INSTRUCTION-IDENTICAL to the first loop of initPdbCtl
// (0x204d6d, 51 instrs) — initPdbCtl = freePdbCtl + WinOpen(0x1f)/
// WinSetClearType/WinSetTEST/WinSetZBUF on the fresh Htex + the 128-slot
// word0 = slot-index (0..0x7f) re-initialisation.
//
// Source of truth: Ghidra program `dgf` — freePdbCtl @ 0x204e15 (Thumb
// label; the disassembly lists the entry at 0x204e14, 29 instructions, body
// to 0x204e6c, 88 bytes). Raw disassembly (GROUND TRUTH) verified
// instruction-by-instruction:
//
//   00204e14: push {r3,r4,r5,r6,r7,r8,r9,lr}
//   00204e18: movw r6, #0x2584  ┐
//   00204e1c: movt r6, #0x6e     │ r6 = 0x6e2584 (the pdbctl pool base)
//   00204e20: movs r4, #0x0      r4 = 0        (byte offset into the pool)
//   00204e22: mov r8, r4         r8 = 0        (the zero stored at +0x28)
//   00204e24: add.w r7, r6, #0x120   r7 = 0x6e26a4 (the pld cursor base)
//   00204e28: mov r9, r6         r9 = 0x6e2584 (reload alias for 00204e44)
// ┌─ 00204e2a: ldr r5, [r6,r4]        r5 = pool[r4] (the slot word)
// │  00204e2c: pld [r7,r4]            pld 0x6e26a4 + r4 — prefetch hint
// │  00204e30: adds r1, r5, #0x4      r1 = r5 + 4 (out-slot 1, pre-computed)
// │  00204e32: cbz r5, 0x00204e4c     if r5 == 0, skip the cancel block
// │  00204e34: ldr r0, [r5,#0x14]     r0 = *(slot + 0x14) (fileID1)
// │  00204e36: bl 0x001acca8          CdCancelQueueFileByID(fileID1, r5+4)
// │  00204e3a: ldr r0, [r5,#0x18]     r0 = *(slot + 0x18) (fileID2)
// │  00204e3c: add.w r1, r5, #0x8     r1 = r5 + 8 (out-slot 2)
// │  00204e40: bl 0x001acca8          CdCancelQueueFileByID(fileID2, r5+8)
// │  00204e44: ldr.w r3, r4, r9       r3 = pool[r4]  (RELOAD the slot word)
// │  00204e48: str.w r8, [r3,#0x28]   *(slot + 0x28) = 0
// │  00204e4c: adds r4, #0x30         r4 += 0x30
// │  00204e4e: cmp.w r4, #0x1800
// └  00204e52: bne 0x00204e2a         loop r4 = 0, 0x30, ..., 0x17d0 (128)
//   00204e54: movw r4, #0x367c  ┐
//   00204e58: movt r4, #0x6e     │ r4 = 0x6e367c
//   00204e5c: ldr.w r0, [r4,#0x708]   r0 = *(0x6e3d84) = Htex
//   00204e60: cbz r0, 0x00204e6c     if Htex == 0, done
//   00204e62: bl 0x00195b80          WinClose(Htex)   [BY VALUE]
//   00204e66: movs r3, #0x0
//   00204e68: str.w r3, [r4,#0x708]  Htex = 0
//   00204e6c: pop.w {r3,r4,r5,r6,r7,r8,r9,pc}
//
// Decompiler output (control flow identical to the disassembly above;
// HintPreloadData(i + 0x6e26a4) is the `pld`):
//
//   void freePdbCtl(void)
//   {
//     int i = 0;
//     do {
//       _pdbctl *s = *(_pdbctl **)&pdbctl[i];
//       HintPreloadData(i + 0x6e26a4);
//       if (s != 0) {
//         CdCancelQueueFileByID(s->fileID1, &s->dataPtr1);  // +0x14, &+0x4
//         CdCancelQueueFileByID(s->fileID2, &s->texDirPtr); // +0x18, &+0x8
//         *(s->reloaded + 0x28) = 0;                        // RE-READ, store
//       }
//       i += 0x30;
//     } while (i != 0x1800);
//     if (Htex != 0) { WinClose(Htex); Htex = 0; }
//   }
//
// ── The pdbctl pool layout (32-bit ARM, verified) ───────────────────────────
//   0x6e2584  _ZL6pdbctl — 128 entries of 0x30 bytes (6144 = 0x1800 bytes).
//   Slot i lives at 0x6e2584 + i*0x30; the slot word read here is its FIRST
//   word (offset +0x00). The entry itself is the 0x30-byte _pdbctl block
//   described in pdb_link.h (gfx::PdbCtl): texDirPtr @ +0x8, dataTag @ +0xc,
//   dataCount @ +0x1c, in-use flag @ +0x28, loadVariant @ +0x2c.
//
//   The first word's lifecycle (verified against the sibling functions):
//     initPdbCtl (0x204d6d) tail loop `str r3,[r2,#-0x30]` (r2 = 0x6e25b4,
//       r3 = 0..0x7f) stores the SLOT INDEX into word0 of every entry after
//       the (identical) free loop; slot 0's word0 is 0 — the same value the
//       cbz below treats as "dead".
//     openPdbID (0x204e71) claims a slot by setting word +0x28 = 1 (the
//       in-use flag) and +0x2c = the load variant, and returns the ENTRY
//       address (&pdbctl + i*0x30) as the _pdbctl*.
//     closePdb (0x204ebd, _pdbctl** form) releases a block by storing 0 into
//       its first word and nulling the caller's pointer.
//     In the live state freePdbCtl operates on, a non-zero slot word is
//       dereferenced as a _pdbctl* with the field layout below — i.e. the
//       loader that fills a slot points word0 at the 0x30-byte block whose
//       CD files it queued (the pool entry itself in the entry-address
//       convention; freePdb takes the same block as its parameter).
//
//   The _pdbctl fields freePdbCtl touches (32-bit offsets):
//     +0x00  word0    u32/ptr — the slot word: 0 = dead (skip); non-zero =
//                                _pdbctl* (deref'd below). READ + RE-READ.
//     +0x04  dataPtr1 ptr    — the data buffer pointer word; its ADDRESS is
//                               passed to CdCancelQueueFileByID (freed/
//                               nulled by the callee's XfreeN path)
//     +0x08  texDirPtr ptr   — the texture directory pointer word; its
//                               ADDRESS is passed to the 2nd call (also the
//                               texDirPtr field maptxm.h's __maptxm/
//                               __unmaptxm read at entry + 8)
//     +0x14  fileID1  u32   — the CD file ID of the data file (by VALUE)
//     +0x18  fileID2  u32   — the CD file ID of the texture file (by VALUE)
//     +0x28  inUseFlg u32   — the in-use/ready flag; STORED 0 here (the word
//                               openPdbID sets to 1 at claim time)
//
//   0x6e3d84  Htex — the H_WIN* texture window (0x6e367c + 0x708). Read ONCE
//                    by value, passed BY VALUE to WinClose, and stored 0 only
//                    on the non-null path (0x204e60 cbz skips the store).
//                    Same global __maptxm (maptxm.h) reads for
//                    TxmAddTransPacket/WinAddTexFlushF.
//
// ── Callee side-effects (verified against their disassembly) ────────────────
//   CdCancelQueueFileByID(uint file_id, void** out) @ 0x1acca8 (100 instrs):
//   walks _FileQueueTable (base 0x6ce5c0; _FileQueueNumber at +0x04; record
//   stride 0x28; file_id at +0x20; state at +0x24). On a matching record:
//   state 3 → mark cancel-pending (state 4), return -1; otherwise clear the
//   record, XfreeN the record buffer, and if *out != 0, *out = 0, return 1.
//   On no match: XfreeN(out) (frees + nulls *out), return 0. In EVERY path
//   *out ends up 0 when it was non-zero. The return value is IGNORED here
//   (no use of r0 after the bl). Documented in map_cancel.h.
//   WinClose(H_WIN* h) @ 0x195b80: removes h from the window list,
//   decrements _WindowNum, issues the DAL screen command when the window has
//   a screen id, and Xfree's the window struct. Called BY VALUE (the loaded
//   Htex word is r0, not &Htex) — the map_free.h HwinFar pattern.
//
// ── Porting conventions (matching map_free.h / map_cancel.h) ─────────────────
//  * The original is a 32-bit ARM binary; the 32-bit addresses above are the
//    audit trail. What is preserved byte-exactly is the BEHAVIOUR (control
//    flow + the exact sequence of operations and their arguments).
//  * CdCancelQueueFileByID and WinClose are STATIC functions: SEAMS —
//    bindable function pointers (the map_cancel.h / map_free.h pattern). The
//    host binds them to the real native_ports.h targets; the byte-exact test
//    binds recording fixtures. An unbound seam is skipped (the original
//    always calls; the bindings are the port's wiring).
//  * The pool and Htex are SEAMS: bindable slot pointers. The pool seam is
//    the 128-slot array — slot i is the slot word the original reads at
//    0x6e2584 + i*0x30. The slot word is a host pointer to the 0x30-byte
//    _pdbctl block (the host keeps the block's out-slots +0x4/+0x8 as
//    4-byte words and its fileIDs +0x14/+0x18 as u32, the map_cancel.h
//    32-bit-arena convention); token mapping of 32-bit pointers is the
//    integration owner's concern, not this port's.
//  * The `pld [0x6e26a4 + r4]` is a prefetch hint with no architectural
//    effect: omitted (the proc_intro_menu.h / sort_poly.h convention).
//  * The +0x28 store RE-READS the slot word from the pool (0x204e44) before
//    writing: the port reloads it too, so a slot that changed between the
//    read and the store is written at its new address exactly as the
//    original would.
//  * Hardening (not in the original, noted per site): a null pool seam /
//    null reloaded slot skips the store instead of faulting; the original
//    always dereferences.
//
// ── UNBOUND in the host (not live teardown) ─────────────────────────────────
//  The stub dgf::freePdbCtl() in native_ports.h:5076 is replaced by a
//  forwarder to impl_freePdbCtl at integration; the seams are bound there
//  (the real native_ports.h CdCancelQueueFileByID / WinClose, and the
//  session mirrors for the 0x6e2584 pool and the 0x6e3d84 Htex). Until then
//  the byte-exact test (tests/free_pdb_ctl_test.cpp) is the only consumer;
//  it supplies recording fixtures for every seam.
#pragma once

#include <cstdint>

namespace dgf {

namespace free_pdb_ctl_detail {

// ── Function seams (original addresses, exact call shapes) ──────────────────
// CdCancelQueueFileByID(uint file_id, void** out) @ 0x1acca8. Returns
// uint32_t (1 matched / 0 not / -1 loading-cancel); freePdbCtl discards it.
using CdCancelQueueFileByIDFn = uint32_t (*)(uint32_t file_id, void** out);
inline CdCancelQueueFileByIDFn s_cdCancelQueueFileByID = nullptr;  // 0x1acca8
inline void bindCdCancelQueueFileByID(CdCancelQueueFileByIDFn f) {
    s_cdCancelQueueFileByID = f;
}

// WinClose(H_WIN* h) @ 0x195b80 — the window handle is passed BY VALUE.
using WinCloseFn = void (*)(void*);
inline WinCloseFn s_winClose = nullptr;                    // 0x195b80
inline void bindWinClose(WinCloseFn f) { s_winClose = f; }

// ── Global-data seams (bindable slot pointers; 32-bit addresses in comments) ─
// 0x6e2584: the pdbctl pool — 128 slots; slot i is the slot word the
// original reads at 0x6e2584 + i*0x30 (a _pdbctl*, 0 = dead).
inline void** p_pdbPool = nullptr;                         // 0x6e2584
inline void bindPdbPool(void** p) { p_pdbPool = p; }

// 0x6e3d84: the Htex window handle (0x6e367c + 0x708).
inline void** p_hTex = nullptr;                            // 0x6e3d84
inline void bindHTex(void** p) { p_hTex = p; }

}  // namespace free_pdb_ctl_detail

// ── freePdbCtl (0x204e15) — the byte-exact port ─────────────────────────────
// The original's exact operation sequence: the 128-slot pool walk (per live
// slot: 2 CdCancelQueueFileByID calls with the exact register-derived
// arguments, then the +0x28 store through the RE-READ slot word) and the
// Htex close. No parameter: the original reads only process-globals.
inline void impl_freePdbCtl() {
    namespace fpc = free_pdb_ctl_detail;

    // 0x204e20-0x204e52: the pool walk. r4 = 0, 0x30, ..., 0x17d0
    // (cmp #0x1800) — 128 iterations, one per 0x30-byte pool entry.
    if (fpc::p_pdbPool != nullptr) {
        for (int i = 0; i < 0x1800 / 0x30; ++i) {
            // 00204e2a: ldr r5,[r6,r4] — the slot word.
            void* slot = fpc::p_pdbPool[i];
            // 00204e2c: pld [0x6e26a4 + r4] — prefetch hint, no
            // architectural effect; omitted.
            if (slot != nullptr) {
                auto* b = static_cast<uint32_t*>(slot);

                // 00204e30: adds r1,r5,#4 ; 00204e34: ldr r0,[r5,#0x14];
                // 00204e36: bl 0x1acca8 — CdCancelQueueFileByID(fileID1,
                // r5 + 4): the +0x14 word BY VALUE, the +0x4 slot ADDRESS.
                if (fpc::s_cdCancelQueueFileByID)
                    fpc::s_cdCancelQueueFileByID(b[0x14 / 4],
                                                 reinterpret_cast<void**>(
                                                     &b[0x4 / 4]));

                // 00204e3a: ldr r0,[r5,#0x18] ; 00204e3c: add.w r1,r5,#8;
                // 00204e40: bl 0x1acca8 — CdCancelQueueFileByID(fileID2,
                // r5 + 8).
                if (fpc::s_cdCancelQueueFileByID)
                    fpc::s_cdCancelQueueFileByID(b[0x18 / 4],
                                                 reinterpret_cast<void**>(
                                                     &b[0x8 / 4]));

                // 00204e44: ldr.w r3,r4,r9 — RE-READ the slot word from the
                // pool; 00204e48: str.w r8,[r3,#0x28] — *(slot + 0x28) = 0.
                void* reloaded = fpc::p_pdbPool[i];
                // Hardening: the original stores unconditionally (a slot
                // that changed to null mid-iteration would fault); the port
                // skips a null reload.
                if (reloaded != nullptr)
                    static_cast<uint32_t*>(reloaded)[0x28 / 4] = 0;
            }
        }
    }

    // 0x204e54-0x204e68: the Htex teardown.
    if (fpc::p_hTex != nullptr) {
        // 00204e5c: ldr.w r0,[r4,#0x708] (r4 = 0x6e367c) — Htex BY VALUE.
        void* h = *fpc::p_hTex;
        if (h != nullptr) {
            // 00204e62: bl 0x195b80 — WinClose(Htex).
            if (fpc::s_winClose) fpc::s_winClose(h);
            // 00204e66/00204e68: Htex = 0 (only on the non-null path —
            // the 0x204e60 cbz skips both the call and the store).
            *fpc::p_hTex = nullptr;
        }
    }
}

}  // namespace dgf
