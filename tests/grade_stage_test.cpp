// grade_stage_test.cpp — __putgradebase (0x1c3ea9) lock tests.
//
// Locks the end-of-run grade bar byte-exactly: the three-section structure
// (red bar always; orange yh-table rows for score>4; two-tone segment for
// score>9), the box counts per score, and the exact 0x4c _regpoly bytes
// (all 19 words) issued to the shared entryFastBox1 seam per box.
//
// The _regpoly is a function-local static in the original (persists across
// calls); PutGradeBase takes it as a parameter so the caller owns
// persistence. The test uses a file-static RegPoly modelled on the .bss
// initial state: each scenario resets it to all-zeros (the first-frame
// state for that score), then calls PutGradeBase and captures every box the
#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "graphics/grade_stage.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

using dgf::RegPoly;
using dgf::PutGradeBase;

namespace {

std::vector<RegPoly> g_captured;

void captureSeam(void*, const void* regpoly) {
    g_captured.push_back(*static_cast<const RegPoly*>(regpoly));
}

RegPoly g_p;   // the caller-owned _regpoly (models the .bss static)

int g_fail = 0;

void expectU32(const char* what, uint32_t got, uint32_t want) {
    if (got != want) {
        ++g_fail;
        std::printf("  MISMATCH %s: got 0x%08x want 0x%08x\n", what, got, want);
    }
}

// Assert one captured box matches a full 19-word expectation.
void expectBox(int box, const uint32_t want[19], const char* label) {
    if (box >= (int)g_captured.size()) {
        ++g_fail;
        std::printf("  MISMATCH %s: box %d out of range (have %zu)\n", label,
                    box, g_captured.size());
        return;
    }
    const RegPoly& r = g_captured[box];
    for (int i = 0; i < 19; i++) {
        char what[64];
        std::snprintf(what, sizeof what, "%s box %d w[%d]", label, box, i);
        expectU32(what, r.w[i], want[i]);
    }
}

void expectCount(int n, const char* label) {
    if ((int)g_captured.size() != n) {
        ++g_fail;
        std::printf("  MISMATCH %s: box count got %zu want %d\n", label,
                    g_captured.size(), n);
    }
}

}  // namespace

