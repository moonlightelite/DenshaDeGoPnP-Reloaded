// src/graphics/maptxm.h — the byte-exact port of the two texture-directory
// map/unmap callbacks __maptxm (0x204d01) and __unmaptxm (0x204ccd).
//
// They are a matched pair driven by the texture-directory CD-completion
// callback (queuePdb): the loader passes (loaded DAT_HEAD, slot index) and
// these walk the per-slot texture directory. __maptxm RE-maps the directory
// (re-submits every texture transfer packet and re-arms the state byte),
// then flushes the texture window; __unmaptxm just re-arms the state byte on
// every texture (it does NOT re-submit packets and does NOT flush).
//
// Source of truth: Ghidra program `dgf`. Both are Thumb; the decompiles below
// are cross-checked instruction-by-instruction against the raw disassembly
// (GROUND TRUTH), which is what fixes the table addressing, the Htex global,
// the TXM_HEAD field offsets, and the sub-call addresses.
//
// ── __maptxm @ 0x204d01 (35 Thumb instructions, body to 0x204d66) ─────────
//   00204d00: add.w r1, r1, r1, lsl #0x1        r1 = idx*3   (r1 + r1<<1)
//   00204d04: movw r3, #0x2584  ┐
//   00204d08: movt r3, #0x6e    │ r3 = 0x6e2584 (the pdbctl pool base)
//   00204d0c: add.w r2, r3, r1, lsl #0x4  ┘ r2 = 0x6e2584 + idx*0x30
//   00204d1e: ldr r4, [r2,#0x8]             piVar = *(0x6e258c + idx*0x30)
//   00204d20: ldr.w r6, [0x6e3d84]          Htex = *(0x6e3d84)   (read ONCE)
//   00204d26: bl  0x001b1d90                tag  = DatGetTag(piVar)
//   00204d2a: ldr r7, [r4,#0x4]             count = piVar[1]  = *(piVar+4)
//   00204d2c: cbz r7, epilogue              if (count == 0) skip the loop
//   ┌─ 00204d3a: ldr.w r4, [r8, r3, lsl #0x3]   t = *(tag + i*8)   (TXM_HEAD*)
//   │  00204d40: mov   r0, r6                      1st arg = Htex
//   │  00204d46: mov   r1, r4                      2nd arg = t
//   │  00204d48: ldrsh.w r2, [r4, #0x6]            3rd arg = (int16)t[+0x06]
//   │  00204d42: ldrsh.w r3, [r4, #0xe]            4th arg = (int16)t[+0x0e]
//   │  00204d4c: str.w r9, [sp,#0x0]               5th arg = 0 (r9 = 0, const)
//   │  00204d50: bl  0x001974c8                   TxmAddTransPacket(Htex,t,texID0,texID1,0)
//   │  00204d56: strb.w r10, [r4, #0x9]           t[+0x09] = 0x80  (AFTER the call)
//   └  00204d5c: bne 0x00204d3a                   loop while i != count
//   00204d5e: mov r0, r6                         r0 = Htex   (UNCONDITIONAL —
//   00204d66: b.w 0x0019637c                      WinAddTexFlushF(Htex)  (TAIL)
//
// Decompiler (15 body lines):
//   pHVar1 = Htex;
//   piVar3 = *(int**)(&DAT_006e258c + param_2 * 0x30);
//   iVar2  = DatGetTag(piVar3);
//   iVar6  = piVar3[1];
//   if (iVar6 != 0) { iVar5 = 0; do {
//       pTVar4 = *(TXM_HEAD**)(iVar2 + iVar5*8); iVar5++;
//       TxmAddTransPacket(pHVar1, pTVar4, (int)(short)pTVar4->texID0,
//                          (int)(short)pTVar4->texID1, 0);
//       pTVar4->state_level_count = 0x80; } while (iVar5 != iVar6); }
//   WinAddTexFlushF(pHVar1);
//
// NOTE: param_1 (the loaded DAT_HEAD, r0 on entry) is NEVER read in the body
// (r0 is overwritten before any use) — the first parameter is a pure pass-
// through kept only for signature fidelity.
//
// ── __unmaptxm @ 0x204ccd (20 Thumb instructions, body to 0x204cfe) ───────
//   00204cce: add.w r1, r1, r1, lsl #0x1        r1 = idx*3
//   00204cd2: movw r3, #0x2584  ┐
//   00204cd6: movt r3, #0x6e    │ r3 = 0x6e2584 (the pdbctl pool base)
//   00204cda: add.w r3, r3, r1, lsl #0x4  ┘ r3 = 0x6e2584 + idx*0x30
//   00204cde: ldr r4, [r3,#0x8]             piVar = *(0x6e258c + idx*0x30)
//   00204ce2: bl  0x001b1d90                tag   = DatGetTag(piVar)
//   00204ce6: ldr r4, [r4,#0x4]             count = piVar[1] = *(piVar+4)
//   00204ce8: cbz r4, end                   if (count == 0) done
//   ┌─ 00204cf0: ldr.w r1, [r0, r2, lsl #0x3]   t = *(tag + i*8)   (TXM_HEAD*)
//   │  00204cfa: strb r5, [r1, #0x9]            t[+0x09] = 0x80    (r5 = 0x80)
//   └  00204cfc: bne 0x00204cf0                 loop while i != count
//   00204cfe: pop {r3,r4,r5,pc}               return
//
// Decompiler (12 body lines):
//   piVar4 = *(int**)(&DAT_006e258c + param_2 * 0x30);
//   iVar2  = DatGetTag(piVar4);
//   iVar5  = piVar4[1];
//   if (iVar5 != 0) { iVar3 = 0; do {
//       iVar1 = iVar3*8; iVar3++;
//       *(undefined1*)(*(int*)(iVar2 + iVar1) + 9) = 0x80;
//   } while (iVar3 != iVar5); }
//
// __unmaptxm shares the table/DatGetTag/count prologue with __maptxm but:
//  * never reads the Htex global (no Htex load anywhere in the body),
//  * never calls TxmAddTransPacket (no packet re-submission),
//  * never calls WinAddTexFlushF (no flush) — its only observable effect is
//    the per-texture state-byte store.
// param_1 is likewise never read here.
//
// ── Shared process-global layout (32-bit ARM, verified) ───────────────────
//   0x6e2584  _ZL6pdbctl  — the PDB-control pool: 128 entries of 0x30 bytes
//                           (12 words) each. The texture-DAT pointer for
//                           slot i sits at entry i + 8, i.e.
//                           0x6e258c + i*0x30. Both callbacks index it with
//                           idx = param_2.
//   0x6e3d84  Htex        — the H_WIN* texture window. Read ONCE by __maptxm
//                           (ldr.w [0x6e3d84]); never read by __unmaptxm and
//                           never written by either. The 32-bit value is
//                           passed BY VALUE to every TxmAddTransPacket and to
//                           the final WinAddTexFlushF.
//
//   The DAT record (pointed to by the slot pointer, "piVar"):
//     +0x00  w0     u32 — first DAT word (passed as the whole record to
//                         DatGetTag; DatGetTag = param_1 + 2 words, so the
//                         texture directory begins at piVar + 8)
//     +0x04  count  u32 — the texture-directory entry count (piVar[1])
//
//   The texture directory (DatGetTag(piVar) = piVar + 8): an array of 8-byte
//   entries; entry i holds a TXM_HEAD* in its first word (the original does
//   *(tag + i*8); the second word is unused by these callbacks).
//
//   The TXM_HEAD texture record (32-bit offsets, verified against both the
//   ldrsh/strb immediates below AND the on-disk TXM header layout in
//   src/assets/texture_mesh.h — same 2/1/2-byte fields at the same offsets):
//     +0x00  (6 bytes, unused by these callbacks)
//     +0x06  texID0  i16 — sign-extended to the 3rd TxmAddTransPacket arg
//     +0x08  (1 byte, unused)
//     +0x09  state   u8  — state_level_count; BOTH callbacks store 0x80
//     +0x0a  (4 bytes, unused)
//     +0x0e  texID1  i16 — sign-extended to the 4th TxmAddTransPacket arg
//
// ── Callee side-effects (verified) ────────────────────────────────────────
//   DatGetTag @ 0x1b1d90:  return param_1 + 2;  (skip the 2-word DAT header)
//   TxmAddTransPacket @ 0x1974c8: submits the texture-transfer packet (in the
//     host port the packet gate makes the add a no-op, but the CALL and its
//     argument sequence are preserved; the caller-side state store below is
//     NOT gated on its result).
//   WinAddTexFlushF @ 0x19637c: builds a GIF texture-flush packet (no-op in
//     the host port; the call is preserved).
// The callbacks' OWN observable work is therefore exactly the call sequence
// above plus the per-texture state-byte store (0x80 at +0x09).
//
// ── Porting conventions (matching object_exec.h / map_free.h) ─────────────
//  * The original is a 32-bit ARM binary; the 32-bit addresses/offsets above
//    are the audit trail. What is preserved byte-exactly is the BEHAVIOUR
//    (control flow + the exact sequence of operations and their arguments).
//    The record layouts are re-implemented 64-bit (structs below); the host /
//    test build them and the port accesses fields via struct MEMBERS.
//  * The three sub-calls are STATIC functions: SEAMS (bindable function
//    pointers). The host binds them to the real native_ports.h / tdb_render.h
//    targets; the byte-exact test binds recording fixtures. An unbound seam
//    is skipped (the original always calls; the bindings are the wiring).
//  * The two process-globals (the table, Htex) are SEAMS: file-static inline
//    slot pointers the host binds to the real mirrors and the test to
//    fixtures.
//
// ── UNBOUND in the host (not live render) ─────────────────────────────────
//  The stubs dgf::__maptxm / dgf::__unmaptxm in native_ports.h (5396 / 3231)
//  are replaced by forwarders to impl___maptxm / impl___unmaptxm at
//  integration; the seams are bound there (DatGetTag + txmAddTransPacket +
//  winAddTexFlushF, and the session mirrors for the table / Htex). Until
//  then the byte-exact test (tests/maptxm_test.cpp) is the only consumer.
//  Do NOT inject these into the live game loop as a presumed renderer bridge.

