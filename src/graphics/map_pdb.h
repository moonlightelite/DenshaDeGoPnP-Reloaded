// src/graphics/map_pdb.h — the byte-exact port of mapPdb (0x205511), the
// CD-read-completion mapper that attaches loaded DAT data to a _pdbctl
// slot. Gated on the slot's ready-flag word (+0x28 != 0), it:
//   * zeroes the slot's load-callback word (+0x24) — ALWAYS, before any
//     branch;
//   * TEX branch (param_3 != 0): stores param_3 into +0x8 and its
//     DatGetTag into +0x10, then re-maps the slot's texture directory
//     EXACTLY like __maptxm (pool slot's +0x8 DAT record → DatGetTag →
//     count → per-texture TxmAddTransPacket + state byte 0x80 →
//     WinAddTexFlushF(Htex));
//   * DATA branch (param_2 != 0): stores param_2 into +0x4 and its
//     DatGetTag into +0xc, then — through the POOL slot addressed by the
//     slot's index word (+0x0) — records the DAT count into dataCount
//     (+0x1c), calls PdbMapping(dataPtr), calls the pool slot's
//     load-callback (+0x24, if non-null) with the slot's own address, and
//     writes 2 into +0x28.
// The original RETURNS param_1 (or 0 when not ready); the stub is void, so
// the return value is dropped.
//
// Source of truth: Ghidra program `dgf` — mapPdb @ 0x205511 (Thumb; the
// disassembly lists the entry at 0x205510, 70 instructions, body to
// 0x2055d0). Raw disassembly (GROUND TRUTH) verified
// instruction-by-instruction:
//
//   00205510: push {r4,r5,r6,r7,r8,r9,r10,r11,lr}
//   00205514: mov  r7, r0              r7 = param_1 (_pdbctl*)
//   00205516: ldr  r0, [r0,#0x28]      r0 = readyFlag = *(param_1 + 0x28)
//   00205518: sub  sp, #0x14           20-byte locals
//   0020551a: str  r1, [sp,#0xc]       param_2 saved to the stack (kept
//                                       clear of the register pressure)
//   0020551c: cmp  r0, #0x0
//   0020551e: beq  0x002055ce          readyFlag == 0 → return (0)
//   00205520: mov.w r9, #0x0           r9 = 0
//   00205524: str.w r9, [r7,#0x24]     *(param_1 + 0x24) = 0  (loadCallback
//                                       ZEROED — unconditional, BEFORE the
//                                       param_3 gate)
//   00205528: cbz  r2, 0x00205594      param_3 == 0 → skip the TEX branch
// ── TEX branch (param_3 != 0) ─────────────────────────────────────────────
//   0020552a: str  r2, [r7,#0x8]       *(param_1 + 0x8) = param_3 (texDirPtr)
//   0020552c: mov  r0, r2
//   0020552e: bl   0x001b1d90          r0 = DatGetTag(param_3)
//   00205532: ldr  r1, [r7,#0x0]       r1 = slotIndex = *(param_1 + 0x0)
//   00205534: movw r3, #0x2584  ┐
//   00205538: movt r3, #0x6e    ┘ r3 = 0x6e2584 (the pdbctl POOL base)
//   0020553c: movw r2, #0x367c  ┐
//   00205542: movt r2, #0x6e    │ r2 = 0x6e367c
//   00205540: str  r0, [r7,#0x10]      *(param_1 + 0x10) = DatGetTag(param_3)
//                                       (texDirTag)
//   00205546: ldr.w r5, [r2,#0x708]    r5 = *(0x6e367c + 0x708) =
//                                       *(0x6e3d84) = Htex  (the Htex global
//                                       is read at this indirect site)
//   0020554a: mov  r11, r9             r11 = 0 (the loop counter)
//   0020554c: add.w r1, r1, r1, lsl #0x1  r1 = slotIndex * 3
//   00205550: mov.w r10, #0x80         r10 = 0x80 (the state byte)
//   00205554: add.w r3, r3, r1, lsl #0x4  r3 = 0x6e2584 + slotIndex*0x30
//                                       (the POOL slot, RE-COMPUTED from the
//                                       index — not assumed == param_1)
//   00205558: ldr  r4, [r3,#0x8]       r4 = piVar = *(poolSlot + 0x8)
//   0020555a: mov  r0, r4
//   0020555c: bl   0x001b1d90          r0 = tag = DatGetTag(piVar)
//   00205560: ldr  r6, [r4,#0x4]       r6 = count = piVar[1] = *(piVar + 4)
//   00205562: mov  r8, r0              r8 = tag
//   00205564: mov  r3, r9              r3 = 0 (loop index)
//   00205566: cbz  r6, 0x0020558e      count == 0 → skip the loop
//   ┌─ 00205568: ldr.w r4, [r8,r3,lsl #0x3]   r4 = t = *(tag + i*8)
//   │  0020556c: add.w r11, r11, #0x1         i++ (BEFORE the call)
//   │  00205570: mov   r0, r5                 1st arg = Htex
//   │  00205572: ldrsh.w r3, [r4,#0xe]        4th arg = (int16)t[+0x0e]
//   │  00205576: mov   r1, r4                 2nd arg = t
//   │  00205578: ldrsh.w r2, [r4,#0x6]        3rd arg = (int16)t[+0x06]
//   │  0020557c: str.w r9, [sp,#0x0]          5th arg = 0 (AAPCS stack slot)
//   │  00205580: bl    0x001974c8              TxmAddTransPacket(Htex,t,id0,id1,0)
//   │  00205584: cmp   r11, r6                  i == count?
//   │  00205586: strb.w r10, [r4,#0x9]          t[+0x09] = 0x80  (AFTER the call)
//   │  0020558a: mov   r3, r11                  i → r3
//   └  0020558c: bne   0x00205568               loop while i != count
//   0020558e: mov  r0, r5
//   00205590: bl   0x0019637c                  WinAddTexFlushF(Htex) (plain
//                                               bl here — NOT a tail call)
// ── DATA branch (param_2 != 0) ─────────────────────────────────────────────
//   00205594: ldr  r3, [sp,#0xc]       r3 = param_2 (from the stack local)
//   00205596: mov  r0, r7              r0 = param_1 (the return value)
//   00205598: cbz  r3, 0x002055ce      param_2 == 0 → epilogue
//   0020559a: str  r3, [r7,#0x4]       *(param_1 + 0x4) = param_2 (dataPtr1)
//   0020559c: mov  r0, r3
//   0020559e: bl   0x001b1d90          r0 = dataTag = DatGetTag(param_2)
//   002055a2: ldr  r4, [r7,#0x0]       r4 = slotIndex (RE-READ from param_1)
//   002055a4: movw r3, #0x2584  ┐
//   002055a8: movt r3, #0x6e    ┘ r3 = 0x6e2584
//   002055ac: str  r0, [r7,#0xc]       *(param_1 + 0xc) = dataTag
//   002055ae: add.w r4, r4, r4, lsl #0x1   r4 = slotIndex * 3
//   002055b2: add.w r4, r3, r4, lsl #0x4   r4 = 0x6e2584 + slotIndex*0x30
//                                       (the POOL slot RE-COMPUTED)
//   002055b6: ldr  r0, [r4,#0x4]       r0 = *(poolSlot + 0x4) — the POOL's
//                                       dataPtr1 (re-read AFTER the param_1
//                                       store; equal under the invariant
//                                       param_1 == &pool[slotIndex])
//   002055b8: ldr  r3, [r0,#0x4]       r3 = count = *(poolDataPtr1 + 4)
//   002055ba: str  r3, [r4,#0x1c]      *(poolSlot + 0x1c) = count (dataCount)
//   002055bc: bl   0x00203110          PdbMapping(r0) — the pool's dataPtr1
//   002055c0: ldr  r3, [r4,#0x24]      r3 = *(poolSlot + 0x24) — the POOL's
//                                       loadCallback (zeroed at the top via
//                                       param_1; under the invariant this
//                                       reads back 0 — the "structurally
//                                       unable to fire" puzzle; a NON-pool
//                                       param_1 lets a stale callback fire)
//   002055c2: cbz  r3, 0x002055c8
//   002055c4: mov  r0, r4              1st arg = the POOL slot address
//   002055c6: blx  r3                  loadCallback(poolSlot)
//   002055c8: mov  r0, r7              r0 = param_1 (the return value)
//   002055ca: movs r3, #0x2
//   002055cc: str  r3, [r4,#0x28]      *(poolSlot + 0x28) = 2  (the SAME
//                                       word that was the ready-flag GATE at
//                                       entry — set to 2 on exit)
// ── epilogue ───────────────────────────────────────────────────────────────
//   002055ce: add  sp, #0x14
//   002055d0: pop.w {r4,r5,r6,r7,r8,r9,r10,r11,pc}   r0 = param_1 or 0
//
// ── Process-global layout (32-bit ARM, verified) ───────────────────────────
//   0x6e2584  the pdbctl POOL — the slot array (0x30-byte slots in the
//             original). Slot i is at 0x6e2584 + i*0x30. This port indexes a
//             host-width mirror with the SAME index arithmetic (the host
//             stride is sizeof(PdbCtlMap) instead of 0x30 — see the porting
//             conventions). The pool is what __maptxm/__unmaptxm index as
//             the "pdbctl pool" (0x6e258c + i*0x30 = the +0x8 word here).
//   0x6e3d84  Htex        — the H_WIN* texture window, BY VALUE. Read ONCE
//             in the TEX branch (at the indirect site 0x6e367c+0x708) and
//             never written.
//
//   The _pdbctl slot (32-bit offsets; the host re-implementation below):
//     +0x00  slotIndex   u32 — the pool index (drives BOTH poolSlot
//             computations; re-read in the DATA branch)
//     +0x04  dataPtr1    u32 ptr — the data DAT record (= param_2)
//     +0x08  texDirPtr   u32 ptr — the texture-directory DAT record
//             (= param_3)
//     +0x0c  dataTag     u32 ptr — DatGetTag(dataPtr1)
//     +0x10  texDirTag   u32 ptr — DatGetTag(texDirPtr)
//     +0x14  (8 bytes, untouched here)
//     +0x1c  dataCount   u32 — set to *(dataPtr1 + 4) in the DATA branch
//     +0x20  (4 bytes, untouched here)
//     +0x24  loadCallback u32 code ptr — ZEROED at entry; RE-READ (through
//             the pool) and blx'd in the DATA branch
//     +0x28  stateFlag   u32 — the ready-flag GATE at entry (!= 0), set to
//             2 in the DATA branch (dual-role word; pdb_link.h's PdbCtl
//             treats +0x28 as reserved and +0x2c as loadVariant)
//
//   The DAT record (piVar / dataPtr1; the same 2-word layout __maptxm uses):
//     +0x00  w0    (passed whole to DatGetTag)
//     +0x04  count u32
//   DatGetTag @ 0x1b1d90 returns param + 2 words (the directory base).
//
//   The TXM_HEAD texture record is the shared 0x10-byte layout (see
//   maptxm.h): texID0 i16 @ +0x06, state u8 @ +0x09, texID1 i16 @ +0x0e.
//
// ── Callee side-effects (verified) ─────────────────────────────────────────
//   DatGetTag @ 0x1b1d90:   (DAT record) -> the directory base — 3 call
//     sites: texDir (param_3), the pool's texDir record (piVar), and data
//     (param_2).
//   TxmAddTransPacket @ 0x1974c8: (Htex, TXM_HEAD*, texID0, texID1, 0) —
//     the TEX-branch loop only.
//   WinAddTexFlushF @ 0x19637c: (Htex) — the TEX branch only (plain bl,
//     NOT a tail call — the DATA branch follows).
//   PdbMapping @ 0x203110:  (DAT record) — the DATA branch only, with the
//     POOL's dataPtr1 (re-read at 0x2055b6).
//   loadCallback (data, not a fixed address): blx through poolSlot+0x24,
//     arg = the pool slot's own address.
//
// ── Traps ──────────────────────────────────────────────────────────────────
//  * The ready-flag gate (+0x28) and the exit store (+0x28 = 2) are the SAME
//    word. Under the invariant param_1 == &pool[slotIndex] (every traced
//    call site), the entry reads the slot's current flag and the exit
//    overwrites it with 2.
//  * The loadCallback zero (param_1+0x24) and the loadCallback read
//    (poolSlot+0x24) are on (under the invariant) the same word: zeroed
//    first, read back later → 0 → the callback NEVER fires through a
//    pool-mapped param_1. The port keeps both operations faithfully, so a
//    NON-pool param_1 (pool mirror bound, param_1 a separate block) lets a
//    stale pool callback fire — exactly as the original would.
//  * The DATA branch's PdbMapping argument and count source are the POOL's
//    +0x4 word (re-read at 0x2055b6), NOT param_2 directly — under the
//    invariant the two coincide (the store at 0x20559a lands in the same
//    word the read sees).
//  * param_2 is kept in a STACK local (str r1,[sp,#0xc] / ldr r3,[sp,#0xc])
//    across the TEX branch — reproduced as a plain parameter read at the
//    branch point (no observable difference).
//  * The Htex global is read through 0x6e367c + 0x708 (a literal-pool
//    indirection) — the effective address is 0x6e3d84, the same Htex the
//    __maptxm port reads directly.
//
// ── Porting conventions (matching maptxm.h / cursor2_move.h) ───────────────
//  * The original is a 32-bit ARM binary; the 32-bit addresses above are the
//    audit trail. What is preserved byte-exactly is the BEHAVIOUR: the exact
//    sequence of operations and their arguments, in the original's order.
//    The _pdbctl slot is re-implemented 64-bit (PdbCtlMap below): the host
//    / test build blocks of it and the pool is a host-width ARRAY of them
//    (stride sizeof(PdbCtlMap), the original's 0x30 stride scaled to the
//    host pointer width) indexed by slotIndex.
//  * The fixed callees are SEAMS (bindable function pointers); an unbound
//    seam is skipped. The loadCallback is DATA (a pointer inside the slot)
//    and is invoked directly — the host struct carries a real host-width
//    function pointer in the +0x24 position.
//  * The pool and Htex are SEAMS: file-static inline slot pointers. An
//    unbound pool skips only the pool-addressed operations (the param_1
//    stores still happen — the original's own block stores are independent
//    of the pool lookup).
//  * Null DAT records (piVar / dataPtr1): the original would fault on the
//    count deref; the port hardens to count 0 (no loop / PdbMapping(null)).
//
// ── UNBOUND in the host (not live render) ──────────────────────────────────
//  The stub dgf::mapPdb(void*, void*, void*) in native_ports.h:6451 stays
//  no-op; at integration a forwarder calls impl_mapPdb as-is (the signature
//  matches the stub). The seams are bound there (the pool mirror, the Htex
//  mirror, DatGetTag + TxmAddTransPacket + WinAddTexFlushF + PdbMapping).
//  Until then the byte-exact test (tests/map_pdb_test.cpp) is the only
//  consumer.

