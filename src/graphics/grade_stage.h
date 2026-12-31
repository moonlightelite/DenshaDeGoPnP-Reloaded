// grade_stage.h — the end-of-run "grade stage" HUD family, byte-exact port.
//
//   __putgradebase  0x1c3ea9  the grade bar (three colour segments by score)
//   initGradeStg    0x1c433a  ported to grade_stage_init.h
//   procGradeStg    0x1c50c8  ported to grade_stage_init.h
//   stageInfoResult 0x1c4108  ported to grade_stage_proc.h
//
// ── __putgradebase (0x1c3ea9) ───────────────────────────────────────────────
// The end-of-run grade bar. param_1 is the score grade (0..19+). It draws up
// to THREE colour segments into the 0x6d40ac function-local-static _regpoly
// (19 words) and issues entryFastBox1 (0x1ac01c) per box:
//
//   * Section 1 (always): a red (0x80808) bar whose width scales with
//     min(param_1,10). Two boxes (a fill + a right-capped mirror).
//   * Section 2 (param_1 > 4): an orange (0x80808 | ((g*0x60)/10)<<24) set of
//     5 yh-table rows (g = min(param_1-5,10)); each row issues a fill box +
//     a right-capped box.
//   * Section 3 (param_1 > 9): a two-tone (0xd1dcbe/0x5f7052 + 0xb8ceda/
//     0x4e8cb4 | ((g*0x30)/10)<<24) segment for g = min(param_1-10,10);
//     p.w[0] flips to 0x2000; two boxes.
//
// The yh table @ 0x425e18 is 5 (y0,y1) pairs (xy2 end pointer = 0x425e40):
//     (0x116,7) (0x134,7) (0x153,5) (0x170,5) (0x18d,5)
//
// The _regpoly word map (base 0x6d40ac, RegPoly w[i] = +i*4):
//     w[0] 0x1000/0x2000 flag  w[1] 0x2b/0x2a  w[2] left x  w[3] y0
//     w[4] colour              w[5] top/right  w[6] y0      w[7] colour2
//     w[8] left x 2            w[9] y1         w[10] colour w[11] top/right 2
//     w[12] y1 2               w[13] colour2   w[14..18] unused by this fn
//
// Seam: entryFastBox1 is the SHARED 0x1ac01c primitive — this header reuses
// the proc_model_menu.h binding (s_entryFastBox1 / BindEntryFastBox1), which
// is correct because the original has a single entryFastBox1 function. The
// _regpoly is a function-local static in the original (persists across
// calls); PutGradeBase takes it as a parameter so the caller owns persistence
// (the native_ports.h wrapper supplies the file-static).

#pragma once
#include <cstdint>
#include "graphics/proc_model_menu.h"   // RegPoly, EntryFastBox1Fn, s_entryFastBox1