int main() {
    dgf::BindEntryFastBox1(captureSeam);

    // ── score 0: section 1 only → 2 boxes ─────────────────────────────────
    {
        std::memset(&g_p, 0, sizeof g_p);
        g_captured.clear();
        PutGradeBase(0, g_p);
        expectCount(2, "score0");

        const uint32_t box0[19] = {
            0x1000, 0x2b, 0x0000, 0x118, 0x0080808, 0xffffffff, 0x118, 0,
            0x0000, 0x191,  0x0000, 0xffffffff, 0x191, 0, 0, 0, 0, 0, 0,
        };
        expectBox(0, box0, "score0");

        const uint32_t box1[19] = {
            0x1000, 0x2b, 0x0258, 0x118, 0x0080808, 0x0257, 0x118, 0,
            0x0258, 0x191,  0x0000, 0x0257,     0x191, 0, 0, 0, 0, 0, 0,
        };
        expectBox(1, box1, "score0");
    }

    // ── score 10: all three sections → 14 boxes ───────────────────────────
    //   section 1: min(10,10)=10 → w[4]=10<<27|0x80808=0x50080808, w[5]=295
    //   section 2: g=min(5,10)=5 → w[4]=((5*96)/10)<<24|0x80808=0x30080808, 5 yh rows × 2
    //   section 3: g=min(0,10)=0 → w[4]=0xd1dcbe, 2 boxes
    {
        std::memset(&g_p, 0, sizeof g_p);
        g_captured.clear();
        PutGradeBase(10, g_p);
        expectCount(14, "score10");

        // box 0: section 1, box 1
        const uint32_t b0[19] = {
            0x1000, 0x2b, 0x0000, 0x118, 0x50080808, 0x0127, 0x118, 0,
            0x0000, 0x191,  0x0000, 0x0127,     0x191, 0, 0, 0, 0, 0, 0,
        };
        expectBox(0, b0, "score10");

        // box 1: section 1, box 2 (w[2]=w[8]=600-296=304=0x130)
        const uint32_t b1[19] = {
            0x1000, 0x2b, 0x0130, 0x118, 0x50080808, 0x0257, 0x118, 0,
            0x0130, 0x191,  0x0000, 0x0257,     0x191, 0, 0, 0, 0, 0, 0,
        };
        expectBox(1, b1, "score10");

        // box 2: section 2, yh row 0 (y0=0x116, yEnd=7+0x116-1=0x11c),
        //   w[5]=w[11]=(5*296/10)-1=147=0x93
        const uint32_t b2[19] = {
            0x1000, 0x2a, 0x0000, 0x116, 0x30080808, 0x0093, 0x116, 0,
            0x0000, 0x11c,  0x0000, 0x0093,     0x11c, 0, 0, 0, 0, 0, 0,
        };
        expectBox(2, b2, "score10");

        // box 3: section 2, yh row 0 box 2 (w[2]=w[8]=600-148=452=0x1c4)
        const uint32_t b3[19] = {
            0x1000, 0x2a, 0x01c4, 0x116, 0x30080808, 0x0257, 0x116, 0,
            0x01c4, 0x11c,  0x0000, 0x0257,     0x11c, 0, 0, 0, 0, 0, 0,
        };
        expectBox(3, b3, "score10");

        // box 12: section 3, box 1 (g=0 → w[5]=w[11]=-1, w[4]=0xd1dcbe)
        const uint32_t b12[19] = {
            0x2000, 0x2a, 0x0000, 0x11d, 0xd1dcbe, 0xffffffff, 0x11d,
            0x5f7052, 0x0000, 0x134, 0xd1dcbe, 0xffffffff, 0x134, 0x5f7052,
            0, 0, 0, 0, 0,
        };
        expectBox(12, b12, "score10");

        // box 13: section 3, box 2 (w[4]=0xb8ceda, w[7]=0x4e8cb4, w[2]=w[8]=600)
        const uint32_t b13[19] = {
            0x2000, 0x2a, 0x0258, 0x11d, 0xb8ceda, 0x0257, 0x11d, 0x4e8cb4,
            0x0258, 0x134,  0xb8ceda, 0x0257,     0x134, 0x4e8cb4, 0, 0, 0, 0,
            0,
        };
        expectBox(13, b13, "score10");
    }

    // ── score 25: saturated — section 1 (g=10), section 2 (g=10),
    //              section 3 (g=min(15,10)=10) → 14 boxes ──────────────────
    {
        std::memset(&g_p, 0, sizeof g_p);
        g_captured.clear();
        PutGradeBase(25, g_p);
        expectCount(14, "score25");
        // section 1 with min(25,10)=10 → same as score10 box 0
        const uint32_t b0[19] = {
            0x1000, 0x2b, 0x0000, 0x118, 0x50080808, 0x0127, 0x118, 0,
            0x0000, 0x191,  0x0000, 0x0127,     0x191, 0, 0, 0, 0, 0, 0,
        };
        expectBox(0, b0, "score25");
        // section 2 with g=min(20,10)=10 → w[4]=((10*96)/10)<<24|0x80808
        //   = (960/10)*0x1000000 | 0x80808 = 96*0x1000000|0x80808 = 0x60080808;
        //   w[5]=w[11]=((10*296)/10)-1=295=0x127
        const uint32_t b2[19] = {
            0x1000, 0x2a, 0x0000, 0x116, 0x60080808, 0x0127, 0x116, 0,
            0x0000, 0x11c,  0x0000, 0x0127,     0x11c, 0, 0, 0, 0, 0, 0,
        };
        expectBox(2, b2, "score25");
        // section 3 with g=min(15,10)=10 → uVar4=((10*48)/10)*0x1000000
        //   =(480/10)*0x1000000=48*0x1000000=0x30000000; w[4]=0x30000000|0xd1dcbe
        const uint32_t b12[19] = {
            0x2000, 0x2a, 0x0000, 0x11d, 0x30d1dcbe, 0x0127, 0x11d,
            0x305f7052, 0x0000, 0x134, 0x30d1dcbe, 0x0127, 0x134, 0x305f7052,
            0, 0, 0, 0, 0,
        };
        expectBox(12, b12, "score25");
    }
    // ── score 5: section 1 (g=5) + section 2 (g=min(0,10)=0) → 12 boxes ───
    {
        std::memset(&g_p, 0, sizeof g_p);
        g_captured.clear();
        PutGradeBase(5, g_p);
        expectCount(12, "score5");
        // section 1 with min(5,10)=5 → w[4]=(5<<27)|0x80808=0x28080808,
        //   w[5]=w[11]=(5*296/10)-1=148-1=147=0x93
        const uint32_t b0[19] = {
            0x1000, 0x2b, 0x0000, 0x118, 0x28080808, 0x0093, 0x118, 0,
            0x0000, 0x191,  0x0000, 0x0093,     0x191, 0, 0, 0, 0, 0, 0,
        };
        expectBox(0, b0, "score5");
        // section 2 with g=min(0,10)=0 → w[4]=((0*0x60)/10)<<24|0x80808=0x80808,
        //   w[5]=(0*0x128/10)-1=-1=0xffffffff
        const uint32_t b2[19] = {
            0x1000, 0x2a, 0x0000, 0x116, 0x0080808, 0xffffffff, 0x116, 0,
            0x0000, 0x11c,  0x0000, 0xffffffff, 0x11c, 0, 0, 0, 0, 0, 0,
        };
        expectBox(2, b2, "score5");
    }

    if (g_fail == 0) {
        std::printf("grade_stage_test: OK\n");
        return 0;
    }
    std::printf("grade_stage_test: FAIL (%d mismatches)\n", g_fail);
    return 1;
}