#pragma once

#include <cstdint>

namespace dgf {

namespace maptxm_detail {

// ── 64-bit record layouts (32-bit offsets documented above) ───────────────
// The DAT record a table slot points to.
struct DatRec {
    uint32_t w0;     // +0x00  (passed whole to DatGetTag)
    uint32_t count;  // +0x04  (the texture-directory entry count, piVar[1])
};

// The TXM_HEAD texture record (Ghidra's TXM_HEAD, 16 bytes; every field
// lands on its natural 32-bit offset, so no compiler padding is inserted).
// format0 is the primary image's pixel format (a PS2 GS PSM code, & 0x3f);
// width0/height0 the primary image dims; texID0 its texture id; format1/
// state the second-image (CLUT) header (format1 == 0xff: no second image);
// width1/height1/texID1 the CLUT's own dims/id (uploaded as a miniature
// texture — the PS2 GS convention for color-lookup tables).
struct TxmHead {
    uint8_t format0;   // +0x00  (PS2 GS PSM pixel-format code, masked & 0x3f)
    uint8_t gs_psm0;   // +0x01  (packed into the GS TEX0 PSM bits)
    uint16_t width0;   // +0x02  (the texture width; the MapTexTrans clamp bound)
    uint16_t height0;  // +0x04
    int16_t texID0;    // +0x06  (3rd TxmAddTransPacket arg, sign-extended)
    uint8_t format1;   // +0x08  (0xff = no second image/CLUT)
    uint8_t state;     // +0x09  (state_level_count; both impls store 0x80)
    uint16_t width1;   // +0x0a
    uint16_t height1;  // +0x0c
    int16_t texID1;    // +0x0e  (4th TxmAddTransPacket arg, sign-extended)
}; // sizeof == 0x10

// ── Function seams (original addresses, exact call shapes) ────────────────
// DatGetTag @ 0x1b1d90: tag = param_1 + 2 (the (ptr,size) directory base).
using DatGetTagFn = void* (*)(void* datRec);
inline DatGetTagFn s_datGetTag = nullptr;
inline void bindDatGetTag(DatGetTagFn f) { s_datGetTag = f; }

// TxmAddTransPacket @ 0x1974c8: (Htex, TXM_HEAD*, texID0, texID1, 0).
using TxmAddTransPacketFn =
    void (*)(void* htex, TxmHead* t, int texID0, int texID1, int fifth);
inline TxmAddTransPacketFn s_txmAddTransPacket = nullptr;
inline void bindTxmAddTransPacket(TxmAddTransPacketFn f) {
    s_txmAddTransPacket = f;
}

// WinAddTexFlushF @ 0x19637c: (Htex). Tail-called by __maptxm only.
using WinAddTexFlushFFn = void (*)(void* htex);
inline WinAddTexFlushFFn s_winAddTexFlushF = nullptr;
inline void bindWinAddTexFlushF(WinAddTexFlushFFn f) { s_winAddTexFlushF = f; }

// ── Global-data seams (bindable slot pointers; 32-bit addresses in comments)
// 0x6e258c: the base of the pdbctl pool's DAT-record pointer slots. The pool
// (0x6e2584) is 128 entries of 0x30 bytes; slot i's pointer is at
// 0x6e2584 + i*0x30 + 8 == 0x6e258c + i*0x30.
inline uint8_t* p_txmTable = nullptr;
inline void bindTxmTable(uint8_t* p) { p_txmTable = p; }

// 0x6e3d84: the Htex global slot (holds the H_WIN* BY VALUE). __maptxm reads
// *p_hTex once and passes that value to every TxmAddTransPacket + the flush.
inline void** p_hTex = nullptr;
inline void bindHTex(void** slot) { p_hTex = slot; }

}  // namespace maptxm_detail

// ── __maptxm (0x204d01) — the byte-exact port ─────────────────────────────
// param_1 (the loaded DAT_HEAD) is unused in the original; param_2 is the
// table index. The original reads only process-globals (never the session),
// so the impl takes no GameState*.
inline void impl___maptxm(void* datHead, uint32_t idx) {
    (void)datHead;  // param_1: not read in the body (pass-through only)
    namespace mf = maptxm_detail;

    // 00204d1e: ldr r4,[r2,#0x8] — piVar = *(table + idx*0x30)
    if (!mf::p_txmTable) return;  // unbound: no table, nothing to map
    void* piVar = *(void**)(mf::p_txmTable + idx * 0x30);

    // 00204d20: ldr r6,[0x6e3d84] — Htex (read ONCE; feeds every call below)
    void* htex = mf::p_hTex ? *mf::p_hTex : nullptr;

    // 00204d26: bl DatGetTag — tag = DatGetTag(piVar)
    void* tag = mf::s_datGetTag ? mf::s_datGetTag(piVar) : nullptr;

    // 00204d2a: ldr r7,[r4,#0x4] — count = piVar[1]
    const uint32_t count = static_cast<mf::DatRec*>(piVar)->count;

    // 00204d2c: cbz r7 — the texture loop (skipped when count == 0)
    if (tag != nullptr && count != 0) {
        for (uint32_t i = 0; i < count; ++i) {
            // 00204d3a: ldr r4,[r8,r3,lsl#3] — t = *(tag + i*8)
            mf::TxmHead* t =
                *(mf::TxmHead**)(static_cast<uint8_t*>(tag) + i * 8);
            // 00204d50: bl TxmAddTransPacket(Htex, t, (i16)t[+6], (i16)t[+e], 0)
            if (mf::s_txmAddTransPacket)
                mf::s_txmAddTransPacket(htex, t, (int)t->texID0,
                                        (int)t->texID1, 0);
            // 00204d56: strb r10,[r4,#0x9] — t->state = 0x80 (AFTER the call)
            t->state = 0x80;
        }
    }

    // 00204d5e/00204d66: mov r0,r6; b WinAddTexFlushF — UNCONDITIONAL flush
    if (mf::s_winAddTexFlushF) mf::s_winAddTexFlushF(htex);
}

// ── __unmaptxm (0x204ccd) — the byte-exact port ───────────────────────────
// Same table/DatGetTag/count prologue as __maptxm, but the body ONLY stores
// the state byte (no Htex, no TxmAddTransPacket, no WinAddTexFlushF).
inline void impl___unmaptxm(void* datHead, uint32_t idx) {
    (void)datHead;  // param_1: not read in the body (pass-through only)
    namespace mf = maptxm_detail;

    // 00204cde: ldr r4,[r3,#0x8] — piVar = *(table + idx*0x30)
    if (!mf::p_txmTable) return;  // unbound: no table, nothing to unmap
    void* piVar = *(void**)(mf::p_txmTable + idx * 0x30);

    // 00204ce2: bl DatGetTag — tag = DatGetTag(piVar)
    void* tag = mf::s_datGetTag ? mf::s_datGetTag(piVar) : nullptr;

    // 00204ce6: ldr r4,[r4,#0x4] — count = piVar[1]
    const uint32_t count = static_cast<mf::DatRec*>(piVar)->count;

    // 00204ce8: cbz r4 — the state-byte loop (skipped when count == 0)
    if (tag != nullptr && count != 0) {
        for (uint32_t i = 0; i < count; ++i) {
            // 00204cf0: ldr r1,[r0,r2,lsl#3] — t = *(tag + i*8)
            mf::TxmHead* t =
                *(mf::TxmHead**)(static_cast<uint8_t*>(tag) + i * 8);
            // 00204cfa: strb r5,[r1,#0x9] — t->state = 0x80
            t->state = 0x80;
        }
    }
    // (no WinAddTexFlushF — __unmaptxm never flushes)
}

}  // namespace dgf
