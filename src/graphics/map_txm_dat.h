// src/graphics/map_txm_dat.h — the byte-exact port of mapTxmDat (0x213f51),
// the _txm_dat texture-directory mapper. Gated on packMode == 1, it walks the
// stream's texture count, picks one TXM_HEAD per iteration (through the
// pointer array when packMode == 1, by 0x10-stride offset otherwise — and
// NULL when the index runs past entryCount), submits each through
// TxmAddTransPacket(getDefault2DWin(), t, texID0, texID1, 0), then
// tail-calls WinAddTexFlushF(getDefault2DWin()).
//
// Source of truth: Ghidra program `dgf` — mapTxmDat @ 0x213f51 (Thumb; the
// disassembly lists the entry at 0x213f50, 41 instructions, body to
// 0x213fb0). Raw disassembly (GROUND TRUTH) verified
// instruction-by-instruction:
//
//   00213f50: ldr r3, [r0,#0x14]      r3 = packMode (PRE-push ldr)
//   00213f52: push {r4,r5,r6,r7,lr}
//   00213f54: mov r6, r0              r6 = param_1
//   00213f56: sub sp, #0xc            12-byte local (the 5th call arg slot)
//   00213f58: cmp r3, #0x1            packMode == 1?
//   00213f5a: beq 0x00213f60           yes → continue
//   00213f5c: add sp, #0xc
//   00213f5e: pop {r4,r5,r6,r7,pc}     packMode != 1: RETURN (no flush!)
//   00213f60: ldr r3, [r0,#0x4]       r3 = streamHandle
//   00213f62: ldr r3, [r3,#0x4]       r3 = count = *(streamHandle + 0x4)
//   00213f64: cbz r3, 0x00213fa6      count == 0 → flush epilogue
//   00213f66: movs r3, #0x0           i = 0
//   00213f68: mov r5, r3              r5 = i (the loop cursor)
//   00213f6a: mov r7, r3              r7 = 0 (the 5th call arg, const)
//   00213f6c: ldr r2, [r6,#0x18]      r2 = entryCount (RE-READ each pass)
//   00213f6e: movs r4, #0x0           r4 = t = NULL (the default)
//   00213f70: cmp r2, r3              entryCount > i?
//   00213f72: bls 0x00213f86           entryCount <= i → t stays NULL
//   00213f74: ldr r2, [r6,#0x14]      r2 = packMode (RE-READ each pass)
//   00213f76: cmp r2, #0x1
//   00213f78: itete eq
//   00213f7a: ldr.eq  r2, [r6,#0x8]   packMode==1: r2 = headPtrArray
//   00213f7c: ldr.ne  r4, [r6,#0x10]  packMode!=1: r4 = headArray
//   00213f7e: ldr.eq.w r4, [r2,r3,lsl #0x2]  packMode==1: t = ptrArray[i]
//                                                        (4-BYTE elements)
//   00213f82: add.ne.w r4, r4, r3, lsl #0x4  packMode!=1: t = headArray +
//                                                        i*0x10 (TXM_HEAD
//                                                        stride)
//   00213f86: bl   0x001af228         r0 = getDefault2DWin()
//   00213f8a: ldrsh.w r2, [r4,#0x6]   r2 = (int16)t[+0x06]  UNCONDITIONAL —
//   00213f8e: mov   r1, r4            r1 = t                   (see Traps 2)
//   00213f90: ldrsh.w r3, [r4,#0xe]   r3 = (int16)t[+0x0e]  UNCONDITIONAL
//   00213f94: adds  r5, #0x1          i++  (BEFORE the call; the call args
//                                          do not use i)
//   00213f96: str   r7, [sp,#0x0]     5th arg = 0 (AAPCS stack slot)
//   00213f98: bl    0x001974c8         TxmAddTransPacket(win, t, id0, id1, 0)
//   00213f9c: ldr   r2, [r6,#0x4]     streamHandle (RE-READ each pass)
//   00213f9e: mov   r3, r5            i → r3 (the NEXT pass's t index)
//   00213fa0: ldr   r2, [r2,#0x4]     count (RE-READ each pass)
//   00213fa2: cmp   r5, r2            i < count? (UNSIGNED bcc)
//   00213fa4: bcc   0x00213f6c         yes → loop
// ── flush epilogue (reached by count == 0 AND loop exit) ──────────────────
//   00213fa6: bl    0x001af228         r0 = getDefault2DWin()
//   00213faa: add   sp, #0xc
//   00213fac: pop.w {r4,r5,r6,r7,lr}
//   00213fb0: b.w   0x0019637c         WinAddTexFlushF(win)  (TAIL)
//
// Decompiler (control flow identical; its NULL-deref is a misrender — the
// ldrsh pair is unconditional and the original would FAULT on a NULL t; see
// Traps):
//   if (packMode != 1) return;
//   count = *(*(p + 0x4) + 0x4);
//   if (count != 0)
//     do {
//       t = (entryCount > i) ? (packMode == 1
//               ? headPtrArray[i] : headArray + i)  // NULL otherwise
//                             : NULL;
//       TxmAddTransPacket(getDefault2DWin(), t, (i16)t[+6], (i16)t[+0xe], 0);
//       count = *(*(p + 0x4) + 0x4);               // re-read
//       i++;                                        // (actually before call)
//     } while (i < count);
//   WinAddTexFlushF(getDefault2DWin());
//
// ── The _txm_dat parameter record (32-bit offsets, verified) ───────────────
//   +0x00  (4 bytes, unused here)
//   +0x04  streamHandle  u32 ptr — its +0x4 word is the texture count;
//          BOTH words re-read every iteration
//   +0x08  headPtrArray  u32 ptr — packMode 1: array of TXM_HEAD* (4-byte
//          elements, `ldr [r2, r3, lsl #2]`)
//   +0x10  headArray     u32 ptr — packMode != 1: contiguous TXM_HEADs,
//          0x10-byte stride (`add r4, r4, r3, lsl #4`)
//   +0x14  packMode      u32 — 1 = pointer array; re-read every iteration
//   +0x18  entryCount    u32 — re-read every iteration; the index gate
//
//   The TXM_HEAD record is the shared 0x10-byte texture header (see
//   src/graphics/maptxm.h): texID0 i16 @ +0x06, state u8 @ +0x09,
//   texID1 i16 @ +0x0e. This port reads only texID0/texID1 (never state).
//
// ── Callee side-effects (verified) ─────────────────────────────────────────
//   getDefault2DWin @ 0x1af228:    () -> H_WIN* — called once per iteration
//     AND once more at the epilogue (two distinct call sites).
//   TxmAddTransPacket @ 0x1974c8: (H_WIN*, TXM_HEAD*, int texID0, int
//     texID1, 0) — the 5th arg is the constant 0 pushed on the stack
//     (r7, initialised to 0 at 0x213f6a).
//   WinAddTexFlushF @ 0x19637c:    (H_WIN*) — TAIL-called exactly once on
//     every packMode == 1 path (count == 0 included), NEVER on the
//     packMode != 1 early return.
//
// ── Traps ──────────────────────────────────────────────────────────────────
//  * The early return (packMode != 1) happens BEFORE any stream read — the
//    decompiler's `if (packMode == 1) { ... }` matches, but the flush is
//    INSIDE that gate: no WinAddTexFlushF when packMode != 1.
//  * The NULL-t case (i >= entryCount): the original still executes the two
//    UNCONDITIONAL ldrshs at 0x213f8a/0x213f90 — reading BSS 0x6/0x0xe,
//    which FAULTS on the target. It is unreachable for well-formed data
//    (count <= entryCount); the port hardens by passing 0/0 for both texIDs
//    when t is null (documented, not in the original).
//  * The per-iteration RE-READS (entryCount @ +0x18, packMode @ +0x14,
//    streamHandle @ +0x04 and the count) are part of the original's
//    operation sequence and are reproduced (they make a concurrent writer
//    observable per pass).
//  * i++ (0x213f94) happens BEFORE the TxmAddTransPacket call and the loop
//    condition compares the POST-increment i — the do-while shape: the body
//    always runs at least once (count > 0 is guaranteed by the cbz).
//  * The `str r7, [sp, #0]` at 0x213f96 is the AAPCS 5th-argument stack
//    slot (0); it is a real store in the original, not a decompiler
//    artifact.
//
// ── Porting conventions (matching maptxm.h / cursor2_move.h) ───────────────
//  * The original is a 32-bit ARM binary; the 32-bit offsets above are the
//    audit trail. The _txm_dat record is re-implemented 64-bit (struct
//    below); the host / test builds it and the port accesses fields via
//    struct MEMBERS.
//  * The three callees are SEAMS (bindable function pointers); an unbound
//    seam is skipped (the original always calls; the bindings are the
//    wiring).
//  * There are NO process-globals — every datum flows through param_1.
//  * The stub is `mapTxmDat(void*)`; the impl takes void* and casts to the
//    record (null param returns — hardening, the original would fault).
//
// ── UNBOUND in the host (not live render) ──────────────────────────────────
//  The stub dgf::mapTxmDat(void*) in native_ports.h:5270 stays no-op; at
//  integration a forwarder calls impl_mapTxmDat as-is (the signature
//  matches the stub: (void*)). The seams are bound there. Until then the
//  byte-exact test (tests/map_txm_dat_test.cpp) is the only consumer.