#pragma once

#include <cstddef>
#include <cstdint>

namespace dgf {

namespace map_pdb_detail {

// The _pdbctl slot — 64-bit re-implementation of the 32-bit layout above
// (original offsets documented per field).
struct PdbCtlMap {
    uint32_t slotIndex;    // +0x00 (drives the poolSlot computations)
    uint32_t pad04;        // 64-bit hole for the 32-bit +0x04 pointer word
    void* dataPtr1;        // +0x04 (the data DAT record; = param_2)
    void* texDirPtr;       // +0x08 (the texture-dir DAT record; = param_3)
    void* dataTag;         // +0x0c (DatGetTag(dataPtr1))
    void* texDirTag;       // +0x10 (DatGetTag(texDirPtr))
    uint32_t pad14[2];     // +0x14..+0x1b (untouched here)
    uint32_t dataCount;    // +0x1c (set to *(dataPtr1 + 4))
    uint32_t pad20;        // +0x20 (untouched here)
    void (*loadCallback)(PdbCtlMap*);  // +0x24 (zeroed at entry; blx'd in
                                        //  the DATA branch through the pool)
    uint32_t stateFlag;    // +0x28 (ready-flag gate at entry; set to 2 in
                            //  the DATA branch — dual-role word)
    uint32_t pad2c;        // +0x2c (untouched here)
};

// The DAT record (the 2-word layout __maptxm uses): w0 + count.
inline uint32_t datRecCount(void* rec) {
    // *(rec + 0x4); the original would fault on a null rec — hardened to 0.
    return rec ? *reinterpret_cast<uint32_t*>(
                     static_cast<uint8_t*>(rec) + 0x4)
               : 0;
}

// The TXM_HEAD texture record (the shared 0x10-byte layout, see maptxm.h).
struct MpdTex {
    uint8_t pad0[6];   // +0x00
    int16_t texID0;    // +0x06 (sign-extended to the 3rd call arg)
    uint8_t pad8;      // +0x08
    uint8_t state;     // +0x09 (set to 0x80 by the TEX-branch loop)
    uint8_t padA[4];   // +0x0a
    int16_t texID1;    // +0x0e (sign-extended to the 4th call arg)
};                    // sizeof == 0x10

// ── Global-data seams ──────────────────────────────────────────────────────
// 0x6e2584: the pdbctl POOL base. Original stride 0x30; host stride
// sizeof(PdbCtlMap) (the index arithmetic is identical).
inline PdbCtlMap* p_mapPdbPool = nullptr;
inline void bindMapPdbPool(PdbCtlMap* p) { p_mapPdbPool = p; }

// 0x6e3d84: the Htex global slot (holds the H_WIN* BY VALUE).
inline void** p_hTex = nullptr;
inline void bindHTex(void** slot) { p_hTex = slot; }

// DatGetTag @ 0x1b1d90: (DAT record) -> the directory base.
using DatGetTagFn = void* (*)(void* datRec);
inline DatGetTagFn s_datGetTag = nullptr;
inline void bindDatGetTag(DatGetTagFn f) { s_datGetTag = f; }

// TxmAddTransPacket @ 0x1974c8: (Htex, TXM_HEAD*, texID0, texID1, 0).
using MpdTxmAddTransPacketFn =
    void (*)(void* htex, MpdTex* t, int texID0, int texID1, int fifth);
inline MpdTxmAddTransPacketFn s_mpdTxmAddTransPacket = nullptr;
inline void bindMpdTxmAddTransPacket(MpdTxmAddTransPacketFn f) {
    s_mpdTxmAddTransPacket = f;
}

// WinAddTexFlushF @ 0x19637c: (Htex).
using MpdWinAddTexFlushFFn = void (*)(void* htex);
inline MpdWinAddTexFlushFFn s_mpdWinAddTexFlushF = nullptr;
inline void bindMpdWinAddTexFlushF(MpdWinAddTexFlushFFn f) {
    s_mpdWinAddTexFlushF = f;
}

// PdbMapping @ 0x203110: (DAT record).
using PdbMappingFn = void (*)(void* datRec);
inline PdbMappingFn s_pdbMapping = nullptr;
inline void bindPdbMapping(PdbMappingFn f) { s_pdbMapping = f; }

}  // namespace map_pdb_detail

// ── mapPdb (0x205511) — the byte-exact port ───────────────────────────────
// Signature matches the native_ports.h stub (void*, void*, void*):
// (slot, dataPtr, texDirPtr). The original returns param_1 (or 0); the stub
// is void, so the return value is dropped.
inline void impl_mapPdb(void* param1, void* param2, void* param3) {
    namespace mp = map_pdb_detail;
    if (!param1) return;  // hardening (the original would fault)
    auto* slot1 = static_cast<mp::PdbCtlMap*>(param1);

    // 00205516/1c/1e: the ready-flag gate (the u32 at +0x28, SIGNED-ness is
    // irrelevant: the gate is a plain != 0 compare).
    if (slot1->stateFlag == 0) return;

    // 00205520/24: str #0, [r7, #0x24] — loadCallback ZEROED (unconditional,
    // before the param_3 gate).
    slot1->loadCallback = nullptr;

    // ── TEX branch (00205528: cbz r2 — param_3 != 0) ──────────────────────
    if (param3 != nullptr) {
        // 0020552a: *(param_1 + 0x8) = param_3 (texDirPtr).
        slot1->texDirPtr = param3;
        // 0020552c/2e: texDirTag = DatGetTag(param_3).
        void* tag3 = mp::s_datGetTag ? mp::s_datGetTag(param3) : nullptr;
        // 00205532: slotIndex (read before the +0x10 store in the disasm;
        // independent of it).
        const uint32_t idx = slot1->slotIndex;
        // 00205540: *(param_1 + 0x10) = tag3 (texDirTag).
        slot1->texDirTag = tag3;

        if (mp::p_mapPdbPool) {
            // 0020554c/54: poolSlot = pool + slotIndex*0x30 (host:
            // pool[slotIndex]).
            mp::PdbCtlMap& ps = mp::p_mapPdbPool[idx];
            // 00205546: Htex = *(0x6e3d84) — read ONCE (after the stores).
            void* htex = mp::p_hTex ? *mp::p_hTex : nullptr;
            // 00205558: piVar = *(poolSlot + 0x8) — the pool's texDirPtr.
            void* piVar = ps.texDirPtr;
            // 0020555a/5c: tag = DatGetTag(piVar).
            void* tag = mp::s_datGetTag ? mp::s_datGetTag(piVar) : nullptr;
            // 00205560: count = piVar[1] = *(piVar + 4).
            const uint32_t count = mp::datRecCount(piVar);

            // 00205566: cbz — the texture loop (skipped when count == 0).
            if (tag != nullptr && count != 0) {
                for (uint32_t i = 0; i < count; ++i) {
                    // 00205568: t = *(tag + i*8).
                    mp::MpdTex* t =
                        *(mp::MpdTex**)(static_cast<uint8_t*>(tag) + i * 8);
                    // 00205570/72/76/78/7c/80: TxmAddTransPacket(Htex, t,
                    // (i16)t[+6], (i16)t[+0xe], 0).
                    if (mp::s_mpdTxmAddTransPacket)
                        mp::s_mpdTxmAddTransPacket(
                            htex, t, static_cast<int>(t->texID0),
                            static_cast<int>(t->texID1), 0);
                    // 00205586: strb 0x80, [t, #0x9] (AFTER the call).
                    t->state = 0x80;
                }
            }
            // 0020558e/90: WinAddTexFlushF(Htex) — UNCONDITIONAL in the TEX
            // branch (count == 0 included), a plain bl (the DATA branch
            // follows).
            if (mp::s_mpdWinAddTexFlushF) mp::s_mpdWinAddTexFlushF(htex);
        }
    }

    // ── DATA branch (00205594/98: param_2 != 0) ───────────────────────────
    if (param2 != nullptr) {
        // 0020559a: *(param_1 + 0x4) = param_2 (dataPtr1).
        slot1->dataPtr1 = param2;
        // 0020559c/9e: dataTag = DatGetTag(param_2).
        void* dataTag = mp::s_datGetTag ? mp::s_datGetTag(param2) : nullptr;
        // 002055a2: slotIndex RE-READ from param_1.
        const uint32_t idx = slot1->slotIndex;
        // 002055ac: *(param_1 + 0xc) = dataTag.
        slot1->dataTag = dataTag;

        if (mp::p_mapPdbPool) {
            // 002055ae/b2: poolSlot RE-COMPUTED from the index.
            mp::PdbCtlMap& ps = mp::p_mapPdbPool[idx];
            // 002055b6: r0 = *(poolSlot + 0x4) — the POOL's dataPtr1
            // (re-read AFTER the param_1 store; equal under the invariant).
            void* dpp = ps.dataPtr1;
            // 002055b8/ba: *(poolSlot + 0x1c) = *(dpp + 4) (dataCount).
            ps.dataCount = mp::datRecCount(dpp);
            // 002055bc: PdbMapping(r0) — the pool's dataPtr1.
            if (mp::s_pdbMapping) mp::s_pdbMapping(dpp);
            // 002055c0/c2/c4/c6: if (poolSlot + 0x24 != 0) the callback
            // fires with the POOL slot's own address.
            if (ps.loadCallback) ps.loadCallback(&ps);
            // 002055ca/cc: *(poolSlot + 0x28) = 2 — the SAME word that was
            // the ready-flag gate at entry.
            ps.stateFlag = 2;
        }
    }
    // (epilogue: the original returns param_1 — dropped by the void stub)
}

}  // namespace dgf
