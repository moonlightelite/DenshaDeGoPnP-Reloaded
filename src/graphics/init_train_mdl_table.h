// src/graphics/init_train_mdl_table.h — the byte-exact port of
// initTrainMdlTable (0x1b5a21), the train-model table build. Three phases:
//
// (1) LINK-TABLE RANK ASSIGNMENT — walk the 25-entry pointer array at
// 0x425044 (entries [1..25], terminator word [26] = 0x587f5c): each entry
// points at a car link-record table (0x10-byte records {typeTag@0,
// flags@4, ordinal@8, assetIndex@0xc}, 0-terminated by typeTag < 0). For
// each non-null table with first typeTag >= 0: (a) pass 1 stamps every
// record's assetIndex (+0xc) = -1 and counts the records n; (b) pass 2
// performs n rounds of a minimum-scan — each round finds the UNASSIGNED
// record (assetIndex < 0) with the smallest typeTag (strict `<` against a
// per-round min initialised to 99; the best index is NOT reset per round —
// it carries over from the previous round, a no-op for the authored data
// whose typeTags are all < 99) and writes ordinal (+0x8) = rank, then
// assetIndex (+0xc) = the record's ORIGINAL authored index; (c) shellSort
// (0x1b1af5) the array in place, stride 0x10, with the bundled comparator
// ___sort (0x1b5a11). A table whose first typeTag is < 0 goes straight to
// shellSort(n = 0) (a no-op sort of the empty prefix).
//
// (2) TRAINFORM LENGTH TOTALS — for trainId 1..0x5c (92 ids): find the
// 99-word trainform row (base 0x568618, stride 0x18c; the end sentinel is
// the trainmdl base 0x5715f4 — the two arrays are adjacent in memory) with
// row[0] == trainId (row 0 IS checked; a miss walks to the end and then
// operates on the end address, the original's out-of-bounds behaviour). If
// row[2] == 0: row[0x62] = 0. Else: cnt = the number of words from row[3]
// to the FIRST zero, inclusive of the zero; then total = 0.0f and, for the
// cnt entries row[2..2+cnt-1] (NOTE: the sum starts at row[2], one word
// BEFORE the count started — the zero terminator itself is therefore NOT
// summed): wrap e = row entry via `if (e > 0x205) e -= 0x206` (signed GT),
// find the trainmdl record (0xb4 stride, base 0x5715f4, end 0x587f5c) with
// rec[+0x00] == e — a miss reads the length at end + 0x20 (out of bounds,
// mirrored) — and total += len + len (two VFP adds, no FMA); row[0x62] is
// re-stored with the running total's float bits after EVERY entry.
//
// (3) ATTRIBUTE POINTER FILL — when trainId reaches 0x5d: for every
// trainmdl record base..end: rec[+0xb0] = trainmdlattr[rec[+0x1c]], where
// trainmdlattr is the pointer array at 0x425048 (the first word is shared
// with the moveF table's last entry [7] = 0x1b530d; the entry at 0x425048
// is both the first link-table pointer (read in phase 1) and attr[0]).
// Then return.
//
// Source of truth: Ghidra program `dgf` — initTrainMdlTable @ 0x1b5a21
// (Thumb; entry 0x1b5a20, 120 instructions, body to 0x1b5b5a). Raw
// disassembly (GROUND TRUTH) verified instruction-by-instruction:
//
//   001b5a20: push {r4,r5,r6,r7,r8,lr}
//   001b5a24: movs r5, #0x0          │ r5 = best = 0 (entry value; NOT
//                                    │   reinitialised per rank round)
//   001b5a26: ldr r6, [0x001b5b5c]   │ r6 = 0x425044 (literal: the 26-word
//                                    │   link-table pointer array base)
//   001b5a28: mov.w r7, #0xffffffff  │ r7 = -1
//   001b5a2c: add.w r8, r6, #0x68    │ r8 = 0x4250ac (walk end = base+0x68;
//                                    │   word[26], the terminator 0x587f5c)
//   001b5a30: ldr.w r12, [r6,#0x4]!  │ r12 = *(r6+4) (entry [1] first);
//                                    │   r6 += 4
//   001b5a34: cmp.w r12, #0x0
//   001b5a38: beq 0x001b5aa8         │ null entry -> next entry
//   001b5a3a: ldr.w r3, [r12,#0x0]   │ first = table[0]
//   001b5a3e: cmp r3, #0x0
//   001b5a40: blt.w 0x001b5b4c       │ first.typeTag < 0 -> r1 = 0, straight
//                                    │   to the shellSort(n = 0) call
//   001b5a44: add.w r3, r12, #0x10   │ r3 = rec[1] (next)
//   001b5a48: mov r2, r12            │ r2 = rec[0] (cur)
//   001b5a4a: movs r1, #0x0          │ r1 = n = 0
//   001b5a4c: str r7, [r2,#0xc]      │ cur.assetIndex = -1
//   001b5a4e: mov r2, r3
//   001b5a50: ldr.w r0, [r3],#0x10   │ tag = next.typeTag; next += 0x10
//   001b5a54: adds r1, #0x1          │ n++
//   001b5a56: cmp r0, #0x0
//   001b5a58: bge 0x001b5a4c         │ while tag >= 0 (pass 1)
//   001b5a5a: movs r0, #0x0          │ r0 = rank = 0
//   001b5a5c: mov r3, r12            │ r3 = rec (scan cursor, per round)
//   001b5a5e: mov.w lr, #0x63        │ lr = min = 99 (per round)
//   001b5a62: movs r2, #0x0          │ r2 = idx = 0 (per round)
//   001b5a64: b 0x001b5a6e
//   001b5a66: adds r2, #0x1          │ (assigned path) idx++
//   001b5a68: adds r3, #0x10         │ rec += 0x10
//   001b5a6a: cmp r2, r1
//   001b5a6c: beq 0x001b5a8a         │ idx == n -> assign
//   001b5a6e: ldr r4, [r3,#0xc]      │ ai = rec[idx].assetIndex
//   001b5a70: cmp r4, #0x0
//   001b5a72: bge 0x001b5a66         │ ai >= 0 (assigned) -> skip
//   001b5a74: ldr r4, [r3,#0x0]      │ t = rec[idx].typeTag
//   001b5a76: adds r3, #0x10         │ rec += 0x10
//   001b5a78: cmp r4, lr             │ t < min ? (SIGNED)
//   001b5a7a: it lt
//   001b5a7c: mov.lt r5, r2          │ best = idx
//   001b5a7e: add.w r2, r2, #0x1     │ idx++
//   001b5a82: it lt
//   001b5a84: mov.lt lr, r4          │ min = t
//   001b5a86: cmp r2, r1
//   001b5a88: bne 0x001b5a6e         │ idx != n -> scan next
//   001b5a8a: add.w r3, r12, r5, lsl #0x4  │ r3 = table + best*16
//   001b5a8e: str r0, [r3,#0x8]      │ best.ordinal = rank
//   001b5a90: adds r0, #0x1          │ rank++
//   001b5a92: cmp r0, r1
//   001b5a94: str r5, [r3,#0xc]      │ best.assetIndex = best (the index)
//   001b5a96: bne 0x001b5a5c         │ rank != n -> next round (min/idx
//                                    │   reinitialised; BEST IS NOT)
//   001b5a98: movw r3, #0x5a11       ┐
//   001b5a9c: mov r0, r12            │ shellSort(table, n, 0x10,
//   001b5a9e: movt r3, #0x1b         ┘   cmp@0x1b5a11)
//   001b5aa2: movs r2, #0x10
//   001b5aa4: bl 0x001b1af4          │ shellSort (a generic gap-sort; the
//                                    │   callee seam in the port)
//   001b5aa8: cmp r6, r8
//   001b5aaa: bne 0x001b5a30         │ while r6 != base+0x68 (25 entries)
//   ── phase 2: trainform length totals ──────────────────────────────────────
//   001b5aac: ldr r0, [0x001b5b60]   │ r0 = 0x587f5c (literal: trainmdl END,
//                                    │   the decompiler's d_mid_monorail)
//   001b5aae: movs r7, #0x1          │ r7 = trainId = 1
//   001b5ab0: ldr.w lr, [0x001b5b6c] │ lr = 0x5715f4 (literal: trainform END
//                                    │   sentinel — ADJACENT to the trainmdl
//                                    │   base: 0x568618 + 93*0x18c)
//   001b5ab4: movw r6, #0x206        │ r6 = 0x206 (518; the length-id wrap)
//   001b5ab8: mov.w r12, #0x0        │ r12 = 0x00000000 (0.0f bits)
//   001b5abc: movw r4, #0x8618       ┐
//   001b5ac0: movt r4, #0x56         ┘ r4 = 0x568618 (immediate: trainform
//                                      base, 93 × 99-word rows)
//   001b5ac4: b 0x001b5ace
//   001b5ac6: add.w r4, r4, #0x18c   │ row += 99 words (0x18c bytes)
//   001b5aca: cmp r4, lr
//   001b5acc: beq 0x001b5ad4         │ row == end -> NOT FOUND (the original
//   001b5ace: ldr r3, [r4,#0x0]      │ then operates on the END address)
//   001b5ad0: cmp r3, r7
//   001b5ad2: bne 0x001b5ac6         │ row[0] != trainId -> next row
//   001b5ad4: ldr r3, [r4,#0x8]      │ r3 = row[2]
//   001b5ad6: cmp r3, #0x0
//   001b5ad8: beq 0x001b5b50         │ row[2] == 0 -> row[0x62] = 0 path
//   001b5ada: add.w r2, r4, #0x8     │ r2 = &row[2]
//   001b5ade: movs r3, #0x0          │ r3 = cnt = 0
//   001b5ae0: ldr.w r1, [r2,#0x4]!   │ w = *(r2+4) (row[3] FIRST); r2 += 4
//   001b5ae4: adds r3, #0x1          │ cnt++
//   001b5ae6: cmp r1, #0x0
//   001b5ae8: bne 0x001b5ae0         │ while w != 0 (count row[3..] to the
//                                    │   first zero, INCLUSIVE of the zero)
//   001b5aea: adds r5, r4, #0x4      │ r5 = &row[1] (sum cursor start)
//   001b5aec: vldr.32 s15, [pc,#0x74] │ s15 = 0.0f (literal 0x1b5b64)
//   001b5af0: add.w r8, r5, r3, lsl #0x2  │ r8 = &row[1] + cnt*4 =
//   001b5af4: str.w r12, [r4,#0x188] │ row[0x62] = 0.0f (total initialised)
//   001b5af8: ldr.w r1, [r5,#0x4]!   │ e = *(r5+4) (row[2] FIRST — one
//   001b5afc: ldr r3, [0x001b5b68]   │   BEFORE the count start); r3 =
//                                    │   0x5715f4 (literal: trainmdl BASE,
//                                    │   reloaded EVERY entry)
//   001b5afe: cmp r1, r6             │ e > 0x205 ? (SIGNED GT)
//   001b5b00: it gt
//   001b5b02: subw.gt r1, r1, #0x206 │ e -= 0x206 (518)
//   001b5b06: b 0x001b5b0e
//   001b5b08: adds r3, #0xb4         │ rec += 0xb4
//   001b5b0a: cmp r3, r0
//   001b5b0c: beq 0x001b5b14         │ rec == end -> NOT FOUND (the length
//   001b5b0e: ldr r2, [r3,#0x0]      │   read at end+0x20 is out of bounds)
//   001b5b10: cmp r2, r1
//   001b5b12: bne 0x001b5b08         │ rec[+0x00] (mdl id) != e -> next rec
//   001b5b14: vldr.32 s14, [r3,#0x20] │ len = *(float*)(rec + 0x20)
//   001b5b18: cmp r5, r8             │ (sum done when &row[1+cnt] reached)
//   001b5b1a: vadd.f32 s14, s14, s14 │ s14 = len + len
//   001b5b1e: vadd.f32 s15, s15, s14 │ total += s14 (two adds; NO fma)
//   001b5b22: vstr.32 s15, [r4,#0x188] │ row[0x62] = total bits (EVERY entry)
//   001b5b26: bne 0x001b5af8         │ next entry
//   001b5b28: adds r7, #0x1          │ trainId++
//   001b5b2a: cmp r7, #0x5d
//   001b5b2c: bne 0x001b5abc         │ trainId != 0x5d -> next id
//   ── phase 3: attribute pointer fill ───────────────────────────────────────
//   001b5b2e: ldr r3, [0x001b5b68]   │ r3 = 0x5715f4 (trainmdl base)
//   001b5b30: movw r2, #0x5048       ┐
//   001b5b34: movt r2, #0x42         ┘ r2 = 0x425048 (immediate: trainmdlattr
//                                      pointer array)
//   001b5b38: ldr r1, [r3,#0x1c]     │ idx = rec[+0x1c] (attr index)
//   001b5b3a: adds r3, #0xb4         │ rec += 0xb4
//   001b5b3c: ldr.w r1, [r2,r1,lsl #0x4] │ ptr = attrTbl[idx]
//   001b5b40: str.w r1, [r3,#-0x4]   │ rec[+0xb0] = ptr
//   001b5b44: cmp r3, r0
//   001b5b46: bne 0x001b5b38         │ while rec != end (514 records)
//   001b5b48: pop.w {r4,r5,r6,r7,r8,pc}   (RETURN)
//   001b5b4c: movs r1, #0x0          │ (the first.typeTag < 0 path)
//   001b5b4e: b 0x001b5a98           │ -> shellSort(table, 0, 0x10, cmp)
//   001b5b50: adds r7, #0x1          │ (the row[2] == 0 path)
//   001b5b52: str.w r12, [r4,#0x188] │ row[0x62] = 0 (r12 = 0.0f bits)
//   001b5b56: cmp r7, #0x5d
//   001b5b58: bne 0x001b5abc
//   001b5b5a: b 0x001b5b2e           │ -> phase 3 + return
//
// Companion: ___sort @ 0x1b5a10 (7 instructions) — the bundled comparator
// (inlined below as mdlTableSortCmp):
//
//   001b5a10: ldr r3, [r0,#0x8]      │ a = (int32)recA[+0x8] (ordinal)
//   001b5a12: ldr r0, [r1,#0x8]      │ b = (int32)recB[+0x8]
//   001b5a14: cmp r3, r0             │ SIGNED compare
//   001b5a16: ite le
//   001b5a18: mov.le r0, #0x0        │ a <= b -> 0
//   001b5a1a: mov.gt r0, #0x1        │ a >  b -> 1
//   001b5a1c: bx lr
//
// Literal pool (verified by hexdump of 0x1b5b5c..0x1b5b73):
//   0x1b5b5c = 0x00425044  (link-table pointer array base; entry [0] is the
//                           moveF table's last word 0x1b530d and is NEVER
//                           read — the walk starts at entry [1])
//   0x1b5b60 = 0x00587f5c  (trainmdl end = 0x5715f4 + 514*0xb4)
//   0x1b5b64 = 0x00000000  (0.0f)
//   0x1b5b68 = 0x005715f4  (trainmdl base)
//   0x1b5b6c = 0x005715f4  (trainform end = 0x568618 + 93*0x18c — the
//                           arrays are ADJACENT; the decompiler names the
//                           sentinel `&trainmdl`)
// The 25 link-table pointers (0x425048..0x4250a8, hexdumped) run 0x58917c
// (the documented 14-record end-car table) down to 0x587fac; word [26] at
// 0x4250ac = 0x587f5c (the terminator, decompiler:
// PTR_d_mid_monorail_004250ac).
//
// ── Callee side-effects ─────────────────────────────────────────────────────
//   shellSort @ 0x1b1af5: void(void*, int n, unsigned stride, cmp) — a
//     generic Shell sort (gap = n/2 halving; a pair (i, i+gap) is swapped
//     while cmp(A[i], A[i+gap]) == 1; after a swap the cursor stays if
//     i >= gap else advances). A SEAM: the host binds the real generic
//     sort (the native_ports.h stub is a no-op placeholder), the test
//     binds a faithful reference implementation (see the test) so the
//     end state locks.
//   ___sort @ 0x1b5a11:  int(uint*, uint*) — NOT a seam: it is bundled in
//     this file (mdlTableSortCmp) because initTrainMdlTable passes it as a
//     literal argument (0x1b5a11) and the test must lock its semantics.
//
// ── Process-global layout (32-bit ARM, verified) ────────────────────────────
//   0x425044  26-word link-table pointer array (walked words [1..25]).
//   0x425048  trainmdlattr — the attribute-record pointer array (phase 3);
//             its first word coincides with link-table entry [1].
//   0x568618  trainform — 93 rows × 99 words (0x18c stride); row[0] = the
//             train id (1..0x5c are searched; one row is a spare), row[2]
//             = the first mdl-list entry (the 0-terminated list runs
//             row[2..]), row[0x62] = the total (the last word of the row).
//   0x5715f4  trainmdl — 514 records × 0xb4 bytes; +0x00 = mdl id, +0x1c
//             = attr index, +0x20 = the length float, +0xb0 = the runtime
//             attr pointer (phase 3 write; the last 4 bytes of the record).
//   0x587f5c  trainmdl end sentinel (d_mid_monorail).
//
// ── Porting conventions (matching auto_run_init.h / map_init.h) ─────────────
//  * The original is a 32-bit ARM binary; the 32-bit addresses above are the
//    audit trail. What is preserved byte-exactly is the BEHAVIOUR (control
//    flow + the exact sequence of operations and their arguments).
//  * shellSort is a SEAM (bindable function pointer). The 6 table globals
//    are SEAMS (bindable pointers): the host binds its real mirrors, the
//    test binds fixtures. An unbound seam skips its phase (the original
//    always dereferences; a fault there is the original's behaviour).
//  * The original's out-of-bounds reads (missing mdl id -> length at
//    end+0x20; missing trainform row -> the trainform END address
//    treated as a row) are MIRRORED exactly — the host/test fixtures must
//    provide the guard words (the test does).
//  * Floats: VFP. The length sum is two plain vadd.f32s per entry (len+len,
//    total+=…) with NO FMA contraction (-ffp-contract=off); 0.0f and the
//    running total are bit patterns (the row[0x62] slot is an int32).
//
// ── UNBOUND in the host (not live setup) ────────────────────────────────────
//  The stub dgf::initTrainMdlTable() in native_ports.h:7357 is replaced by a
//  forwarder to impl_initTrainMdlTable at integration; the seams are bound
//  there (the real shellSort + the session mirrors for the link-table list,
//  the trainmdl/traintform/attr tables). Until then the byte-exact test
//  (tests/init_train_mdl_table_test.cpp) is the only consumer; it supplies
//  fixtures for every seam + a faithful shellSort reference.

