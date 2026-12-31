// src/graphics/map_anim_afae_model.h - the byte-exact port of MapAnim_AfaeModel
// (0x1ef161), the "afar model" (distant-scenery model) list renderer.
//
// MapAnim_AfaeModel walks a list of 28-byte (7-int32) afar-model records and,
// for each, builds a 48-byte 3x4 model matrix (a unit matrix scaled on the
// 9 rotation/scale slots, with a 3-int translation column) and renders the
// referenced oki model into the "far" (background) window. The list is a
// linked record array: record[0] is the model-list index, record[7] is the
// NEXT record's index (a NEGATIVE index ends the list), and records advance
// by 7 words (28 bytes). record[4] is never read (padding).
//
// The record layout (7 int32 words):
//   +0x00 [0] model_list_index   next record index; NEGATIVE terminates
//   +0x04 [1] tx (int)           translation X (stored as raw int bits)
//   +0x08 [2] ty (int)           translation Y
//   +0x0c [3] tz (int)           translation Z
//   +0x10 [4] (skipped)          never read
//   +0x14 [5] scale (float)      multiplies the 9 rotation/scale slots
//   +0x18 [6] angle (int)        Y-rotation angle bits (trRotMatrixY2 arg; the
//                                original's callee is a `bx lr` no-op, so the
//                                matrix stays a pure scale + translation)
//   +0x1c [7] next_index         next record index (0x1ef264 post-increment)
//
// Source of truth: Ghidra program `dgf` - MapAnim_AfaeModel @ 0x1ef161
// (158 bytes, 77 Thumb instructions, body 0x1ef160-0x1ef1fc, literal pool at
// 0x1ef200-0x1ef208 holding the 128.0f base color and the 1.0f unit diagonal).
// Raw disassembly (GROUND TRUTH), with the port's per-line mapping:
//   0x1ef160 push {r4-r7,lr}
//   0x1ef164 bl 0x001a1070               GetStageAfarModelList() -> r0 (list ptr)
//   0x1ef168 cbz r0, end                 null list -> no-op -> early return
//   0x1ef16c-0x1ef17c movw/movt r2..r4   r2=0x3c000000, r3=r2, r4=r2 (128.0f x3)
//   0x1ef180-0x1ef186 vstr s0..s2 [sp]   base color {128,128,128} to stack
//   0x1ef188 bl 0x00195c70               WinSetDBBaseColorF(128,128,128,128)
//   0x1ef18c mov.w r0, #0                (WinSetDBBaseColorF alpha arg = 0)
//   0x1ef190 vldr.32 s10, [sp,#0x1c]     (stack arg reload)
//   0x1ef194 ldr r3, [r0,#0x0]           idx = list[0]
//   0x1ef198-0x1ef19e movt r10/r11/r12   r10=0x6e6ca8 (OkiModelTable ptr word),
//                                         r11=0x6f05a0 (HwinFar),
//                                         r12=0x6f0580 (OkiModelDatHead)
//   0x1ef1a0 mov r4, r0                  r4 = p (current record)
//   0x1ef1a2 cmp r3, #-0x1               cmp idx, -1
//   0x1ef1a4 bge.w 0x1ef1b0              if idx >= -1 (i.e. idx >= 0, signed) loop
//   0x1ef1b0: (loop body)
//   0x1ef1b2 ldr r2, [r10,#0x0]          OkiModelTable = *0x6e6ca8
//   0x1ef1b4 add r0, sp,#0x8             r0 = &m (stack matrix)
//   0x1ef1b6 ldrsh.w r5, [r2,r3]         model = *(int16*)(OkiModelTable + idx)
//   0x1ef1ba bl 0x00199254               sceVu0UnitMatrix(&m)
//   0x1ef1be ldr.w r1, [r4,#-0x4]        angle = p[6] (r4 = p+0x1c after the
//                                         0x1ef264 post-increment is NOT yet
//                                         applied here; r4 = p+0x1c at loop top,
//                                         so [r4,#-0x4] = p[6])
//   0x1ef1c2 add r0, sp,#0x8
//   0x1ef1c4 bl 0x00199af8               trRotMatrixY2(&m, p[6])  [callee = bx lr
//                                         no-op -> the matrix is unchanged]
//   0x1ef1c8 vldr.32 s15, [r4,#-0x8]     scale = p[5] (float)
//   0x1ef1cc mov r2, r5
//   0x1ef1ce..0x1ef21a vldr/vmul/vstr    scale the 9 rotation slots:
//                                         m[0][0],[0][1],[0][2],[1][0],[1][1],
//                                         [1][2],[2][0],[2][1],[2][2] *= scale
//   0x1ef21a-0x1ef228 str.w lr/r12/r11   m[0][3]=p[1], m[1][3]=p[2], m[2][3]=p[3]
//                                         (raw int bits into the translation col)
//   0x1ef22a-0x1ef25e setup PdbRendModelWin args:
//                                         r0=*0x6f05a0 (HwinFar), r1=&m,
//                                         r2=model, r3=*0x6f0580 (OkiModelDatHead),
//                                         r4=*0x6f0568 (SectionTextureDatHead),
//                                         r5=1
//   0x1ef260 bl 0x00202f4c               PdbRendModelWin(HwinFar, &m, model,
//                                         OkiModelDatHead, SectionTextureDatHead, 1)
//   0x1ef264 ldr.w r3, [r4],#0x1c        idx = p[7]; p += 7 (28 bytes)
//   0x1ef268 cmp r3, #-0x1
//   0x1ef26a bge.w 0x1ef1b0              if idx >= 0 -> next record
//   0x1ef26c end: pop {r4-r7,lr}
//   0x1ef270 bx lr
//
// Port notes:
// * 32-bit original: the model-list pointer (0x1a1070 return), OkiModelTable
//   (0x6e6ca8), HwinFar (0x6f05a0), OkiModelDatHead (0x6f0580) and
//   SectionTextureDatHead (0x6f0568) are 32-bit words/tokens. The 64-bit port
//   binds them as real pointers/values via the map_afae_detail:: seams; the
//   test fixtures supply them directly.
// * The matrix is built in the original's exact order: UnitMatrix, then the
//   (no-op) trRotMatrixY2 call, then the 9-slot scale, then the 3-int
//   translation, then the render. The scale multiplies ONLY the 9
//   rotation/scale slots; the translation column is NOT scaled.
// * trRotMatrixY2 (0x199af8) is a verified `bx lr` no-op in the original, so
//   the unbound seam (skip) is behaviorally identical; it exists so the
//   original's call sequence is preserved if a real rotation is ever bound.
// * -ffp-contract=off semantics: each `vmul` is a single multiply (no FMA), so
//   the port multiplies each slot independently in float, in order.
#pragma once

