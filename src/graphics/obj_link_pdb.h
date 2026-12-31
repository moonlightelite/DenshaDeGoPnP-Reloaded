// src/graphics/obj_link_pdb.h — the byte-exact port of objLinkPdb (0x200fc4),
// the sub-object PDB linker of the L4 train-object chain
// (procTrainModel -> __settrainobjlink -> objLinkPdb -> __procobjectall ->
// __rendobj). Given an _objctl record, a parent _pdbctl block, and a DAT
// directory index, it links the record to sub-object `subIdx` of the parent:
// it stores the index (+0xd0), the parent block (+0xd4), and the DAT record
// pointer word of tag entry `subIdx` (+0xd8) — the three fields __rendobj
// consumes to decide the record renders a model.
//
// Source of truth: Ghidra program `dgf` — objLinkPdb @ 0x200fc4 (ARM mode;
// 17 instructions, 0x200fc4..0x201000, 68 bytes, the last `bx lr` at
// 0x200fec). Ghidra get_function_metrics: 17 instructions, 6 basic blocks,
// 0 calls, complexity 4. Raw disassembly (GROUND TRUTH), verified
// instruction-by-instruction (17/17):
//
//   00200fc4: ldr r3,[r0,#0x0]           r3 = obj->flags (the +0x00 int32)
//   00200fc6: cmp r3,#0x0
//   00200fc8: blt 0x00200fcc             SIGNED: flags < 0 (bit31 = active)
//                                       -> the link path; otherwise return
//   00200fca: bx lr                      EXIT
//   00200fcc: cmp r1,#0x0
//   00200fce: beq 0x00200fca             pdb == 0 -> EXIT
//   00200fd0: cmp r2,#0x0
//   00200fd2: blt 0x00200fca             SIGNED: subIdx < 0 -> EXIT
//   00200fd4: ldr r3,[r1,#0x1c]          r3 = pdb->dataCount
//   00200fd6: cmp r2,r3
//   00200fd8: bcs 0x00200fca             UNSIGNED: subIdx >= dataCount -> EXIT
//                                       (bcs on equality: subIdx == count fails)
//   00200fda: ldr r3,[r1,#0xc]           r3 = pdb->dataTag (the 32-bit
//                                       dataTag pointer word, READ BEFORE
//                                       the stores below)
//   00200fdc: str.w r2,[r0,#0xd0]        obj->+0xd0 = subIdx (int32 store)
//   00200fe0: str.w r1,[r0,#0xd4]        obj->+0xd4 = the pdb pointer (AS-IS)
//   00200fe4: ldr.w r3,[r3,r2,lsl #0x3]  r3 = *(dataTag + subIdx*8) — the
//                                       FIRST u32 of the 8-byte tag entry
//                                       subIdx (DEREF AFTER the two stores)
//   00200fe8: str.w r3,[r0,#0xd8]        obj->+0xd8 = r3 (int32 store)
//   00200fec: bx lr                      RETURN
//
// Decompiler output (control-flow cross-check; the disassembly is the ground
// truth for the gate order, the signed/unsigned flavours, and the load/store
// order):
//
//   void objLinkPdb(_objctl *obj, _pdbctl *pdb, int idx)
//   {
//     if (((obj->flags < 0) && (pdb != 0)) && (idx > -1)
//         && ((uint)idx < pdb->dataCount)) {
//       uint tag = pdb->dataTag;
//       obj->+0xd0 = idx;
//       obj->+0xd4 = pdb;
//       obj->+0xd8 = *(tag + idx * 8);
//     }
//   }
//
// ── Decode notes ────────────────────────────────────────────────────────────
//   * Gate order (the original's exact sequence, all pure — no observable
//     difference from reordering, ported as-is): flags<0 (signed blt) →
//     pdb!=0 (beq) → subIdx>=0 (signed blt) → subIdx<dataCount (unsigned
//     bcs). The signed subIdx>=0 check is extensionally redundant with the
//     unsigned subIdx<dataCount check (a negative subIdx is a huge u32 and
//     fails it), but both are ported as separate branches per the disasm.
//   * Store order: +0xd0, then +0xd4, then the tag dereference, then +0xd8.
//     The dataTag pointer word (+0xc) is loaded at 00200fda (before the
//     stores) but dereferenced at 00200fe4 (after the two stores): the port
//     follows this load/store order — the token is read before the stores,
//     the resolve seam is called after them.
//   * No process-globals and no callees: the function touches only the two
//     parameter blocks and the dataTag array.
//
// ── Host-mirror layout (the landed u32-word design) ─────────────────────────
//   obj: the 0x130-byte _objctl host mirror (the train_objctl.h layout; this
//         port accesses only these four words at the original offsets):
//     +0x00  flags     u32 — READ (int32 gate; bit31 = active/linked)
//     +0xd0  dataIdx   u32 — WRITE = subIdx
//     +0xd4  modelPtr  u32 — WRITE = the pdb block's token
//     +0xd8  datPtr    u32 — WRITE = tag entry subIdx, word0
//   pdb: the 0x30-byte _pdbctl host mirror (the pdb_link.h layout; this port
//         accesses only these two words at the original offsets):
//     +0x0c  dataTag   u32 — READ (token; the original's 32-bit dataTag ptr)
//     +0x1c  dataCount u32 — READ (unsigned bound)
//   tag array: 8-byte entries (the ldr.w [r3, r2, lsl #0x3] stride); entry n
//     word0 is the DAT pointer word stored at the obj's +0xd8 (the port's
//     u32 token convention).
//
// ── Seams (the 32-bit-pointer <-> host-token bridge) ───────────────────────
//   The original DEREFERENCEs the dataTag 32-bit pointer (00200fda/00200fe4)
//   and STORES the pdb 32-bit pointer as-is (00200fe0). The host mirror
//   holds u32 tokens in those slots (the pdb_link.h / train_objctl.h
//   convention), so the two pointer operations become bindable seams at the
//   original's operation sites:
//     s_pdbTokenOf(const void* pdb) -> u32   [the 00200fe0 store site]
//     s_resolveTag(u32 token) -> const u32*  [the 00200fe4 deref site]
//   The host binds them to pdb_link.h's registry (pdbHostTagRegister and an
//   adapter over pdbHostTagResolve); the lock test binds recorders. An
//   unbound seam is skipped (the bindings are the port's wiring, not the
//   logic); a resolve to nullptr skips the +0xd8 store.
//
// ── Hardening (not in the original, noted) ─────────────────────────────────
//   * A null obj skips everything: the original's FIRST instruction
//     (00200fc4 ldr r3,[r0,#0x0]) dereferences obj unconditionally and would
//     fault. The pdb null-check (00200fcc) is the original's own gate.
//   * s_resolveTag unbound / resolving to nullptr: the +0xd8 store is
//     skipped where the original would fault at the dereference — and, per
//     the disassembly's store-before-deref order, +0xd0/+0xd4 ARE written
//     first.
//   * s_pdbTokenOf unbound: the +0xd4 store is skipped.
//
// ── UNBOUND in the host ─────────────────────────────────────────────────────
//   No forwarder is added (the port is unbound by contract). The pre-existing
//   dgf::objLinkPdb(void*, void*, int) forwarder in native_ports.h keeps the
//   gfx::objLinkPdb (pdb_link.h) path for the render-layer callers; at
//   integration the host MAY re-point it to impl_objLinkPdb and bind the two
//   seams to the pdb_link.h registry. Until then the lock test
//   (tests/obj_link_pdb_test.cpp) is the only consumer; it supplies fakes.
#pragma once

