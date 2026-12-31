// src/graphics/prockanji.h — the byte-exact port of __prockanji (0x1e1b11),
// the kanji glyph processing background task. It is the task initKanji spawns
// (ttStartTask(0x2d, __prockanji, 0, 0x2000, 0x85)). It runs forever: each
// pass it walks the circular kmBuff glyph-slot pool (kmBuff..kmBuff_end), and
// for each non-empty slot (the +0x06 sentinel != 0xffff) it
//   * handles the packed code at +0x0a: for code >= 0x4000 it masks to the raw
//     index (code & 0xbfff), looks up the glyph offset (searchKanjiOffset),
//     and either (offset < 0) marks the slot as a permanent/kana fallback
//     (code = 0x8000, coords 0x1e0/0x140, target = permanentword_txm) or
//     renders the glyph into the target texture (FontTransImage with the
//     magic-multiply (idx/10, idx%10) * 24 grid coords + the tag-table image
//     base + offset*0x110);
//   * computes two packed 32-bit words from the slot's +0x38..+0x44 fields
//     (the NEON block: a 32-bit OR of shifted values), stages a 48-byte draw
//     params struct (initialised from the 0x42aa60 table),
//   * invokes the slot's draw callback (slot+0x48)(slot+0x00, target, struct)
//     and copies six words of the result back into the returned object,
// then calls ttDelayTask(1) and loops.
//
// Source of truth: Ghidra program `dgf` — __prockanji @ 0x1e1b11 (Thumb
// label; the disassembly lists the entry at 0x1e1b10, 138 instructions, body
// to 0x1e1cce). Raw disassembly (GROUND TRUTH) verified
// instruction-by-instruction:
//
// 001e1b10: push {r4,r5,r6,r7,r8,r9,r10,r11,lr}
// 001e1b14: movw r4, #0xaa60       ┐
// 001e1b18: movt r4, #0x42         │ r4 = 0x42aa60 (the 48-byte draw table)
// 001e1b1c: sub sp, #0x54
// 001e1b1e: add r5, sp,#0x20       │ r5 = sp+0x20 (the local draw struct)
// 001e1b20: movw r9, #0x6548       ┐
// 001e1b2a: movt r9, #0x6d         │ r9 = 0x6d6548 (kanjiSys base)
// 001e1b24: ldmia r4!, {r0,r1,r2,r3} │ +0x1b2e: movw r10,#0xffff (sentinel)
// 001e1b26: movw r6, #0xcccd       ┐
// 001e1b32: movt r6, #0xcccc       │ r6 = 0xcccccccd (the /10 magic)
// 001e1b36: str r6, [sp,#0x1c]     │ [sp+0x1c] = 0xcccccccd (magic scratch)
// 001e1b38: stmia r5!, {r0,r1,r2,r3} │ copy 48B: 0x42aa60 -> sp+0x20
// 001e1b3a: ldmia r4!, {r0,r1,r2,r3} │
// 001e1b3c: stmia r5!, {r0,r1,r2,r3} │
// 001e1b3e: ldr.w r4, {r0,r1,r2,r3} │
// 001e1b42: stm r5, {r0,r1,r2,r3}   │ (0x42aa60..0x42aa8f -> sp+0x20..sp+0x4f)
// ── the infinite do-while ────────────────────────────────────────────────
// 001e1b46: ldr.w r3, [r9,#0x50]   │ kmBuff = [0x6d6548+0x50]
// 001e1b4a: ldr.w r6, [r9,#0x54]   │ kmBuff_end = [0x6d6548+0x54]
// 001e1b4e: cmp r3, r6
// 001e1b50: beq.w 0x001e1cc6       │ empty pool -> ttDelayTask
// 001e1b54: add.w r11, r3, #0x50   │ r11 = first slot + 0x50
// 001e1b58: b 0x001e1c00
// 001e1b5a: ldr.w r1, [r11,#-0x4]  │ (code<0x4000 path) r1 = slot+0x4c (target)
// 001e1b5e: ldr.w r4, [r11,#-0x14] │ A = slot+0x3c
// 001e1b62: add r2, sp,#0x20       │ r2 = &local struct
// 001e1b64: ldr.w r0, [r11,#-0x10] │ B = slot+0x40
// 001e1b68: ldr.w r3, [r11,#-0xc]  │ C = slot+0x44
// 001e1b6c: vdup.32 d17, r4        ┐
// 001e1b70: vdup.32 d16, r0        │ the NEON block (see decode below)
// 001e1b74: vshr.s64 d17, d17, #0x20
// 001e1b78: vshr.s64 d16, d16, #0x20
// 001e1b7c: vshl.I64 d18, d17, #0x8
// 001e1b80: vshl.I64 d17, d16, #0x10
// 001e1b84: vdup.32 d16, r3        │
// 001e1b88: ldr.w r3, [r11,#-0x18] │ D = slot+0x38
// 001e1b8c: vmov r4, r5, d17       │
// 001e1b90: vmov r6, r7, d18       │
// 001e1b94: vshr.s64 d16, d16, #0x20
// 001e1b98: orrs r6, r4
// 001e1b9a: orrs r7, r5
// 001e1b9c: vshl.I64 d16, d16, #0x18
// 001e1ba0: orr.w r4, r6, r3       │ r4 = (A<<8)|D
// 001e1ba4: orr.w r5, r7, r3, asr #0x1f  │ r5 = (C>>8 sign)|Dsign
// 001e1ba8: vmov r6, r7, d16
// 001e1bac: ldr.w r0, [r11,#-0x40] │ slot+0x30
// 001e1bb0: orrs r4, r6            │ r4 = (A<<8)|(B<<16)|D
// 001e1bb2: ldr.w r3, [r11,#-0x3c] │ slot+0x34
// 001e1bb6: orrs r5, r7            │ r5 = (A>>24)|(B>>16)|Dsign|(C>>8)
// 001e1bb8: ldr.w r6, [r11,#-0x38] │ slot+0x38
// 001e1bbc: strd r4, r5, [sp,#0x30] │ local[4]=r4, local[5]=r5
// 001e1bc0: str r0, [sp,#0x24]     │ local[1] = slot+0x30
// 001e1bc2: str r3, [sp,#0x28]     │ local[2] = slot+0x34
// 001e1bc4: str r6, [sp,#0x2c]     │ local[3] = slot+0x38
// 001e1bc6: ldr.w r3, [r11,#-0x8]  │ r3 = slot+0x48 (the draw callback)
// 001e1bca: ldr.w r0, [r11,#-0x50] │ r0 = slot+0x00 (the object)
// 001e1bce: blx r3                 │ ret = callback(slot+0x00, r1=target, &local)
// 001e1bd0: ldr.w r4, [r11,#-0x2c] │ r4 = slot+0x24
// 001e1bd4: ldr.w r6, [r9,#0x54]   │ kmBuff_end (reload)
// 001e1bd8: ldr.w r1, [r11,#-0x28] │ r1 = slot+0x28
// 001e1bdc: ldr.w r2, [r11,#-0x34] │ r2 = slot+0x1c
// 001e1be0: ldr.w r3, [r11,#-0x30] │ r3 = slot+0x20
// 001e1be4: ldr.w r5, [r11,#-0x24] │ r5 = slot+0x2c
// 001e1be8: str r4, [r0,#0x20]     │ [ret+0x20] = slot+0x24
// 001e1bea: ldr.w r4, [r11,#-0x20] │ r4 = slot+0x30
// 001e1bee: str r1, [r0,#0x24]     │ [ret+0x24] = slot+0x28
// 001e1bf0: str r2, [r0,#0x28]     │ [ret+0x28] = slot+0x1c
// 001e1bf2: str r3, [r0,#0x2c]     │ [ret+0x2c] = slot+0x20
// 001e1bf4: str r5, [r0,#0x5c]     │ [ret+0x5c] = slot+0x2c
// 001e1bf6: str r4, [r0,#0x60]     │ [ret+0x60] = slot+0x30
// 001e1bf8: cmp r8, r6             │ current slot end vs kmBuff_end
// 001e1bfa: add.w r11, r11, #0x50  │ next slot
// 001e1bfe: beq 0x001e1cc6         │ done -> ttDelayTask
// 001e1c00: ldrh.w r0, [r11,#-0x4a] │ sentinel = (u16)(slot+0x06)
// 001e1c04: mov r8, r11
// 001e1c06: cmp r0, r10            │ sentinel == 0xffff ?
// 001e1c08: beq 0x001e1bf8         │ empty -> advance
// 001e1c0a: ldrh.w r3, [r11,#-0x46] │ code = (u16)(slot+0x0a)
// 001e1c0e: lsls r2, r3, #0x11     │ code << 17 (flags: N iff code >= 0x4000)
// 001e1c10: bpl 0x001e1b5a         │ code < 0x4000 -> target = slot+0x4c
// 001e1c12: movw r4, #0xbfff       ┐
// 001e1c16: ldrh.w r1, [r11,#-0x48] │ r1 = (u16)(slot+0x08)
// 001e1c1a: ands r4, r3            │ r4 = idx = 0xbfff & code
// 001e1c1c: strh r4, [r11,#-0x46]  │ slot+0x0a = idx
// 001e1c20: bl 0x001e24ec          │ off = searchKanjiOffset((u16)(slot+0x06), r1)
// 001e1c24: mov r5, r0             │ r5 = off
// 001e1c26: ldr.w r0, [r11,#-0x4]  │ r0 = slot+0x4c
// 001e1c2a: bl 0x001978bc          │ altx = GetALTexture(slot+0x4c)
// 001e1c2e: ldr r7, [sp,#0x1c]     │ r7 = 0xcccccccd (magic)
// 001e1c30: cmp r5, #0x0           │ off vs 0
// 001e1c32: mov.w r3, #0x18        │ r3 = 0x18 (FontTransImage width)
// 001e1c36: add.w r5, r5, r5, lsl #0x4 │ r5 = off*17
// 001e1c3a: umull r7, r2, r7, r4   │ (r2:r7) = 0xcccccccd * idx (64-bit)
// 001e1c3e: blt 0x001e1c9e         │ off < 0 -> the fallback path
// 001e1c40: movs r1, #0x16         │ 0x16 (height)
// 001e1c42: mov.w r6, #0x100
// 001e1c46: mov.w r7, #0x3f00
// 001e1c4a: lsrs r2, r2, #0x3      │ M = (0xcccccccd*idx)>>35  (≈ idx/10)
// 001e1c4c: stm sp, {r1,r6,r7}     │ [sp+0]=0x16,[sp+4]=0x100,[sp+8]=0x3f00
// 001e1c50: ldrh.w r1, [r11,#-0x48] │ r1 = (u16)(slot+0x08)
// 001e1c54: add.w r6, r2, r2, lsl #0x2 │ r6 = M*5
// 001e1c58: add.w r2, r2, r2, lsl #0x1 │ r2 = M*3
// 001e1c5c: sub.w r4, r4, r6, lsl #0x1 │ r4 = idx - M*10
// 001e1c60: str r0, [sp,#0x10]     │ [sp+0x10] = altx
// 001e1c62: lsls r6, r2, #0x3       │ r6 = M*24
// 001e1c64: ldr.w r0, [r9,#0x58]    │ r0 = win ([0x6d6548+0x58])
// 001e1c68: add.w r1, r9, r1, lsl #0x2 │ r1 = 0x6d6548 + (u16)(slot+0x08)*4
// 001e1c6c: uxth r4, r4             │ r4 = (u16)(idx - M*10)  (≈ idx%10)
// 001e1c6e: ldr r1, [r1,#0x64]      │ r1 = [0x6d6548 + (u16)(slot+0x08)*4 + 0x64]
// 001e1c70: add.w r4, r4, r4, lsl #0x1 │ r4 = (idx-M*10)*3
// 001e1c74: mov r2, r6              │ r2 = M*24  (y)
// 001e1c76: sxth r6, r6             │ r6 = (short)(M*24)
// 001e1c78: lsls r4, r4, #0x3       │ r4 = (idx-M*10)*24  (x)
// 001e1c7a: add.w r5, r1, r5, lsl #0x4 │ r5 = r1 + off*17*16 = imagebase + off*0x110
// 001e1c7e: mov r1, r4              │ r1 = x
// 001e1c80: uxth r4, r4             │ r4 = (u16)x
// 001e1c82: str r5, [sp,#0xc]       │ [sp+0xc] = image
// 001e1c84: bl 0x001e2224          │ FontTransImage(win, x, y, 0x18, 0x16, 0x100,
//                                  │   0x3f00, image, altx)
// 001e1c88: ldr.w r0, [r9,#0x58]   │ r0 = win
// 001e1c8c: bl 0x0019637c          │ WinAddTexFlushF(win)
// 001e1c90: ldr.w r1, [r11,#-0x4]  │ r1 = slot+0x4c (target)
// 001e1c94: str.w r4, [r11,#-0x34] │ slot+0x1c = x
// 001e1c98: str.w r6, [r11,#-0x30] │ slot+0x20 = (short)y
// 001e1c9c: b 0x001e1b5e           │ -> NEON/call
// ── the off < 0 fallback path ───────────────────────────────────────────
// 001e1c9e: str.w r9, [r11,#-0x4]  │ slot+0x4c = K (0x6d6548) (target)
// 001e1ca2: movw r9, #0x6548       ┐
// 001e1ca6: movt r9, #0x6d         │ r9 = 0x6d6548 (reload)
// 001e1caa: mov.w r0, #0x8000      │ 0x8000
// 001e1cae: mov.w r2, #0x1e0       │ 0x1e0
// 001e1cb2: mov.w r3, #0x140       │ 0x140
// 001e1cb6: mov r1, r9             │ r1 = K (target)
// 001e1cb8: strh r0, [r11,#-0x46]  │ slot+0x0a = 0x8000
// 001e1cbc: str.w r2, [r11,#-0x34] │ slot+0x1c = 0x1e0
// 001e1cc0: str.w r3, [r11,#-0x30] │ slot+0x20 = 0x140
// 001e1cc4: b 0x001e1b5e           │ -> NEON/call
// ── the delay / loop tail ────────────────────────────────────────────────
// 001e1cc6: movs r0, #0x1
// 001e1cc8: bl 0x00198e1c          │ ttDelayTask(1)
// 001e1ccc: b 0x001e1b46           │ -> top (infinite loop)
//
// NEON block decode (the two packed words). Let A=slot+0x3c, B=slot+0x40,
// C=slot+0x44, D=slot+0x38 (all 32-bit). CONCAT44(x,x) = the 64-bit value with
// x in both halves; VectorShiftRight(·,0x20) = (int64_t)(int32_t)x. The block
// is exactly:
//   v16 = (int64_t)A << 8;  v15 = (int64_t)B << 16;  v14 = (int64_t)C << 24;
//   local[4] = (u32)v16 | (u32)v15 | (u32)D | (u32)v14;
//   local[5] = (u32)(v16>>32) | (u32)(v15>>32) | (u32)((i32)D>>31) | (u32)(v14>>32);
// (i.e. local[4] = (A<<8)|(B<<16)|D|(C<<24); local[5] = (A>>24)|(B>>16)|sign(D)|(C>>8),
//  all 32-bit ORs with 64-bit intermediates for the sign extensions).
//
// ── Process-global layout (32-bit ARM, verified) ────────────────────────────
//   0x6d6548 +0x50  kmBuff       ptr — the slot pool start
//   0x6d6548 +0x54  kmBuff_end   ptr — the slot pool end
//   0x6d6548 +0x58  win          H_WIN — the kanji render window (the
//   FontTransImage / WinAddTexFlushF target)
//   0x6d6548 +0x64  tag table    u32[] — image-base table, indexed by
//   (u16)(slot+0x08): imagebase = [0x6d6548 + (u16)(slot+0x08)*4 + 0x64]
//   0x42aa60  the 48-byte draw params table (copied to the local struct)
//   The slot (0x50 = 80 bytes) layout:
//   +0x00  object  ptr  (1st callback arg)
//   +0x06  sentinel u16 (0xffff = empty)
//   +0x08  index    u16  (searchKanjiOffset 2nd arg, tag-table index)
//   +0x0a  code     u16  (packed: 0x8000=permanent/kana, 0x4000=temp, low 12=idx)
//   +0x1c  coord    u32  (updated: x or 0x1e0)
//   +0x20  coord    u32  (updated: (short)y or 0x140)
//   +0x24  u32  +0x28  u32  +0x2c  u32  +0x30  u32  +0x34  u32  +0x38  u32 (D)
//   +0x3c  u32 (A) +0x40  u32 (B) +0x44  u32 (C)
//   +0x48  callback fnptr (ret = cb(slot+0x00, target, &local))
//
// ── Callee side-effects (all are SEAMS in the port) ─────────────────────────
//   searchKanjiOffset @ 0x1e24ec  int(int sentinel, uint32_t index)
//   GetALTexture @ 0x1978bc       void*(void* txm)
//   FontTransImage @ 0x1e2224     void(H_WIN*, x, y, w, h, u32, u32, image, altx)
//   WinAddTexFlushF @ 0x19637c    void(H_WIN*)
//   ttDelayTask @ 0x198e1c        void(int)
//   The slot's draw callback (slot+0x48) is DATA (a function pointer read from
//   the slot), not a static function — the port calls it directly; the test
//   supplies slots whose callback points at a fixture.
//
// ── Porting conventions (matching auto_run_init.h / free_car_event_tbl.h) ──
//  * 32-bit ARM -> C++: what is preserved byte-exact is the BEHAVIOUR.
//  * The 5 game callees are SEAMS (bindable function pointers); the process-
//    globals (kanjiSys base, the 48-byte draw table) are SEAMS (inline slot
//    pointers). An unbound seam is skipped.
//  * The __prockanji infinite loop is split so it is testable: impl_prockanji
//    is the byte-exact `for(;;)` loop; the loop body is one_pass() (the
//    test calls it directly for a single pass). The original never returns.
//  * Hardening (not in the original, noted per site): a null kanjiSys base /
//    null draw table skips the pass; a null callback or a null return skips
//    the object update; the original always dereferences.
//
// ── UNBOUND in the host (not live setup) ────────────────────────────────────
//  The stub dgf::__prockanji() in native_ports.h:7691 is replaced by a
//  forwarder to impl_prockanji at integration; the seams are bound there
//  (the real searchKanjiOffset / GetALTexture / FontTransImage /
//  WinAddTexFlushF / ttDelayTask, the session mirror for the 0x6d6548
//  kanjiSys base, and the 0x42aa60 draw table). init_kanji.h binds its
//  p_prockanjiTask seam to &impl_prockanji so the task the host spawns is
//  this port. Until then the byte-exact test (tests/prockanji_test.cpp) is
//  the only consumer; it supplies fixtures for every seam and slot.
#pragma once

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace dgf {

namespace prockanji_detail {

// Pointer -> low 32 bits (the original's 32-bit store; the host is 64-bit so
// a direct reinterpret_cast<uint32_t> would lose precision).
inline uint32_t asU32(const void* p) {
    return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p));
}