#pragma once

#include <cstddef>
#include <cstdint>

namespace dgf {

namespace map_txm_dat_detail {

// The _txm_dat record (64-bit re-implementation of the 32-bit layout above;
// the field SEMANTICS and original offsets are documented per field).
// Each pointer field is a fixed 8-byte slot (PtrSlot) so the layout is
// identical on 32-bit (4-byte ptr) and 64-bit (8-byte ptr) hosts: the
// original's 32-bit pointer word occupies an 8-byte DAT slot, and the
// packMode/entryCount offsets below it are stable across ABIs.
union PtrSlot {
    void* value;
    uint64_t raw;
};
struct TxmDat {
    uint32_t w0;           // +0x00 (unused here)
    uint32_t pad04;        // +0x04 (the 32-bit +0x04 pointer word's 64-bit hole)
    PtrSlot streamHandle;  // +0x08 (the +0x8 word holds the texture count)
    PtrSlot headPtrArray;  // +0x10 (packMode 1: TXM_HEAD* array)
    PtrSlot headArray;     // +0x18 (packMode != 1: contiguous TXM_HEADs)
    uint32_t packMode;     // +0x20 (1 = pointer array)
    uint32_t entryCount;   // +0x24
};
static_assert(sizeof(PtrSlot) == 8, "PtrSlot is a fixed 8-byte slot");
static_assert(offsetof(TxmDat, streamHandle) == 8, "streamHandle @+0x08");
static_assert(offsetof(TxmDat, headPtrArray) == 0x10, "headPtrArray @+0x10");
static_assert(offsetof(TxmDat, headArray) == 0x18, "headArray @+0x18");
static_assert(offsetof(TxmDat, packMode) == 0x20, "packMode @+0x20");
static_assert(offsetof(TxmDat, entryCount) == 0x24, "entryCount @+0x24");

// The TXM_HEAD texture record (the shared 0x10-byte layout, see maptxm.h);
// this port reads texID0/texID1 only.
struct TxdTex {
    uint8_t pad0[6];   // +0x00
    int16_t texID0;    // +0x06 (sign-extended to the 3rd call arg)
    uint8_t pad8;      // +0x08
    uint8_t state;     // +0x09 (NOT read or written by this port)
    uint8_t padA[4];   // +0x0a
    int16_t texID1;    // +0x0e (sign-extended to the 4th call arg)
};                    // sizeof == 0x10

// getDefault2DWin @ 0x1af228: () -> H_WIN*.
using GetDefault2DWinFn = void* (*)();
inline GetDefault2DWinFn s_getDefault2DWin = nullptr;
inline void bindGetDefault2DWin(GetDefault2DWinFn f) {
    s_getDefault2DWin = f;
}

// TxmAddTransPacket @ 0x1974c8: (H_WIN*, TXM_HEAD*, texID0, texID1, 0).
using TxdTxmAddTransPacketFn =
    void (*)(void* hwin, TxdTex* t, int texID0, int texID1, int fifth);
inline TxdTxmAddTransPacketFn s_txdTxmAddTransPacket = nullptr;
inline void bindTxdTxmAddTransPacket(TxdTxmAddTransPacketFn f) {
    s_txdTxmAddTransPacket = f;
}

// WinAddTexFlushF @ 0x19637c: (H_WIN*). Tail-called once per packMode==1
// path.
using TxdWinAddTexFlushFFn = void (*)(void* hwin);
inline TxdWinAddTexFlushFFn s_txdWinAddTexFlushF = nullptr;
inline void bindTxdWinAddTexFlushF(TxdWinAddTexFlushFFn f) {
    s_txdWinAddTexFlushF = f;
}

}  // namespace map_txm_dat_detail

// ── mapTxmDat (0x213f51) — the byte-exact port ────────────────────────────
// Signature matches the native_ports.h stub (void*).
inline void impl_mapTxmDat(void* param) {
    namespace tx = map_txm_dat_detail;
    if (!param) return;  // hardening (the original would fault)
    const auto* p = static_cast<const tx::TxmDat*>(param);

    // 00213f50/58/5a: packMode gate (the pre-push ldr reads +0x14).
    if (p->packMode != 1) return;  // no flush on this path (00213f5e pop)

    // 00213f60/62: count = *(*(streamHandle) + 0x4).
    // Hardening: a null streamHandle returns to the flush with count 0 —
    // the original would fault on the double deref.
    uint32_t count = 0;
    if (p->streamHandle.value)
        count = *reinterpret_cast<uint32_t*>(
            static_cast<uint8_t*>(p->streamHandle.value) + 0x4);

    // 00213f64: cbz — count == 0 skips straight to the flush.
    if (count != 0) {
        uint32_t i = 0;
        do {
            // 00213f6c: entryCount RE-READ each pass.
            const uint32_t entryCount = p->entryCount;
            // 00213f6e: t = NULL (the default when entryCount <= i).
            tx::TxdTex* t = nullptr;
            if (entryCount > i) {
                // 00213f74/76: packMode RE-READ each pass.
                if (p->packMode == 1) {
                    // 00213f7a/7e: t = headPtrArray[i] (4-byte elements).
                    // Hardening: a null array keeps t null (the original
                    // would fault).
                    const auto* arr =
                        static_cast<const tx::TxdTex* const*>(p->headPtrArray.value);
                    t = arr ? const_cast<tx::TxdTex*>(arr[i]) : nullptr;
                } else {
                    // 00213f7c/82: t = headArray + i*0x10 (the 0x10-byte
                    // TXM_HEAD stride; == headArray + i in record units).
                    t = p->headArray.value
                            ? reinterpret_cast<tx::TxdTex*>(
                                  static_cast<uint8_t*>(p->headArray.value) +
                                  static_cast<size_t>(i) * 0x10)
                            : nullptr;
                }
            }
            // 00213f86: bl getDefault2DWin — win (per iteration).
            void* win = tx::s_getDefault2DWin ? tx::s_getDefault2DWin()
                                              : nullptr;
            // 00213f8a/8e/90: (i16)t[+6], (i16)t[+0xe] — UNCONDITIONAL in
            // the original (a null t FAULTS there; Trap 2). The port
            // hardens a null t to 0/0.
            int texID0 = 0;
            int texID1 = 0;
            if (t) {
                texID0 = t->texID0;
                texID1 = t->texID1;
            }
            // 00213f94: i++ (before the call; the args do not use i).
            ++i;
            // 00213f96/98: TxmAddTransPacket(win, t, id0, id1, 0) — the 5th
            // arg is the constant 0 (the stack slot, r7 = 0).
            if (tx::s_txdTxmAddTransPacket)
                tx::s_txdTxmAddTransPacket(win, t, texID0, texID1, 0);
            // 00213f9c/a0/a2: count RE-READ each pass (both levels).
            count = p->streamHandle.value
                        ? *reinterpret_cast<uint32_t*>(
                              static_cast<uint8_t*>(p->streamHandle.value) + 0x4)
                        : 0;
        } while (i < count);  // 00213fa2/a4: unsigned bcc
    }

    // 00213fa6/fb0: WinAddTexFlushF(getDefault2DWin()) — UNCONDITIONAL on
    // every packMode == 1 path (count == 0 included), TAIL call.
    if (tx::s_txdWinAddTexFlushF) {
        void* win =
            tx::s_getDefault2DWin ? tx::s_getDefault2DWin() : nullptr;
        tx::s_txdWinAddTexFlushF(win);
    }
}

}  // namespace dgf