#include <cstddef>
#include <cstdint>

namespace dgf {

namespace obj_link_pdb_detail {

// Seam [the 00200fe4 dereference site]: resolves the dataTag token (the u32
// word at the pdb block's +0xc; the original's 32-bit dataTag pointer) to
// the host tag array (8-byte entries). nullptr return / unbound seam: the
// +0xd8 store is skipped (the original faults at the dereference).
using TagResolveFn = const uint32_t* (*)(uint32_t tagToken);
inline TagResolveFn s_resolveTag = nullptr;
inline void bindTagResolve(TagResolveFn f) { s_resolveTag = f; }

// Seam [the 00200fe0 store site]: the host pdb block -> the u32 token
// stored at the obj's +0xd4 (the original stores the 32-bit _pdbctl* as-is).
// Unbound: the +0xd4 store is skipped.
using PdbTokenFn = uint32_t (*)(const void* pdbBlock);
inline PdbTokenFn s_pdbTokenOf = nullptr;
inline void bindPdbTokenOf(PdbTokenFn f) { s_pdbTokenOf = f; }

}  // namespace obj_link_pdb_detail

// ── impl_objLinkPdb (0x200fc4) — the byte-exact port (17 instructions) ─────
// Parameters: the two host-mirror blocks (void*, the original's _objctl* /
// _pdbctl*) and the DAT directory index (the original's r2, int).
inline void impl_objLinkPdb(void* obj, void* pdb, int32_t subIdx) {
    namespace olp = obj_link_pdb_detail;

    // Hardening (not in the original): the first instruction
    // (00200fc4 ldr r3,[r0,#0x0]) dereferences obj unconditionally; a null
    // obj would fault. The port skips instead.
    if (obj == nullptr) return;
    uint32_t* o = static_cast<uint32_t*>(obj);

    // 00200fc4: ldr r3,[r0,#0x0]   r3 = obj->flags (the +0x00 int32)
    // 00200fc6: cmp r3,#0x0
    // 00200fc8: blt 0x200fcc       SIGNED: proceed only when flags < 0
    // (bit31 set = the record is active/linked)
    if (static_cast<int32_t>(o[0x00 / 4]) >= 0) return;

    // 00200fcc: cmp r1,#0x0
    // 00200fce: beq 0x200fca       pdb must be non-null (the original's own
    // gate)
    if (pdb == nullptr) return;
    const uint32_t* p = static_cast<const uint32_t*>(pdb);

    // 00200fd0: cmp r2,#0x0
    // 00200fd2: blt 0x200fca       SIGNED: subIdx < 0 -> EXIT
    if (subIdx < 0) return;

    // 00200fd4: ldr r3,[r1,#0x1c]  r3 = pdb->dataCount
    // 00200fd6: cmp r2,r3
    // 00200fd8: bcs 0x200fca       UNSIGNED: subIdx >= dataCount -> EXIT
    // (bcs on equality: subIdx == dataCount fails)
    if (static_cast<uint32_t>(subIdx) >= p[0x1c / 4]) return;

    // 00200fda: ldr r3,[r1,#0xc]   r3 = pdb->dataTag — the 32-bit dataTag
    // pointer word (READ BEFORE the stores; the host mirror: a u32 token)
    const uint32_t tagToken = p[0x0c / 4];

    // 00200fdc: str.w r2,[r0,#0xd0]  obj->+0xd0 = subIdx (int32 store)
    o[0xd0 / 4] = static_cast<uint32_t>(subIdx);

    // 00200fe0: str.w r1,[r0,#0xd4]  obj->+0xd4 = the pdb pointer, as-is
    // (the host mirror: the block's u32 token, via the seam)
    if (olp::s_pdbTokenOf != nullptr)
        o[0xd4 / 4] = olp::s_pdbTokenOf(pdb);

    // 00200fe4: ldr.w r3,[r3,r2,lsl #0x3]  r3 = *(dataTag + subIdx*8) — the
    // first u32 of the 8-byte tag entry subIdx (DEREF AFTER the two stores;
    // the host mirror: resolve the token, then index)
    // 00200fe8: str.w r3,[r0,#0xd8]        obj->+0xd8 = r3 (int32 store)
    if (olp::s_resolveTag != nullptr) {
        const uint32_t* tag = olp::s_resolveTag(tagToken);
        if (tag != nullptr)
            o[0xd8 / 4] = tag[static_cast<uint32_t>(subIdx) * 2u];
    }
}

}  // namespace dgf