#pragma once

#include <cstdint>
#include <cstring>

namespace dgf {

namespace inittrainmdltab_detail {

// ── Function seams (original addresses, exact call shapes) ──────────────────
// 0x1b1af5 — the generic Shell sort. The comparator is the native_ports.h
// cmp type (int (*)(unsigned*, unsigned*)) so the host can bind its real
// sort directly.
using ShellSortFn = void (*)(void* base, int n, unsigned int stride,
                             int (*)(unsigned int*, unsigned int*));
inline ShellSortFn s_shellSort = nullptr;
inline void bindShellSort(ShellSortFn f) { s_shellSort = f; }

// ── Global-data seams (the 5 table literals; 32-bit addresses in comments) ──
// The 26-word link-table pointer array (0x425044). The port walks words
// [1..25] (offset 4..0x74); word[0] (the moveF[7] word) is never read and
// word[26] (0x4250ac, = 0x587f5c) is the walk terminator. Pointer-sized
// words (the original's 32-bit pointer words are 64-bit on the host,
// map_init.h convention — the entries are DEREFERENCED as table bases).
inline uintptr_t* p_mdlRecTblList = nullptr;            // 0x425044
inline void bindMdlRecTblList(uintptr_t* p) { p_mdlRecTblList = p; }

// trainmdl base (0x5715f4) / end (0x587f5c = base + 514*0xb4).
inline int32_t* p_trainMdlBase = nullptr;               // 0x5715f4
inline void bindTrainMdlBase(int32_t* p) { p_trainMdlBase = p; }
inline const int32_t* p_trainMdlEnd = nullptr;          // 0x587f5c
inline void bindTrainMdlEnd(const int32_t* p) { p_trainMdlEnd = p; }

// trainform base (0x568618, 93 × 99-word rows) / end (0x5715f4 — the
// trainmdl base; the arrays are adjacent in the 32-bit image).
inline int32_t* p_trainFormBase = nullptr;              // 0x568618
inline void bindTrainFormBase(int32_t* p) { p_trainFormBase = p; }
inline const int32_t* p_trainFormEnd = nullptr;         // 0x5715f4
inline void bindTrainFormEnd(const int32_t* p) {
    p_trainFormEnd = p;
}

// The attribute-record pointer array (0x425048; phase 3).
inline uint32_t* p_trainMdlAttr = nullptr;              // 0x425048
inline void bindTrainMdlAttr(uint32_t* p) { p_trainMdlAttr = p; }

// ── The bundled comparator (___sort @ 0x1b5a10, 7 instructions) ─────────────
// `ldr r3,[r0,#8]; ldr r0,[r1,#8]; cmp r3,r0; mov.le #0 / mov.gt #1` —
// returns 1 iff recA[+0x8] > recB[+0x8] (SIGNED int32: the ordinal field),
// 0 when recA[+0x8] <= recB[+0x8].
inline int mdlTableSortCmp(unsigned int* a, unsigned int* b) {
    return static_cast<int32_t>(a[2]) > static_cast<int32_t>(b[2]) ? 1 : 0;
}

// float -> bits / bits -> float (the row[0x62] slot is an int32 in the
// original; the stores are vstr.32 of the accumulator register).
inline uint32_t floatBits(float f) {
    uint32_t u;
    std::memcpy(&u, &f, 4);
    return u;
}
inline float bitsFloat(uint32_t u) {
    float f;
    std::memcpy(&f, &u, 4);
    return f;
}

}  // namespace inittrainmdltab_detail

// ── initTrainMdlTable (0x1b5a21) — the byte-exact port ──────────────────────
// No parameter: the original reads only process-globals (never the session),
// so the impl takes none (the native_ports.h forwarder calls
// impl_initTrainMdlTable() as-is).
inline void impl_initTrainMdlTable() {
    namespace mt = inittrainmdltab_detail;

    // ══ Phase 1: link-table rank assignment (0x1b5a24..0x1b5aaa) ═══════════
    if (mt::p_mdlRecTblList != nullptr) {
        const uintptr_t* list = mt::p_mdlRecTblList;         // 0x1b5a26: r6
        const uintptr_t* end = list + 0x68 / sizeof(uintptr_t);  // 0x1b5a2c: r8
        // 0x1b5a30..0x1b5aaa: entries [1..25] (r12 = *(r6+4) first, r6 += 4;
        // the loop test is r6 == r8; the original's 4-byte step is 8 bytes on
        // the host — 25 entries either way)
        for (const uintptr_t* p = list + 1; p != end; ++p) {
            const uintptr_t recTblWord = *p;                 // 0x1b5a30: r12
            if (recTblWord == 0) continue;                   // 0x1b5a34/38
            int32_t* rec = reinterpret_cast<int32_t*>(recTblWord);
            if (rec[0] < 0) {                                // 0x1b5a3a/40
                // 0x1b5b4c/4e: r1 = 0; b 0x1b5a98 — the empty-prefix sort
                if (mt::s_shellSort)
                    mt::s_shellSort(rec, 0, 0x10, mt::mdlTableSortCmp);
                continue;
            }
            // ── pass 1 (0x1b5a44..0x1b5a58): assetIndex = -1 + count ──────
            int n = 0;                                       // r1
            int32_t* cur = rec;                              // r2: record 0
            int32_t* nxt = rec + 4;                          // r3: record 1
            for (;;) {
                cur[3] = -1;                                 // 0x1b5a4c
                const int32_t tag = nxt[0];                  // 0x1b5a50
                cur = nxt;
                nxt += 4;
                ++n;                                         // 0x1b5a54
                if (tag < 0) break;                          // 0x1b5a56/58
            }
            // ── pass 2 (0x1b5a5a..0x1b5a96): the n minimum-scan rounds ────
            int rank = 0;                                    // r0
            int best = 0;                                    // r5: entry value
            // 0; NOT reinitialised per round (the min/idx ARE: mov.w lr,#99
            // + movs r2,#0 at the top of every round)
            while (rank != n) {
                int32_t minTag = 99;                         // 0x1b5a5e: lr
                int idx = 0;                                 // 0x1b5a62: r2
                int32_t* r = rec;                            // 0x1b5a5c: r3
                for (;;) {
                    if (r[3] >= 0) {                         // 0x1b5a6e/70
                        // assigned -> skip (0x1b5a66..0x1b5a6c)
                        ++idx;
                        r += 4;
                        if (idx == n) break;
                    } else {
                        const int32_t t = r[0];              // 0x1b5a74
                        r += 4;                              // 0x1b5a76
                        if (t < minTag) {                    // 0x1b5a78 (lt)
                            best = idx;                      // 0x1b5a7c
                            minTag = t;                      // 0x1b5a84
                        }
                        ++idx;                               // 0x1b5a7e
                        if (idx == n) break;                 // 0x1b5a86/88
                    }
                }
                int32_t* tgt = rec + best * 4;               // 0x1b5a8a
                tgt[2] = rank;                               // 0x1b5a8e: ord
                ++rank;                                      // 0x1b5a90
                tgt[3] = best;                               // 0x1b5a94: asset
            }
            // 0x1b5a98..0x1b5aa4: shellSort(rec, n, 0x10, cmp@0x1b5a11)
            if (mt::s_shellSort)
                mt::s_shellSort(rec, n, 0x10, mt::mdlTableSortCmp);
        }
    }

    // ══ Phase 2: trainform length totals (0x1b5aac..0x1b5b2c) ══════════════
    // Hardening: the original dereferences all four literals unconditionally;
    // an unbound table seam skips phase 2 + 3 (a fault is the original's
    // behaviour). The out-of-bounds reads on misses ARE mirrored (see the
    // comment at the mdl search below).
    if (mt::p_trainFormBase != nullptr && mt::p_trainFormEnd != nullptr &&
        mt::p_trainMdlEnd != nullptr) {
        const int32_t* formEnd = mt::p_trainFormEnd;         // 0x1b5ab0: lr
        const int32_t* mdlEnd = mt::p_trainMdlEnd;           // 0x1b5aac: r0
        int trainId = 1;                                     // 0x1b5aae: r7
        for (;;) {
            // 0x1b5abc/ac0: r4 = the trainform base — RELOADED EVERY
            // trainId (the 0x1b5b2c loop back targets 0x1b5abc); a miss
            // ends the search at formEnd, so the next id must start over
            int32_t* row = mt::p_trainFormBase;
            // 0x1b5ace..0x1b5ac6: the row search (row 0 IS checked first;
            // a miss ends with row == formEnd)
            for (;;) {
                if (row[0] == trainId) break;                // 0x1b5ace/ad0
                row += 99;                                   // 0x1b5ac6
                if (row == formEnd) break;                   // 0x1b5aca/acc
            }
            if (row[2] == 0) {                               // 0x1b5ad4/ad8
                // 0x1b5b52: row[0x62] = 0 (r12 = 0.0f bits)
                row[0x62] = 0;
            } else {
                // 0x1b5ada..0x1b5ae8: cnt = words from row[3] to the first
                // zero, INCLUSIVE of the zero
                int cnt = 0;
                const int32_t* cp = row + 3;
                for (;;) {
                    const int32_t w = *cp;
                    ++cp;
                    ++cnt;                                   // 0x1b5ae4
                    if (w == 0) break;                       // 0x1b5ae6/ae8
                }
                float total = 0.0f;                          // 0x1b5aec: s15
                const int32_t* qEnd = row + 2 + cnt;         // 0x1b5af0: r8
                const int32_t* q = row + 2;                  // entries start
                // 0x1b5af8 at row[2] (one BEFORE the count start — the zero
                // terminator is never summed)
                for (;;) {
                    int32_t e = *q;                          // 0x1b5af8
                    ++q;
                    // 0x1b5afe..0x1b5b02: if (e > 0x205) e -= 0x206 — the
                    // SIGNED GT compare (e stays int32)
                    if (e > 0x205) e -= 0x206;
                    // 0x1b5afc..0x1b5b0c: the mdl search — rec[+0x00] == e,
                    // base 0x5715f4 (reloaded EVERY entry) up to the end;
                    // a miss leaves rec == end and the length read at
                    // end + 0x20 is OUT OF BOUNDS (mirrored; the fixture
                    // provides the guard word)
                    const int32_t* rec = mt::p_trainMdlBase;
                    for (;;) {
                        if (rec[0] == e) break;              // 0x1b5b0e/10
                        rec += 0x2d;                         // 0x1b5b08
                        if (rec == mdlEnd) break;            // 0x1b5b0a/0c
                    }
                    // 0x1b5b14: vldr.32 s14, [r3, #0x20] — len = the float at
                    // byte offset 0x20 = word 8 of the record
                    const float len =
                        mt::bitsFloat(rec[8]);
                    // 0x1b5b1a/1e: vadd s14,s14,s14; vadd s15,s15,s14 — two
                    // plain adds (NO FMA; -ffp-contract=off)
                    const float dbl = len + len;
                    total = total + dbl;
                    // 0x1b5b22: row[0x62] = total bits (EVERY entry)
                    row[0x62] = static_cast<int32_t>(mt::floatBits(total));
                    if (q != qEnd) continue;                 // 0x1b5b18/26
                    break;
                }
            }
            ++trainId;                                       // 0x1b5b28
            // 0x1b5b2a/2c: cmp r7,#0x5d — the loop ends at trainId == 0x5d
            // (ids 1..0x5c = 92 iterations), then phase 3 runs
            if (trainId != 0x5d) continue;
            // ══ Phase 3: attribute pointer fill (0x1b5b2e..0x1b5b46) ═══════
            if (mt::p_trainMdlAttr != nullptr) {
                // 0x1b5b2e: rec = 0x5715f4; 0x1b5b30/34: attrTbl = 0x425048
                int32_t* rec = mt::p_trainMdlBase;
                for (;;) {
                    const int32_t idx = rec[7];              // 0x1b5b38: +0x1c
                    // 0x1b5b3c/40: *(rec + 0xb0) = attrTbl[idx]
                    *reinterpret_cast<uint32_t*>(rec + 0x2d - 1) =
                        mt::p_trainMdlAttr[idx];
                    rec += 0x2d;                             // 0x1b5b3a
                    if (rec == mdlEnd) break;                // 0x1b5b44/46
                }
            }
            break;
        }
    }
}

}  // namespace dgf
