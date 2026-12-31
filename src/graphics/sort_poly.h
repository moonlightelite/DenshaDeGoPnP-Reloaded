// src/graphics/sort_poly.h - the byte-exact port of sortPoly (0x1ae0d0), the
// per-frame poly-record dispatcher: it walks the global poly buffer
// (polyBuff -> poly_end, records of 0x7c bytes) and, for every enabled
// record whose flags word (rec[0x0c]) is non-negative, (a) applies the
// optional 9-vertex base-pointer delta fixup, (b) computes the vec2 scale
// (both words == 0x1000 -> ALVector2::One fast path, else
// (float)(int32)w * (1/4096) per component), (c) branches on bit 12 / bit
// 13 of the flags word: 4-color (RGBA byte expansion of one word at
// rec[0x1c] + 8 halfword vertices + primType 0) or 16-color (16 RGBA bytes
// from four words at rec[0x1c/0x28/0x34/0x40] + the raw 4 words of
// ALColor::White + 8 halfword vertices + primType 2), building a
// DALPrimCommand (0x78 bytes) on the stack and appending it via
// DALPrimAdd; (d) ALWAYS (for every non-skipped record, both paths AND the
// neither-bit fall-through) calls CRsuspend2DMan(win, rec) with
// win = *(uint32*)(rec[0x10]) as a pointer. Records with rec[0x04] == 0 or
// rec[0x0c] < 0 (signed) are skipped entirely (no fixup, no Add, no
// CRsuspend). DALPrimDrawStart is called FIRST, before any buffer check, so
// it runs even when the buffer is null or empty.
//
// Source of truth: Ghidra program `dgf` - sortPoly @ 0x1ae0d0 (Thumb,
// 392 instructions, entry at 0x1ae0d0, body to 0x1ae5ec; the fast-path
// stubs live at 0x1ae5d6..0x1ae5ee, 0x1ae5f0..0x1ae5fa,
// 0x1ae5fc..0x1ae608). Raw disassembly (GROUND TRUTH) verified
// instruction-by-instruction, including objdump re-disassembly of the raw
// binary for the delta-fixup, branch, 4-color, 16-color, epilogue and
// fast-path blocks.
//
// Frame: stmdb {r4-r10,lr} (40 bytes) + vpush {d8-d9} (16 bytes) +
// sub sp,#164 (0xa4) = 0xdc below the original SP (S). Key S-offsets
// (from the disasm; the command occupies S+0x28..S+0xa0, 0x78 bytes):
//   S+0x00/S+0x04  16-color normal scale scratch (W0/W1 words, dead)
//   S+0x08/S+0x0c  4-color normal scale scratch (W0/W1 words, dead)
//   S+0x10/S+0x14  pre-branch dead scale scratch (W0/W1 words)
//   S+0x18        pre-branch dead scale result AND the stub-A dead
//                 Assign destination (0x1ae5e2) - WRITTEN, NEVER READ;
//                 preserved as an observable seam call only
//   S+0x20        vec2 scale slot (both paths; stub-B/C destination,
//                 cmd.scale Assign source)
//   S+0x28        DALPrimCommand (0x78 bytes) - REUSED ACROSS RECORDS,
//                 never re-zeroed; unwritten bytes carry over from the
//                 previous record
//   S+0x2c..0x3a  cmd+0x04 point[8] (strh, 16-bit)
//   S+0x3c        cmd+0x14 primType (0 or 2)
//   S+0x40        cmd+0x18 scale[2] (Assign destination)
//   S+0x48..0x54  cmd+0x20: 4-color expanded RGBA (4 floats) / 16-color
//                 RAW ALColor::White words (4 x str.w)
//   S+0x58..0x94  cmd+0x30: 16-color color[16] (vstr floats)
//   S+0x98        cmd+0x70 drawPriority
//   S+0x9c        cmd+0x74 rotation
// NOTE: the command's +0x20 "texPtr" slot is NEVER written by either
// path - win (rec[0x10]) is loaded and immediately overwritten by the
// *(win + 0x334) screen deref; only the 4 floats / 4 White words above
// occupy that region.
//
// Decompiler misrenders corrected against the disasm (see the task notes):
// * The `FixedToFP(..., 0x20)` is NOT a fixed-point shift: the disasm does
//   str the two raw words, vldr.64 d16, vcvt.f32.s32 d16 (plain int->float),
//   vmul.f32 d16, d16, d8 with d8 = {1/4096, 1/4096} (0x39800000, the
//   literal-pool pair at 0x39800000/0x39800000). Ported as
//   (float)(int32_t)word * (1.0f/4096.0f).
// * The `(byte)(in_fpscr >> 0x16) & 3` argument on every VectorSignedToFloat
//   is a misrender of `vmrs apsr_nzcv, fpscr` arming the following
//   `it hi` / `it ls` conditional clamp. The real per-component sequence is
//   byte-extract -> vcvt.f32.s32 -> vmul.f32 sX, s18 -> vcmpe.f32 sX, s15
//   (s15 = 1.0f) -> (vmrs) -> clampsel.
// * The 16-color path stores 16 color floats + 4 White words (the
//   decompiler undercounted).
//
// Literal-pool constants (verified with objdump -M force-thumb against the
// raw binary):
//   0x1ae102: vldr.32 s19, [pc, #0x20] -> EA 0x1ae124 = 0x3B800000 = 1/256
//             (EXACT - kPriorityScale)
//   0x1ae0fe: vldr.32 s18, [pc, #0x20] -> EA 0x1ae120 = 0x3C008081 =
//             8421505/2^30 - the compiler's constant-fold of 2.0f/255.0f
//             (NOT 2/255 as a literal; the exact bits matter: 255*s18 =
//             2.0000001f, i.e. 255 does NOT land exactly on 1.0 without
//             the clamp - and 0x1000*(1/4096) == 1.0f exactly, which is
//             why the fast path constant-folds to ALVector2::One)
//   0x1ae10a: vldr.64 d8, [pc, #0xc]   -> EA 0x1ae118 = {0x39800000,
//             0x39800000} = {1/4096, 1/4096} (EXACT - kVec2Scale halves)
//   0x1ae1a8: vmov.f32 s15, #1.0f (the clamp threshold, immediate; the
//             16-color path re-moves s15 at 0x1ae33a)
//
// Seam calls per non-skipped record (EXACT order, verified):
//   pre-branch (both color paths AND neither-bit, if W0==W1==0x1000):
//     ALVector2Imp::Assign(S+0x18 /*dead*/, ALVector2::One)
//   4-color path: if fast -> ALVector2Imp::Assign(S+0x20, One),
//     else two float ops (no call); then ALVector2Imp::Assign(cmd.scale,
//     S+0x20); then DALPrimAdd(cmd);
//   16-color path: if fast -> ALVector2Imp::Assign(S+0x20, One) [recomputed
//     - the pre-branch result at S+0x18 is NOT reused], else two float ops;
//     then ALVector2Imp::Assign(cmd.scale, S+0x20); then DALPrimAdd(cmd);
//   then (all non-skipped records): CRsuspend2DMan(win, rec).
//   => 5 total ALVector2Imp::Assign call sites (2 pre-branch-ish per-path
//      fast stubs + 1 pre-branch dead + 2 cmd.scale) - the "5 call sites".
//
// Record layout (offsets within one 0x7c-byte record; verified):
//   0x00  u32  (not read by sortPoly)
//   0x04  u32  enabled - record skipped (entirely) when == 0
//   0x08  u32  priority word - (float)(int32) * (1/256) -> cmd.drawPriority
//   0x0c  u32  flags - signed: < 0 => skip; bit 12 (0x1000) => 4-color;
//          bit 13 (0x2000) => 16-color; neither => no DALPrimAdd
//   0x10  u32  win pointer - *(u32*)(win + 0x334) -> cmd.screen; also the
//          first CRsuspend2DMan argument (as a pointer)
//   0x14  u32  vertex slot 0 (low 16 bits -> point[0]); fixup dest
//   0x18  u32  vertex slot 1 -> point[1]; fixup dest
//   0x1c  u32  color word A (4-color: the only color word; 16-color: A)
//   0x20  u32  vertex slot 2 -> point[2]; fixup dest
//   0x24  u32  vertex slot 3 -> point[3]; fixup dest
//   0x28  u32  color word B (16-color; NOT a vertex slot)
//   0x2c  u32  vertex slot 4 -> point[4]; fixup dest
//   0x30  u32  vertex slot 5 -> point[5]; fixup dest
//   0x34  u32  color word C (16-color; NOT a vertex slot)
//   0x38  u32  vertex slot 6 -> point[6]; fixup dest
//   0x3c  u32  vertex slot 7 -> point[7]; fixup dest
//   0x40  u32  color word D (16-color; NOT a vertex slot)
//   0x4c  u32  scale word W0 (both 0x1000 => One fast path)
//   0x50  u32  scale word W1
//   0x54  u32  rotation - (u32) << 4 -> cmd.rotation
//   0x58  u32  delta - non-zero => 9-vertex base fixup
//   0x5c  u32  base B0      0x60 B1      0x64 B2      0x68 B3
//   0x6c  u32  base B4      0x70 B5      0x74 B6      0x78 B7
//
// Delta fixup (0x1ae274..0x1ae2c0, executed BEFORE the color/vertex
// extraction; store order below is the exact instruction order):
//   rec[0x14] = B0 + delta   (0x1ae29a)
//   rec[0x18] = B1 + B0      (0x1ae2a8)   <- B0, not delta
//   rec[0x24] = B3 + B0      (0x1ae2b0)
//   rec[0x30] = B5 + B0      (0x1ae2b2)
//   rec[0x3c] = B0 + B7      (0x1ae2b6)
//   rec[0x20] = B2 + delta   (0x1ae2b8)
//   rec[0x2c] = B4 + delta   (0x1ae2bc)
//   rec[0x38] = B6 + delta   (0x1ae2c0)
//   (The decompiler rendered all 8 as "+ delta" - WRONG for 0x18/0x24/
//   0x30/0x3c; the disasm is unambiguous.)
//
// 4-color path (0x1ae128..0x1ae246; fast stub B at 0x1ae5f0..0x1ae60a):
//   W0 = rec[0x4c] (0x1ae128), W1 = rec[0x50] (0x1ae12a);
//   0x1ae12c: cmp W0, #0x1000; 0x1ae130: beq stub B; stub B (0x1ae5f0):
//   cmp W1, #0x1000 - bne normal; fast: r9 = S+0x20, r1 = One
//   (movw/movt 0x733640), r0 = S+0x20, bl Assign, b 0x1ae14c.
//   fast (W0==W1==0x1000): Assign(vec2, One).
//   normal: str W0 -> S+0x08, str W1 -> S+0x0c, vldr d16, vcvt, vmul d8,
//   vstr -> S+0x20; i.e. vec2[i] = (float)(int32)Wi * (1/4096) (no call).
//   Command construction (win is NEVER stored in the command):
//   0x1ae14c: r3 = rec[0x10] (win); 0x1ae14e: r1 = r9 = S+0x20 (vec2);
//   0x1ae150: r2 = 0; 0x1ae152: r9 = S+0xa0; 0x1ae156: r0 = S+0x40;
//   0x1ae158: str r2 -> S+0x3c (primType = 0);
//   0x1ae15a: r3 = *(win + 0x334); 0x1ae162: str.w r3, [r9, #-0x78]!
//   -> S+0x28 (screen), r9 -> S+0x28 (command base for DALPrimAdd);
//   0x1ae166: bl Assign(r0 = S+0x40 = cmd.scale, r1 = S+0x20 = vec2).
//   A = rec[0x1c] (sl, loaded unconditionally at 0x1ae2e6 in the
//   pre-branch block, fast or normal flow); b0..b3 = bytes 0..3 of A
//   (b3 = TOP byte, lsr #24):
//     cmd.color4[0] = clamp_hi((float)(int32)b0 * s18)  (vcmpe 0x1ae1b4,
//         vmovhi 0x1ae1c4; vstr 0x1ae22c -> S+0x48 = cmd+0x20)
//     cmd.color4[1] = clamp_hi((float)(int32)b1 * s18)  (vcmpe 0x1ae1be,
//         vmovhi 0x1ae1d6; vstr 0x1ae234 -> S+0x4c)
//     cmd.color4[2] = clamp_hi((float)(int32)b2 * s18)  (vcmpe 0x1ae1d0,
//         vmovhi 0x1ae202; vstr 0x1ae238 -> S+0x50)
//     cmd.color4[3] = clamp_ls((float)(int32)b3 * s18)  (vcmpe 0x1ae1e2,
//         it ls 0x1ae20a, vmovls 0x1ae20c; vstr 0x1ae23c -> S+0x54)
//     where clamp_hi(f) = (f > 1.0f) ? 1.0f : f;
//           clamp_ls(f) = (f <= 1.0f) ? f : 1.0f;   (ARM LS = lower-or-
//           same; C++ (f <= 1.0f) reproduces the NaN behavior exactly)
//   cmd.drawPriority = (float)(int32)(int32)rec[0x08] * (1/256)
//     (vldr s4 [r4,#8] @0x1ae194, vcmpe-free: vcvt 0x1ae1b0, vmul s19
//     0x1ae1da, vstr 0x1ae240 -> S+0x98)
//   cmd.rotation = (int32)((u32)rec[0x54] << 4)  (0x1ae1b8/0x1ae1cc,
//     str 0x1ae244 -> S+0x9c)
//   point[0..7] = (int16)(low16 of the fixed rec words at 0x14, 0x18,
//     0x20, 0x24, 0x2c, 0x30, 0x38, 0x3c) - strh 0x1ae210..0x1ae230 ->
//     S+0x2c..S+0x3a. The words at 0x28/0x34/0x40 are color B/C/D, NOT
//     vertices.
//   0x1ae246: bl DALPrimAdd(r0 = S+0x28).
//
// 16-color path (0x1ae2f2..0x1ae5c6; fast stub C at 0x1ae60c..0x1ae620):
//   W0 = rec[0x4c] (0x1ae2f2), W1 = rec[0x50] (0x1ae2f4);
//   0x1ae2f6: cmp W0, #0x1000; 0x1ae2fa: beq stub C; stub C (0x1ae60c):
//   cmp W1, #0x1000 - bne normal; fast: r9 = S+0x20, r1 = One, r0 = r9,
//   bl Assign, b 0x1ae316.
//   vec2 setup: fast (W0==W1==0x1000) -> Assign(vec2, One) [RECOMPUTED -
//     the pre-branch dead store at S+0x18 is NOT the source]; normal ->
//     str W0 -> S+0x00, str W1 -> S+0x04, vld1.64 d16 (0x1ae306), vcvt,
//     vmul d8, vstr -> S+0x20; same two float ops as the 4-color normal.
//   Command construction (no texPtr store - win is dereffed and lost):
//   0x1ae316: r3 = rec[0x10] (win); 0x1ae318: r1 = S+0x20 (vec2);
//   0x1ae31a: r0 = S+0x40 (cmd.scale); 0x1ae31c: r9 = S+0xa0;
//   0x1ae320: r2 = 2 (primType); 0x1ae326: r3 = *(win + 0x334);
//   0x1ae32a: str r2 -> S+0x3c; 0x1ae32c: str.w r3, [r9, #-0x78]!
//   -> S+0x28 (screen), r9 -> S+0x28;
//   0x1ae330: bl Assign(r0 = S+0x40, r1 = S+0x20);
//   0x1ae336: r0 = r9 = S+0x28 (command base for DALPrimAdd).
//   A = rec[0x1c] (0x1ae334), B = rec[0x28] (0x1ae338), C = rec[0x34]
//   (0x1ae3aa), D = rec[0x40] (0x1ae3ea) - bytes little-endian
//   (b0 = w & 0xff ... b3 = w >> 24):
//     cmd.color[0..3]   = A bytes 0..3, each clamp_hi
//     cmd.color[4..7]   = B bytes 0..3, each clamp_hi
//     cmd.color[8..11]  = C bytes 0..3, each clamp_hi
//     cmd.color[12..14] = D bytes 0..2, each clamp_hi
//     cmd.color[15] = clamp_ls(D byte 3)   (it ls 0x1ae582, vmovls
//     0x1ae584 - the ONLY ls component in the whole function besides the
//     4-color b3); all 16 vstr's 0x1ae3ec..0x1ae5bc -> S+0x58..S+0x94
//     (cmd+0x30..+0x6c).
//   cmd.color4[0..3] = the RAW 32-bit words of ALColor::White (r6 =
//     0x7312dc; 4 x ldr + str.w, 0x1ae562..0x1ae598 - verbatim memory
//     copy into S+0x48..S+0x54 = cmd+0x20, NOT float ops).
//   drawPriority / rotation / 8 vertices: SAME values as the 4-color
//   path (same record offsets, same 8 vertex slots).
//   0x1ae5c6: bl DALPrimAdd(r0 = S+0x28).
//
// Advance (0x1ae24a..0x1ae25c): CRsuspend2DMan(win, rec) (r0 = rec[0x10]
// as pointer, r1 = rec; for every non-skipped record, including
// neither-bit - the 4-color falls through, the 16-color b's, the
// neither-bit bpl's to it), then: 0x1ae252: r3 = *poly_end (reloaded
// from [r8+8]); 0x1ae256: rec += 0x7c (adds r4, #124); 0x1ae25a:
// cmp r3, r4; 0x1ae25c: bls out (continue only while rec < poly_end).
// Entry guard: polyBuff non-null (0x1ae0ea cmp r4, #0) AND polyBuff <
// poly_end (0x1ae0f4 cmp r4, r3; bcs out). The pld prefetches
// (0x1ae262 [rec+0x80], 0x1ae278/0x1ae284 [r5], 0x1ae322 [rec+0x94];
// r5 = a separate prefetch cursor, init polyBuff+0xd4 @0x1ae10e,
// +0x7c per iteration) are unobservable - omitted.
//
// 64-bit re-implementation: the DALPrimCommand is the shared struct from
// dal_prim.h (byte-identical 0x78 layout); the original's fixed-address
// process globals become bindable slot pointers; the four sub-calls become
// bindable function pointers (null-guarded: an unbound seam is skipped).
// The win dereference (win + 0x334) is raw data access (not a seam) - the
// original dereferences unconditionally, so the port does too (a win of 0
// faults in both).
// The command slot is function-scoped and deliberately NOT re-zeroed
// between records: the original reuses the same stack slot per record and
// DALPrimAdd copies all 0x78 bytes, so unwritten bytes carry over from the
// previous record (observable). Only deviation: for the FIRST record of a
// call the port's unwritten bytes are zero where the original had
// unreproducible caller-stack garbage.