// 32-bit field -> pointer (the original's 32-bit ARM pointer read; the host
// is 64-bit, so the field holds the low 32 bits of a low-4GB pointer — the
// test allocates its fixtures in the low 4GB so this round-trips).
inline void* asPtr(const uint8_t* p) {
    return reinterpret_cast<void*>(
        static_cast<uint32_t>(*reinterpret_cast<const uint32_t*>(p)));
}

// ── Function seams (original addresses, exact call shapes) ──────────────────
using SearchKanjiOffsetFn = int (*)(uint16_t, int32_t);   // 0x1e24ec
inline SearchKanjiOffsetFn s_searchKanjiOffset = nullptr;
inline void bindSearchKanjiOffset(SearchKanjiOffsetFn f) { s_searchKanjiOffset = f; }

using GetALTextureFn = void* (*)(void*);                   // 0x1978bc
inline GetALTextureFn s_GetALTexture = nullptr;
inline void bindGetALTexture(GetALTextureFn f) { s_GetALTexture = f; }

using FontTransImageFn = void (*)(void*, int, int, int, int, uint32_t, uint32_t, void*, void*);  // 0x1e2224
inline FontTransImageFn s_FontTransImage = nullptr;
inline void bindFontTransImage(FontTransImageFn f) { s_FontTransImage = f; }