namespace dgf {

namespace {
// yh table @ 0x425e18: 5 (y0,y1) pairs; xy2 = 0x425e40 (5*8 bytes).
constexpr int kGradeYh[5][2] = {
    {0x0116, 0x0007},
    {0x0134, 0x0007},
    {0x0153, 0x0005},
    {0x0170, 0x0005},
    {0x018d, 0x0005},
};
constexpr int kGradeYhCount = 5;
}  // namespace

// Byte-exact port of __putgradebase (0x1c3ea9). Writes the grade-bar RegPoly
// words (w[0..13]) in the original store order and issues entryFastBox1 per
// box through the shared seam. `p` is the caller-owned _regpoly (a
// function-local static in the original). param1 = the score grade.
inline void PutGradeBase(int param1, RegPoly& p, EntryFastBox1Fn box = s_entryFastBox1) {
    // ── Section 1 (always): red bar, width = min(param1,10) ──────────────
    int iVar1 = param1;
    if (9 < param1) iVar1 = 10;
    p.w[4] = (uint32_t)(iVar1 << 0x1b) | 0x80808u;
    p.w[2] = 0;
    iVar1 = (iVar1 * 0x128) / 10;
    p.w[0] = 0x1000;
    p.w[5] = (uint32_t)(iVar1 + -1);
    p.w[1] = 0x2b;
    p.w[9] = 0x191;
    p.w[12] = 0x191;
    p.w[8] = 0;
    p.w[3] = 0x118;
    p.w[6] = 0x118;
    p.w[11] = p.w[5];
    if (box) box(nullptr, &p);
    p.w[2] = (uint32_t)(600 - iVar1);
    p.w[9] = 0x191;
    p.w[12] = 0x191;
    p.w[3] = 0x118;
    p.w[6] = 0x118;
    p.w[5] = 599;
    p.w[11] = 599;
    p.w[8] = p.w[2];
    if (box) box(nullptr, &p);

    // ── Section 2 (param1 > 4): orange yh-table rows, g = min(p1-5,10) ───
    if (4 < param1) {
        iVar1 = param1 + -5;
        p.w[1] = 0x2a;
        if (9 < iVar1) iVar1 = 10;
        int iVar3 = (iVar1 * 0x128) / 10;
        int iVar6 = iVar3 + -1;
        iVar3 = 600 - iVar3;
        p.w[4] = (uint32_t)(((iVar1 * 0x60) / 10) * 0x1000000) | 0x80808u;
        for (int idx = 0; idx < kGradeYhCount; idx++) {
            const int iVar2 = kGradeYh[idx][0];            // y0
            const int yEnd  = kGradeYh[idx][1] + iVar2 - 1; // y1 + y0 - 1
            p.w[2] = 0;
            p.w[3] = (uint32_t)iVar2;
            p.w[5] = (uint32_t)iVar6;
            p.w[6] = (uint32_t)iVar2;
            p.w[8] = 0;
            p.w[9] = (uint32_t)yEnd;
            p.w[11] = (uint32_t)iVar6;
            p.w[12] = (uint32_t)yEnd;
            if (box) box(nullptr, &p);
            p.w[5] = 599;
            p.w[11] = 599;
            p.w[2] = (uint32_t)iVar3;
            p.w[3] = (uint32_t)iVar2;
            p.w[6] = (uint32_t)iVar2;
            p.w[8] = (uint32_t)iVar3;
            p.w[9] = (uint32_t)yEnd;
            p.w[12] = (uint32_t)yEnd;
            if (box) box(nullptr, &p);
        }

        // ── Section 3 (param1 > 9): two-tone, g = min(p1-10,10) ─────────
        if (9 < param1) {
            iVar1 = param1 + -10;
            if (9 < iVar1) iVar1 = 10;
            p.w[2] = 0;
            p.w[8] = 0;
            p.w[1] = 0x2a;
            p.w[0] = 0x2000;
            p.w[3] = 0x11d;
            const uint32_t uVar4 = (uint32_t)(((iVar1 * 0x30) / 10) * 0x1000000);
            iVar1 = (iVar1 * 0x128) / 10;
            p.w[4] = uVar4 | 0xd1dcbeu;
            p.w[9] = 0x134;
            p.w[7] = uVar4 | 0x5f7052u;
            p.w[5] = (uint32_t)(iVar1 + -1);
            iVar1 = 600 - iVar1;
            p.w[12] = 0x134;
            p.w[6] = 0x11d;
            p.w[10] = p.w[4];
            p.w[11] = p.w[5];
            p.w[13] = p.w[7];
            if (box) box(nullptr, &p);
            p.w[4] = uVar4 | 0xb8cedau;
            p.w[7] = uVar4 | 0x4e8cb4u;
            p.w[9] = 0x134;
            p.w[12] = 0x134;
            p.w[3] = 0x11d;
            p.w[6] = 0x11d;
            p.w[5] = 599;
            p.w[11] = 599;
            p.w[2] = (uint32_t)iVar1;
            p.w[8] = (uint32_t)iVar1;
            p.w[10] = p.w[4];
            p.w[13] = p.w[7];
            if (box) box(nullptr, &p);
        }
    }
}

}  // namespace dgf