#ifndef GFX_SORT_POLY_H_
#define GFX_SORT_POLY_H_

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>

#include "dal_prim.h"

namespace dgf {
namespace gfx {

namespace sortpoly_detail {

// -- Constants (from the .text literal pool, verified with objdump) -------
inline constexpr float kColorScale = 0.0078431372755152586f;
//  0x3C008081 = 8421505/2^30, the compiler's constant-fold of 2/255f
//  (s18, vldr.32 [pc,#0x20] @ 0x1ae0fe).
inline constexpr float kPriorityScale = 0.00390625f;
//  0x3B800000 = 1/256 exact (s19, @ 0x1ae102).
inline constexpr float kVec2Scale = 0.000244140625f;
//  0x39800000 = 1/4096 exact (each half of d8, @ 0x1ae10a).

// -- Function seams --------------------------------------------------------
using DalPrimDrawStartFn = void (*)();
//  DALPrimDrawStart @ 0x19b65c - per-frame prim GC scan.
using ALVector2AssignFn = void (*)(float* dst, const float* src);
//  ALVector2Imp::Assign @ 0x2824b0 - copy 2 floats (vld1.64 -> vst1.64).
//  5 call sites in the original.
using DalPrimAddFn = void (*)(const DALPrimCommand* cmd);
//  DALPrimAdd @ 0x19b814 - vector<DALPrimCommand>::emplace_back; copies
//  the full 0x78-byte command.
using CrSuspend2DManFn = void (*)(void* hWin, const void* rec);
//  CRsuspend2DMan @ 0x1af540 - suspends the 2D manager for the record's
//  window; writes *hWin = rec[0] (0x1af552-58).

inline DalPrimDrawStartFn s_dalPrimDrawStart = nullptr;
inline ALVector2AssignFn s_alVector2Assign = nullptr;
inline DalPrimAddFn s_dalPrimAdd = nullptr;
inline CrSuspend2DManFn s_crSuspend2DMan = nullptr;

inline void bindDalPrimDrawStart(DalPrimDrawStartFn f) {
  s_dalPrimDrawStart = f;
}
inline void bindALVector2Assign(ALVector2AssignFn f) {
  s_alVector2Assign = f;
}
inline void bindDalPrimAdd(DalPrimAddFn f) {
  s_dalPrimAdd = f;
}
inline void bindCrSuspend2DMan(CrSuspend2DManFn f) {
  s_crSuspend2DMan = f;
}

// (2026-10-29) The win-handle rehydration: the record's +0x10 word holds a
// 32-bit handle (the port convention — the sprite paths and entryFastBox
// register via spRegisterHandle; on 64-bit hosts the truncated value can't
// be dereferenced directly). Unbound = the raw 32-bit value (the identity
// on 32-bit targets where the handle IS the pointer). A handle that
// resolves to null skips the record (the ORIG would fault on the
// *(win + 0x334) read of an invalid window).
using WinResolveFn = void* (*)(uint32_t);
inline WinResolveFn s_winResolve = nullptr;
inline void bindWinResolve(WinResolveFn f) { s_winResolve = f; }

inline void* resolveWin(uint32_t h) {
  return s_winResolve ? s_winResolve(h)
                      : reinterpret_cast<void*>((uintptr_t)h);
}

// -- Global-data seams ------------------------------------------------------
inline uint8_t** p_polyBuff = nullptr;
//  0x6cf5a0 - start of the poly record array (records are MUTABLE: the
//  delta fixup writes back into them).
inline const uint8_t** p_polyEnd = nullptr;
//  0x6cf5a8 - one past the last record.
inline const float* p_alColorWhite = nullptr;
//  0x7312dc - ALColor::White (4 floats; copied raw into the 16-color
//  command's color4 region).
inline const float* p_alVector2One = nullptr;
//  0x733640 - ALVector2::One (2 floats; the Assign fast-path source).

inline void bindPolyBuff(uint8_t** p) { p_polyBuff = p; }
inline void bindPolyEnd(const uint8_t** p) { p_polyEnd = p; }
inline void bindALColorWhite(const float* p) { p_alColorWhite = p; }
inline void bindALVector2One(const float* p) { p_alVector2One = p; }

// -- Clamp helpers (mirror the vmrs apsr,fpscr + it hi / it ls sequence) ---
inline float clampHi(float f) { return (f > 1.0f) ? 1.0f : f; }
//  ARM HI after vcmpe.f32 vs 1.0f: f > 1.0 (NaN -> no clamp). C++ `>` on
//  NaN is false: identical.
inline float clampLs(float f) { return (f <= 1.0f) ? f : 1.0f; }
//  ARM LS: f < 1.0 or f == 1.0 (NaN -> clamp to 1.0). C++ `<=` on NaN is
//  false -> 1.0: identical.

// -- Record accessors --------------------------------------------------------
inline uint32_t recU32(const uint8_t* rec, size_t off) {
  return reinterpret_cast<const uint32_t*>(rec)[off >> 2];
}
inline void recW32(uint8_t* rec, size_t off, uint32_t v) {
  reinterpret_cast<uint32_t*>(rec)[off >> 2] = v;
}

// The command's color4 region lives at +0x20 (4-color: expanded RGBA;
// 16-color: raw ALColor::White words) - distinct from the color[16] region
// at +0x30, per the verified stack layout.
inline float* cmdColor4(DALPrimCommand& cmd) {
  return reinterpret_cast<float*>(reinterpret_cast<uint8_t*>(&cmd) + 0x20);
}

} // namespace sortpoly_detail

// 0x1ae0d0: sortPoly(void)
inline void impl_sortPoly() {
  using namespace sortpoly_detail;

  // 0x1ae0e2: bl DALPrimDrawStart - BEFORE the buffer checks (runs even
  // when the buffer is null/empty).
  if (s_dalPrimDrawStart) s_dalPrimDrawStart();

  // 0x1ae0e6: r4 = [r8] (polyBuff); 0x1ae0ea: cmp r4, #0; beq out;
  // 0x1ae0f0: r3 = [r8+8] (poly_end); 0x1ae0f4: cmp r4, r3;
  // 0x1ae0f6: bcs out - enter only when polyBuff non-null AND
  // polyBuff < poly_end.
  const uint8_t* const poly_end = p_polyEnd ? *p_polyEnd : nullptr;
  uint8_t* polyBuff = (p_polyBuff && poly_end) ? *p_polyBuff : nullptr;
  if (!polyBuff || polyBuff >= poly_end) return;

  // 0x1ae0fa/0x1ae106: r6 = 0x7312dc (ALColor::White); the One pointer
  // (0x733640) is built movw/movt inside stubs A/B/C. Fixed addresses in
  // the original; data seams here. An unbound data slot disables the
  // calls that consume it (null-guard convention).
  const float* const white = p_alColorWhite;
  const float* const one = p_alVector2One;

  // Original frame slots (S = original SP): the command is REUSED across
  // records without re-zeroing (the original never touches the unwritten
  // bytes; DALPrimAdd copies all 0x78). First record of a call: zero
  // here where the original had caller-stack garbage (documented
  // deviation). The vec2 scale and the pre-branch dead store live in
  // fixed frame slots too; they are written and never read in the
  // original.
  DALPrimCommand cmd{};  // S+0x28, 0x78 bytes
  float vec2[2];         // S+0x20
  float deadScale[2];    // S+0x18 (dead store target)

  uint8_t* rec = polyBuff;
  do {
    // 0x1ae260: r3 = rec[0x04]; 0x1ae266: cmp r3, #0; beq ADVANCE
    // 0x1ae26a: r9 = (int32)rec[0x0c]; 0x1ae26e/272: cmp r9, #0;
    // blt ADVANCE (signed - negative flags skip the record)
    const uint32_t enabled = recU32(rec, 0x04);
    const int32_t flags = (int32_t)recU32(rec, 0x0c);
    if (enabled != 0 && flags >= 0) {
      // -- Delta fixup (0x1ae274..0x1ae2c0) - BEFORE any extraction ---
      // 0x1ae274: lr = rec[0x58]; cmp lr, #0; beq pre-branch
      {
        const uint32_t delta = recU32(rec, 0x58);
        if (delta != 0) {
          // 0x1ae282: r3=B0(0x5c); 0x1ae288: r0=B1(0x60);
          // 0x1ae28a: r7=B5(0x70); 0x1ae290: r1=B3(0x68);
          // 0x1ae294: ip=B2(0x64); 0x1ae29e: r7=B7(0x78);
          // 0x1ae2a2: sl=B4(0x6c); 0x1ae2aa: r0=B6(0x74)
          const uint32_t B0 = recU32(rec, 0x5c);
          const uint32_t B1 = recU32(rec, 0x60);
          const uint32_t B2 = recU32(rec, 0x64);
          const uint32_t B3 = recU32(rec, 0x68);
          const uint32_t B4 = recU32(rec, 0x6c);
          const uint32_t B5 = recU32(rec, 0x70);
          const uint32_t B6 = recU32(rec, 0x74);
          const uint32_t B7 = recU32(rec, 0x78);
          recW32(rec, 0x14, B0 + delta);  // 0x1ae29a
          recW32(rec, 0x18, B1 + B0);     // 0x1ae2a8
          recW32(rec, 0x24, B3 + B0);     // 0x1ae2b0
          recW32(rec, 0x30, B5 + B0);     // 0x1ae2b2
          recW32(rec, 0x3c, B0 + B7);     // 0x1ae2b6
          recW32(rec, 0x20, B2 + delta);  // 0x1ae2b8
          recW32(rec, 0x2c, B4 + delta);  // 0x1ae2bc
          recW32(rec, 0x38, B6 + delta);  // 0x1ae2c0
        }
      }

      // -- Pre-branch scale check (0x1ae2c2..0x1ae2f0) -----------------
      // 0x1ae2c2/2c4: r3 = W0 = rec[0x4c], r2 = W1 = rec[0x50];
      // 0x1ae2c6: cmp r3, #0x1000; 0x1ae2ca: beq stub A.
      // stub A (0x1ae5d6): cmp r2, #0x1000 - bne 0x1ae2ce (normal);
      //   fast: r1 = One (movw 0x3640 / movt 0x73), r0 = S+0x18,
      //   bl Assign (DEAD store), r3 = rec[0x0c] (flags), b 0x1ae2e4.
      // normal (0x1ae2ce): str W0 -> S+0x10, r3 = r9 (flags),
      //   str W1 -> S+0x14, vldr d16, vcvt, vmul d8, vstr -> S+0x18
      //   (dead scale - written, never read).
      // 0x1ae2e4: lsls r2, r3, #19; 0x1ae2e6: sl = rec[0x1c] (A -
      //   loaded on BOTH flows); 0x1ae2ea: bmi 0x1ae128 (bit 12 set ->
      //   4-color); 0x1ae2ee: lsls r3, r3, #18; 0x1ae2f0:
      //   bpl 0x1ae24a (bit 13 clear -> tail).
      {
        const uint32_t w0 = recU32(rec, 0x4c);
        const uint32_t w1 = recU32(rec, 0x50);
        if (w0 == 0x1000 && w1 == 0x1000 && s_alVector2Assign && one) {
          s_alVector2Assign(deadScale, one);  // stub A - dead store
        }
        // normal: dead float ops (no observable effect) - omitted.
      }

      // -- Branch on flags bits (bit 12 / bit 13) ----------------------
      // (2026-10-29) The win handle resolves BEFORE the branch (the ORIG
      // loads rec[0x10] inside each path at 0x1ae14c/0x1ae31e — same
      // record, no intervening mutation); an unresolvable handle skips
      // the record (64-bit hosts: a truncation without a sidecar entry).
      void* winP = resolveWin(recU32(rec, 0x10));
      if (winP != nullptr && (flags & 0x1000) != 0) {
        // =============== 4-COLOR PATH (0x1ae128..0x1ae246) ============
        // 0x1ae128/12a: W0/W1 re-read; 0x1ae12c: cmp W0, #0x1000;
        // 0x1ae130: beq stub B (0x1ae5f0: cmp W1, #0x1000 - bne
        // 0x1ae134 normal; fast: r9 = S+0x20, r1 = One, r0 = r9,
        // bl Assign, b 0x1ae14c).
        {
          const uint32_t W0 = recU32(rec, 0x4c);
          const uint32_t W1 = recU32(rec, 0x50);
          if (W0 == 0x1000 && W1 == 0x1000) {
            if (s_alVector2Assign && one)
              s_alVector2Assign(vec2, one);  // stub B
          } else {
            // 0x1ae134..0x1ae148: str W0 -> S+0x08, r9 = S+0x20,
            // str W1 -> S+0x0c, vldr d16, vcvt.f32.s32, vmul d8,
            // vstr d16 -> S+0x20
            vec2[0] = (float)(int32_t)W0 * kVec2Scale;
            vec2[1] = (float)(int32_t)W1 * kVec2Scale;
          }
        }
        // 0x1ae14c..0x1ae166: command construction (win is dereffed,
        // never stored):
        // 0x1ae14c: r3 = rec[0x10] (win); 0x1ae14e: r1 = r9 = S+0x20;
        // 0x1ae150: r2 = 0; 0x1ae152: r9 = S+0xa0; 0x1ae156:
        // r0 = S+0x40; 0x1ae158: str r2 -> S+0x3c (primType = 0);
        // 0x1ae15a: r3 = *(win + 0x334); 0x1ae162:
        // str.w r3, [r9, #-0x78]! -> S+0x28 (screen), r9 -> S+0x28;
        // 0x1ae166: bl Assign(r0 = S+0x40, r1 = S+0x20)
        {
          const uint32_t* winObj = static_cast<const uint32_t*>(winP);
          cmd.screen = winObj[0x334 >> 2];
          cmd.primType = 0;
          if (s_alVector2Assign)
            s_alVector2Assign(cmd.scale, vec2);
          // 0x1ae15e/16a/16e/172: b2 = ubfx(sl, 16, 8) -> s13;
          // b0 = uxtb(sl) -> s11; b1 = ubfx(sl, 8, 8) -> s12;
          // b3 = sl lsr 24 (TOP byte) -> s14; each: vcvt.f32.s32,
          // vmul s18, vcmpe vs s15 (1.0f): it hi for b0 (0x1ae1c4),
          // b1 (0x1ae1d6), b2 (0x1ae202); it ls for b3
          // (vmovls s15, s14 @0x1ae20c); vstr -> S+0x48/4c/50/54
          // (cmd+0x20..+0x2c)
          {
            const uint32_t A = recU32(rec, 0x1c);
            const uint32_t b0 = A & 0xff;
            const uint32_t b1 = (A >> 8) & 0xff;
            const uint32_t b2 = (A >> 16) & 0xff;
            const uint32_t b3 = A >> 24;
            float* c4 = cmdColor4(cmd);
            c4[0] = clampHi((float)(int32_t)b0 * kColorScale);
            c4[1] = clampHi((float)(int32_t)b1 * kColorScale);
            c4[2] = clampHi((float)(int32_t)b2 * kColorScale);
            c4[3] = clampLs((float)(int32_t)b3 * kColorScale);
          }
          // 0x1ae194: s4 = vldr rec[0x08]; 0x1ae1b0: vcvt;
          // 0x1ae1da: vmul s19; 0x1ae240: vstr -> S+0x98 (cmd+0x70)
          cmd.drawPriority =
              (float)(int32_t)recU32(rec, 0x08) * kPriorityScale;
          // 0x1ae1b8: r3 = rec[0x54]; 0x1ae1cc: r3 <<= 4;
          // 0x1ae244: str -> S+0x9c (cmd+0x74)
          cmd.rotation = (int32_t)(recU32(rec, 0x54) << 4);
          // 0x1ae1e6..0x1ae1fe: r7=rec[0x14], fp=rec[0x18],
          // sl=rec[0x20], r9=rec[0x24], ip=rec[0x2c], lr=rec[0x30],
          // r1=rec[0x38], r2=rec[0x3c]; 0x1ae210..0x1ae230:
          // strh -> S+0x2c..S+0x3a (cmd+0x04..+0x13); the 0x28/0x34/
          // 0x40 words are color B/C/D, not vertices
          static const size_t kVertOff[8] = {0x14, 0x18, 0x20, 0x24,
                                             0x2c, 0x30, 0x38, 0x3c};
          for (int i = 0; i < 8; ++i)
            cmd.point[i] = (int16_t)(recU32(rec, kVertOff[i]) & 0xffff);
          // 0x1ae17e: r0 = r9 = S+0x28 (command base);
          // 0x1ae246: bl DALPrimAdd
          if (s_dalPrimAdd) s_dalPrimAdd(&cmd);
        }
      } else if (winP != nullptr && (flags & 0x2000) != 0) {
        // ============= 16-COLOR PATH (0x1ae2f2..0x1ae5c6) ============
        // 0x1ae2f2/2f4: W0/W1; 0x1ae2f6: cmp W0, #0x1000;
        // 0x1ae2fa: beq stub C (0x1ae60c: cmp W1, #0x1000 - bne
        // 0x1ae2fe normal; fast: r9 = S+0x20, r1 = One, r0 = r9,
        // bl Assign, b 0x1ae316).
        {
          const uint32_t W0 = recU32(rec, 0x4c);
          const uint32_t W1 = recU32(rec, 0x50);
          if (W0 == 0x1000 && W1 == 0x1000) {
            // stub C (0x1ae60c..0x1ae620): Assign(S+0x20, One)
            if (s_alVector2Assign && one)
              s_alVector2Assign(vec2, one);
          } else {
            // 0x1ae2fe..0x1ae312: str W0 -> S+0x00, r9 = S+0x20,
            // str W1 -> S+0x04, vld1.64 d16, vcvt.f32.s32, vmul d8,
            // vstr d16 -> S+0x20 (RECOMPUTED - the pre-branch dead
            // store at S+0x18 is NOT the source)
            vec2[0] = (float)(int32_t)W0 * kVec2Scale;
            vec2[1] = (float)(int32_t)W1 * kVec2Scale;
          }
        }
        // 0x1ae316..0x1ae336: command construction (no texPtr store -
        // win is dereffed and lost):
        // 0x1ae316: r3 = rec[0x10] (win); 0x1ae318: r1 = S+0x20;
        // 0x1ae31a: r0 = S+0x40; 0x1ae31c: r9 = S+0xa0;
        // 0x1ae320: r2 = 2 (primType); 0x1ae326:
        // r3 = *(win + 0x334); 0x1ae32a: str r2 -> S+0x3c;
        // 0x1ae32c: str.w r3, [r9, #-0x78]! -> S+0x28 (screen),
        // r9 -> S+0x28; 0x1ae330: bl Assign(r0 = S+0x40, r1 = S+0x20);
        // 0x1ae336: r0 = r9 = S+0x28 (command base)
        {
          const uint32_t* winObj = static_cast<const uint32_t*>(winP);
          cmd.screen = winObj[0x334 >> 2];
          cmd.primType = 2;
          if (s_alVector2Assign)
            s_alVector2Assign(cmd.scale, vec2);
          // 0x1ae334: A = rec[0x1c]; 0x1ae338: B = rec[0x28];
          // 0x1ae3aa: C = rec[0x34]; 0x1ae3ea: D = rec[0x40]; 16 byte
          // components, each: vcvt.f32.s32, vmul s18, vcmpe vs s15:
          // it hi for all except D.byte3; it ls for D.byte3
          // (vmovls s15, s14 @0x1ae584); 16 vstr's @0x1ae3ec..0x1ae5bc
          // -> S+0x58..S+0x94 (cmd+0x30..+0x6c)
          {
            const uint32_t A = recU32(rec, 0x1c);
            const uint32_t B = recU32(rec, 0x28);
            const uint32_t C = recU32(rec, 0x34);
            const uint32_t D = recU32(rec, 0x40);
            const uint32_t words[4] = {A, B, C, D};
            float* col = cmd.color;
            for (int w = 0; w < 4; ++w) {
              for (int b = 0; b < 4; ++b) {
                const uint32_t byte = (words[w] >> (8 * b)) & 0xff;
                const float f = (float)(int32_t)byte * kColorScale;
                col[w * 4 + b] =
                    (w == 3 && b == 3) ? clampLs(f) : clampHi(f);
              }
            }
          }
          // 0x1ae562..0x1ae598: ip/lr/fp/sl = [r6+0/4/8/12]
          // (r6 = 0x7312dc = ALColor::White); 4 x str.w ->
          // S+0x48/4c/50/54 (cmd+0x20..+0x2c) - the RAW words verbatim,
          // NOT float ops.
          if (white) std::memcpy(cmdColor4(cmd), white, 16);
          // 0x1ae4cc: s4 = vldr rec[0x08]; 0x1ae512: vcvt;
          // 0x1ae550: vmul s19; 0x1ae5c0: vstr -> S+0x98 (cmd+0x70)
          cmd.drawPriority =
              (float)(int32_t)recU32(rec, 0x08) * kPriorityScale;
          // 0x1ae52e: r3 = rec[0x54]; 0x1ae542: r3 <<= 4;
          // 0x1ae5c4: str -> S+0x9c (cmd+0x74)
          cmd.rotation = (int32_t)(recU32(rec, 0x54) << 4);
          // 0x1ae346/37a/384/388/38c/38e/39e/3a0: lr=rec[0x18],
          // r2=rec[0x30], fp=rec[0x20], sl=rec[0x24], r1=rec[0x3c],
          // r9=rec[0x2c], r7=rec[0x14], r3=rec[0x38]; strh's at
          // 0x1ae3a6/3c6/3e2/404/566/56a/576/588 -> S+0x2c..S+0x3a
          // (same 8 slots as the 4-color path)
          static const size_t kVertOff[8] = {0x14, 0x18, 0x20, 0x24,
                                             0x2c, 0x30, 0x38, 0x3c};
          for (int i = 0; i < 8; ++i)
            cmd.point[i] = (int16_t)(recU32(rec, kVertOff[i]) & 0xffff);
          // 0x1ae5c6: bl DALPrimAdd(r0 = S+0x28)
          if (std::getenv("DGF_PRIM_DBG")) {
            static int cprobes = 0;
            if (cprobes < 30) {
              ++cprobes;
              if (FILE* fp = std::fopen("/tmp/primcmd.log", "a")) {
                std::fprintf(fp, "ADD cmd type=%d pt=(%d,%d %d,%d %d,%d %d,%d)\n",
                             cmd.primType, cmd.point[0], cmd.point[1],
                             cmd.point[2], cmd.point[3], cmd.point[4],
                             cmd.point[5], cmd.point[6], cmd.point[7]);
                std::fclose(fp);
              }
            }
          }
          if (s_dalPrimAdd) s_dalPrimAdd(&cmd);
        }
      }
      // else (neither bit set): no DALPrimAdd - 0x1ae2f0 bpl to tail.

      // 0x1ae24a: r0 = (win pointer) rec[0x10]; 0x1ae24c: r1 = rec;
      // 0x1ae24e: bl CRsuspend2DMan - every non-skipped record (the
      // 4-color falls through, the 16-color b's, neither-bit bpl's).
      if (s_crSuspend2DMan)
        s_crSuspend2DMan(reinterpret_cast<void*>(recU32(rec, 0x10)), rec);
    }
    // ADVANCE (0x1ae252..0x1ae25c): 0x1ae252: r3 = [r8+8] (poly_end
    // reloaded); 0x1ae256: adds r4, #124 (rec += 0x7c); 0x1ae258:
    // adds r5, #124 (pld cursor); 0x1ae25a: cmp r3, r4; 0x1ae25c:
    // bls out (continue only while rec < poly_end)
    rec += 0x7c;
  } while (rec < poly_end);
}

} // namespace gfx
} // namespace dgf

#endif // GFX_SORT_POLY_H_