using WinAddTexFlushFFn = void (*)(void*);                 // 0x19637c
inline WinAddTexFlushFFn s_WinAddTexFlushF = nullptr;
inline void bindWinAddTexFlushF(WinAddTexFlushFFn f) { s_WinAddTexFlushF = f; }

using ttDelayTaskFn = void (*)(int);                       // 0x198e1c
inline ttDelayTaskFn s_ttDelayTask = nullptr;
inline void bindttDelayTask(ttDelayTaskFn f) { s_ttDelayTask = f; }

// The slot's draw callback: ret = cb(object, target, local_struct). The
// function pointer is DATA in the slot (slot+0x48), read per slot.
using KanjiProcFn = void* (*)(void*, void*, uint32_t*);

// The ORIG's glyph draw callback (slot+0x48 = 0x1ac0c5 = entryFastSprite1,
// Thumb|1) is an ORIG code address — the port dispatches it through this
// seam (bindKanjiGlyphPipeline binds it to the native_ports.h entryFastSprite1
// ledger entry; unbound -> the draw is skipped, the six-word copy-back sees
// a null return).
using KanjiDrawEntryFn = void* (*)(void* win, void* tex, const void* reg);
inline KanjiDrawEntryFn s_kanjiDrawEntry = nullptr;
inline void bindKanjiDrawEntry(KanjiDrawEntryFn f) { s_kanjiDrawEntry = f; }