#include <cstdint>
#include <cstring>

#include "math.h" // ALMatrix, gfx::sceVu0UnitMatrix

namespace dgf {

// -- Seams: the globals/callees MapAnim_AfaeModel works with ----------------
namespace map_afae_detail {

// GetStageAfarModelList (0x1a1070) - returns the afar-model list base
// (a 32-bit token in the original). 7-int32 records; record[0] = first index.
using GetStageAfarModelListFn = const int32_t* (*)();
inline GetStageAfarModelListFn s_getStageAfarModelList = nullptr;

// WinSetDBBaseColorF (0x195c70) - sets the far-window base color.
using WinSetDBBaseColorFFn = void (*)(float, float, float, float);
inline WinSetDBBaseColorFFn s_winSetDBBaseColorF = nullptr;

// trRotMatrixY2 (0x199af8) - the original's callee is a `bx lr` no-op; the
// angle is a raw 32-bit word. Unbound (skip) == the no-op.
using TrRotMatrixY2Fn = void (*)(gfx::ALMatrix&, int32_t);
inline TrRotMatrixY2Fn s_trRotMatrixY2 = nullptr;

// PdbRendModelWin (0x202f4c) - renders an oki model into a window.
//   matrix = 48-byte 3x4 (12 floats); model = int16 index; oki/tex heads are
//   32-bit pointer tokens (passed through to the bound seam).
using PdbRendModelWinFn = void (*)(uint32_t hwin, const float* matrix, int model,
                                   uint32_t okiHead, uint32_t texHead, int flag);
inline PdbRendModelWinFn s_pdbRendModelWin = nullptr;
inline void bindPdbRendModelWin(PdbRendModelWinFn f) { s_pdbRendModelWin = f; }

// *0x6e6ca8 OkiModelTable - pointer to the int16 model table.
inline const int16_t* s_okiModelTable = nullptr;
// *0x6f05a0 HwinFar - the far-window token.
inline uint32_t s_hwinFar = 0;
// *0x6f0580 OkiModelDatHead - the oki model data head token.
inline uint32_t s_okiModelDatHead = 0;
// *0x6f0568 SectionTextureDatHead - the section texture data head token.
inline uint32_t s_sectionTextureDatHead = 0;

} // namespace map_afae_detail

// -- MapAnim_AfaeModel (0x1ef161) - the byte-exact port --------------------
inline void impl_MapAnim_AfaeModel() {
    namespace st = map_afae_detail;

    // 0x1ef164-0x1ef168: list = GetStageAfarModelList(); if (!list) return;
    const int32_t* list = st::s_getStageAfarModelList ? st::s_getStageAfarModelList() : nullptr;
    if (list == nullptr) return;

    // 0x1ef16c-0x1ef188: WinSetDBBaseColorF(128, 128, 128, 128).
    if (st::s_winSetDBBaseColorF) {
        st::s_winSetDBBaseColorF(128.0f, 128.0f, 128.0f, 128.0f);
    }

    const int32_t* p = list;
    // 0x1ef194: idx = list[0].
    int32_t idx = p[0];

    // 0x1ef1a2-0x1ef26a: while (idx >= 0) { ...; idx = p[7]; p += 7; }
    // (signed: -1 < idx)
    while (idx >= 0) {
        const int16_t* table = st::s_okiModelTable; // *0x6e6ca8
        // 0x1ef1b6: model = *(int16*)(OkiModelTable + idx) — ldrsh [r2,r3]
        // uses idx as a BYTE offset (register offset, unscaled).
        const int16_t model =
            (table != nullptr)
                ? *reinterpret_cast<const int16_t*>(
                      reinterpret_cast<const uint8_t*>(table) + idx)
                : 0;

        // 0x1ef1b4/0x1ef1ba: m = unit matrix.
        gfx::ALMatrix m;
        gfx::sceVu0UnitMatrix(m);
        // 0x1ef1be/0x1ef1c4: trRotMatrixY2(&m, p[6]) [no-op callee].
        if (st::s_trRotMatrixY2) st::s_trRotMatrixY2(m, p[6]);

        // 0x1ef1c8..0x1ef218: scale the 9 rotation/scale slots by p[5].
        float scale;
        std::memcpy(&scale, &p[5], 4); // p[5] is the raw float bits
        m.m[0][0] *= scale; m.m[0][1] *= scale; m.m[0][2] *= scale;
        m.m[1][0] *= scale; m.m[1][1] *= scale; m.m[1][2] *= scale;
        m.m[2][0] *= scale; m.m[2][1] *= scale; m.m[2][2] *= scale;

        // 0x1ef21a-0x1ef228: translation column = raw int bits of p[1..3].
        std::memcpy(&m.m[0][3], &p[1], 4);
        std::memcpy(&m.m[1][3], &p[2], 4);
        std::memcpy(&m.m[2][3], &p[3], 4);

        // 0x1ef22a-0x1ef260: PdbRendModelWin(HwinFar, &m, model,
        //   OkiModelDatHead, SectionTextureDatHead, 1).
        if (st::s_pdbRendModelWin) {
            st::s_pdbRendModelWin(st::s_hwinFar, m.m[0], (int)model,
                                  st::s_okiModelDatHead, st::s_sectionTextureDatHead,
                                  1);
        }

        // 0x1ef264-0x1ef26a: idx = p[7]; p += 7.
        idx = p[7];
        p += 7;
    }
}

} // namespace dgf