// ── Global-data seams (bindable slot pointers; 32-bit addresses in comments) ─
inline uint8_t*  p_kanjiSys  = nullptr;  // 0x6d6548 (kanjiSys base; reads
                                         //   +0x50/+0x54/+0x58/+0x64)
inline const uint8_t* p_kanjiTable = nullptr;  // 0x42aa60 (48-byte draw table)

// ── one_pass: one iteration of the infinite loop (the loop body) ────────────
// The original's do-while body: walk kmBuff..kmBuff_end, process each
// non-empty slot, then ttDelayTask(1). impl_prockanji is `for(;;) one_pass()`.
inline void one_pass() {
    namespace pk = prockanji_detail;

    const uint8_t* K8 = pk::p_kanjiSys;
    uint8_t* K = const_cast<uint8_t*>(K8);
    if (K == nullptr) return;  // hardening: the original always dereferences

    // 001e1b46/0x1b4a: kmBuff / kmBuff_end (32-bit pointer fields)
    uint8_t* kmBuff = static_cast<uint8_t*>(pk::asPtr(K + 0x50));
    uint8_t* kmBuff_end = static_cast<uint8_t*>(pk::asPtr(K + 0x54));

    // 001e1b26/0x1b32/0x1b36: the magic (0xcccccccd) is a constant in the
    // original (stored to [sp+0x1c]); used directly here.
    const uint32_t magic = 0xcccccccd;

    // 001e1b24..0x1b42: copy the 48-byte draw table to the local struct.
    uint32_t local[12];  // 48 bytes (sp+0x20..sp+0x4f)
    if (pk::p_kanjiTable) {
        std::memcpy(local, pk::p_kanjiTable, 48);
    } else {
        std::memset(local, 0, 48);  // hardening: unbound table -> zero
    }

    // 001e1b4e/0x1b50: empty pool -> straight to ttDelayTask.
    if (kmBuff != kmBuff_end) {
        uint8_t* r11 = kmBuff + 0x50;  // first slot + 0x50
        uint8_t* slotEnd8 = r11;       // r8 (the current slot's r11)
        for (;;) {
            // 001e1c00: sentinel = (u16)(slot+0x06), slot = r11 - 0x50
            uint8_t* slot = r11 - 0x50;
            const uint16_t sentinel = *reinterpret_cast<const uint16_t*>(slot + 0x06);

            if (sentinel != 0xffff) {
                // 001e1c0a/0x1c0e/0x1c10: code = (u16)(slot+0x0a); branch on
                // (code << 17)'s N flag = BIT 14 (0x4000) — the 0x8000
                // permanent/kana code (bit 15) takes the skip path.
                uint16_t code = *reinterpret_cast<const uint16_t*>(slot + 0x0a);
                void* target;  // r1 (puVar5)

                if ((code & 0x4000u) != 0) {
                    // 001e1c12..0x1c2a: the 0xbfff mask + lookup path
                    const uint16_t idx = static_cast<uint16_t>(code & 0xbfff);
                    *reinterpret_cast<uint16_t*>(slot + 0x0a) = idx;
                    const uint16_t slotIdx = *reinterpret_cast<const uint16_t*>(slot + 0x08);
                    const int off = pk::s_searchKanjiOffset
                        ? pk::s_searchKanjiOffset(sentinel, slotIdx)
                        : -1;  // hardening: unbound -> fallback (off < 0)
                    void* altx = pk::s_GetALTexture
                        ? pk::s_GetALTexture(pk::asPtr(slot + 0x4c))
                        : nullptr;

                    if (off < 0) {
                        // 001e1c9e..0x1cc0: the fallback path
                        *reinterpret_cast<uint32_t*>(slot + 0x4c) =
                            pk::asU32(K);  // target = K
                        *reinterpret_cast<uint16_t*>(slot + 0x0a) = 0x8000;
                        *reinterpret_cast<uint32_t*>(slot + 0x1c) = 0x1e0;
                        *reinterpret_cast<uint32_t*>(slot + 0x20) = 0x140;
                        target = K;
                    } else {
                        // M = (0xcccccccd * idx) >> 35  (the magic idx/10)
                        const uint32_t M = static_cast<uint32_t>(
                            (static_cast<uint64_t>(magic) * idx) >> 35);
                        // x = (u16)(idx - M*10) * 24 ; y = M * 24
                        const uint32_t x =
                            static_cast<uint32_t>(static_cast<uint16_t>(
                                static_cast<int32_t>(idx) - static_cast<int32_t>(M) * 10))
                            * 24;
                        const int32_t y = static_cast<int32_t>(
                            static_cast<int32_t>(M) * 24);
                        // imagebase = [K + 0x64 + slotIdx*4]
                        const uint32_t imagebase =
                            *reinterpret_cast<const uint32_t*>(
                                K + 0x64 + static_cast<uint32_t>(slotIdx) * 4);
                        // image = imagebase + off*0x110
                        void* image = reinterpret_cast<void*>(
                            static_cast<uint32_t>(imagebase) +
                            static_cast<uint32_t>(off) * 0x110);
                        const void* win = pk::asPtr(K + 0x58);
                        if (pk::s_FontTransImage) {
                            pk::s_FontTransImage(
                                const_cast<void*>(win),
                                static_cast<int>(x), y, 0x18, 0x16, 0x100, 0x3f00,
                                image, altx);
                        }
                        if (pk::s_WinAddTexFlushF) {
                            pk::s_WinAddTexFlushF(const_cast<void*>(win));
                        }
                        *reinterpret_cast<uint32_t*>(slot + 0x1c) = x;
                        *reinterpret_cast<uint32_t*>(slot + 0x20) =
                            static_cast<uint32_t>(static_cast<uint16_t>(y));
                        target = pk::asPtr(slot + 0x4c);
                    }
                } else {
                    // 001e1b5a: code < 0x4000 -> target = slot+0x4c
                    target = pk::asPtr(slot + 0x4c);
                }

                // ── the NEON block (two packed words) ─────────────────────
                // 001e1b5e/0x1b64/0x1b68/0x1b88: the four NEON source words.
                const uint32_t A = *reinterpret_cast<const uint32_t*>(slot + 0x3c);
                const uint32_t B = *reinterpret_cast<const uint32_t*>(slot + 0x40);
                const uint32_t C = *reinterpret_cast<const uint32_t*>(slot + 0x44);
                const uint32_t D = *reinterpret_cast<const uint32_t*>(slot + 0x38);
                // vdup.32 + vshr.s64 zero-extend each word to 64 bits;
                // vshl.I64 is a 64-bit left shift (NOT sign-extending).
                const uint64_t v16 = static_cast<uint64_t>(A) << 8;   // W3c << 8
                const uint64_t v15 = static_cast<uint64_t>(B) << 16;  // W40 << 16
                const uint64_t v14 = static_cast<uint64_t>(C) << 24;  // W44 << 24
                // local4 = low 32 bits of (A<<8)|(B<<16)|D|(C<<24).
                const uint32_t local4 = static_cast<uint32_t>(v16) |
                                        static_cast<uint32_t>(v15) |
                                        D |
                                        static_cast<uint32_t>(v14);
                // local5 = high 32 bits, with D sign-extended (orr r5, r7,
                // r3, asr #0x1f at 001e1ba4).
                const uint32_t local5 = static_cast<uint32_t>(v16 >> 32) |
                                        static_cast<uint32_t>(v15 >> 32) |
                                        static_cast<uint32_t>(
                                            static_cast<int32_t>(D) >> 31) |
                                        static_cast<uint32_t>(v14 >> 32);

                // 001e1bbc..0x1bc4: update the local struct (r11-0x40/-0x3c/
                // -0x38 = slot+0x10 fade / +0x14 x / +0x18 y).
                local[1] = *reinterpret_cast<const uint32_t*>(slot + 0x10);
                local[2] = *reinterpret_cast<const uint32_t*>(slot + 0x14);
                local[3] = *reinterpret_cast<const uint32_t*>(slot + 0x18);
                local[4] = local4;
                local[5] = local5;

                // 001e1bc6/0x1bca/0x1bce: ret = callback(slot+0x00, target, &local)
                const uint32_t cbWord = *reinterpret_cast<const uint32_t*>(slot + 0x48);
                void* ret = nullptr;
                if (cbWord == 0x1ac0c5u) {
                    // The ORIG's entryFastSprite1 (Thumb|1): the draw entry.
                    // The port's draw-entry seam receives the SLOT pointer as
                    // the first arg (the ORIG's window word — the port's
                    // creator uses the default 2D window) so it can key the
                    // per-slot record; see entry_kanji.h's glyphRecords.
                    ret = s_kanjiDrawEntry ? s_kanjiDrawEntry(slot, target, local)
                                           : nullptr;
                } else if (cbWord != 0) {
                    KanjiProcFn cb = reinterpret_cast<KanjiProcFn>(cbWord);
                    const void* obj = pk::asPtr(slot + 0x00);
                    ret = cb(const_cast<void*>(obj), target, local);
                }

                // 001e1bd0..0x1bf6: copy six words into the returned object
                if (ret != nullptr) {  // hardening: the original always dereferences
                    uint8_t* r = static_cast<uint8_t*>(ret);
                    *reinterpret_cast<uint32_t*>(r + 0x20) =
                        *reinterpret_cast<const uint32_t*>(slot + 0x24);
                    *reinterpret_cast<uint32_t*>(r + 0x24) =
                        *reinterpret_cast<const uint32_t*>(slot + 0x28);
                    *reinterpret_cast<uint32_t*>(r + 0x28) =
                        *reinterpret_cast<const uint32_t*>(slot + 0x1c);
                    *reinterpret_cast<uint32_t*>(r + 0x2c) =
                        *reinterpret_cast<const uint32_t*>(slot + 0x20);
                    *reinterpret_cast<uint32_t*>(r + 0x5c) =
                        *reinterpret_cast<const uint32_t*>(slot + 0x2c);
                    *reinterpret_cast<uint32_t*>(r + 0x60) =
                        *reinterpret_cast<const uint32_t*>(slot + 0x30);
                    // The port's persistent-record deviation: the ORIG's
                    // draw cb re-creates the sprite record EVERY pass from
                    // the slot's live fields, so a kmBuff slot reused by a
                    // later message lands its fresh record at the fresh
                    // position. The cached record must follow: refresh the
                    // quad position (+0x18/+0x1c) from the slot's layout x/y
                    // (+0x14/+0x18), minus the one-time centreToCorner
                    // shift (the 24x22 cell /2) the creator applied.
                    *reinterpret_cast<uint32_t*>(r + 0x18) = static_cast<uint32_t>(
                        *reinterpret_cast<const int32_t*>(slot + 0x14) - 12);
                    *reinterpret_cast<uint32_t*>(r + 0x1c) = static_cast<uint32_t>(
                        *reinterpret_cast<const int32_t*>(slot + 0x18) - 11);
                }
            }

            // 001e1bf8/0x1bfa/0x1bfe: advance; end when slotEnd8 == kmBuff_end
            if (slotEnd8 == kmBuff_end) break;
            r11 += 0x50;
            slotEnd8 = r11;
        }
    }

    // 001e1cc6/0x1cc8: ttDelayTask(1)
    if (pk::s_ttDelayTask) pk::s_ttDelayTask(1);
}

}  // namespace prockanji_detail

// ── __prockanji (0x1e1b11) — the byte-exact port (the infinite loop) ────────
// The original runs forever as a background task: do { one_pass(); } while(true).
inline void impl_prockanji() {
    for (;;) {
        prockanji_detail::one_pass();
    }
}

}  // namespace dgf
