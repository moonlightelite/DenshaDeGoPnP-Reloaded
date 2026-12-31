// Locks the OverTake_FadeOut (0x1ca494) port against the disassembly.
//
// OverTake_FadeOut (198 bytes, 0x1ca494-0x1ca536) — the overtake letterbox
// fade. One-shot: arms the fade machine via fadeOutMap(0); if the fade is
// not yet running (fadeOutMap returns 0) the init path runs (fadeInMap(-1),
// OverTakeFlg=3, freeTaikou_select(0)). Then (always) TWO black letterbox
// bars are issued via entryFastBox1, writing the BlackMaskTopBottom rp
// (the shared 0x4c-byte _regpoly at 0x6d4368) in the original store order.
//
//   Box 1 (top bar):    rp[3]=0,   rp[6]=0,   rp[9]=0x4f,  rp[12]=0x4f
//   Box 2 (bottom bar): rp[3]=0x156, rp[6]=0x156, rp[9]=0x1a5, rp[12]=0x1a5
//
// The test:
//   Phase 1: fadeMapMode != 3 (fadeOutMap returns non-zero) — skip the init
//            path, just the letterbox. Verify the two entryFastBox1 calls.
//   Phase 2: fadeMapMode == 3 (fadeOutMap returns 0) — the init path runs
//            (freeTaikou_select called, OverTakeFlg=3). Verify the init
//            side effects + the letterbox.

#include <cstdio>
#include <cstring>
#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"  // nativeGameSession, fadeOutMap, fadeInMap
#include "graphics/proc_model_menu.h"  // RegPoly, s_entryFastBox1, BindEntryFastBox1
#include "graphics/over_take_fade_out.h"  // impl_OverTake_FadeOut, s_blackMaskRp

using namespace dgf;
using namespace dgf::otfo;

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, msg); ++failures; } } while (0)

static RegPoly g_rp1, g_rp2;
static int g_boxCalls = 0;
static int g_freeTaikouCalls = 0;

static void fakeEntryFastBox1(void*, const void* poly) {
    ++g_boxCalls;
    if (g_boxCalls == 1) g_rp1 = *static_cast<const RegPoly*>(poly);
    else if (g_boxCalls == 2) g_rp2 = *static_cast<const RegPoly*>(poly);
}

static void fakeFreeTaikouSelect(int) {
    ++g_freeTaikouCalls;
}

static void resetState() {
    g_boxCalls = 0;
    g_freeTaikouCalls = 0;
    g_rp1 = RegPoly{};
    g_rp2 = RegPoly{};
    s_blackMaskRp = RegPoly{};
}

int main() {
    // Bind the seams.
    BindEntryFastBox1(fakeEntryFastBox1);
    bindFreeTaikouSelect(fakeFreeTaikouSelect);

    GameState gs;
    std::memset(&gs, 0, sizeof(gs));
    nativeGameSession() = &gs;

    // -- Phase 1: fadeMapMode != 3 (fadeOutMap returns non-zero) ------------
    resetState();
    gs.fadeMapMode = 1;  // fadeOutMap(0) mode 1 (the 60-frame hold): frame += 1, returns non-zero (0x1e803c)
    gs.fadeMapFrame = 0;
    int ret1 = impl_OverTake_FadeOut();
    CHECK(ret1 == 0, "phase1: return 0");
    CHECK(g_boxCalls == 2, "phase1: two entryFastBox1 calls");
    // Box 1 (top bar): rp[0]=0x1000, rp[1]=0x28, rp[2]=0xffffffb5, rp[3]=0, ...
    CHECK(g_rp1.w[0] == 0x1000u, "phase1: box1 rp[0]=0x1000");
    CHECK(g_rp1.w[1] == 0x28u, "phase1: box1 rp[1]=0x28");
    CHECK(g_rp1.w[2] == 0xffffffb5u, "phase1: box1 rp[2]=0xffffffb5");
    CHECK(g_rp1.w[3] == 0u, "phase1: box1 rp[3]=0");
    CHECK(g_rp1.w[4] == 0x80000000u, "phase1: box1 rp[4]=0x80000000");
    CHECK(g_rp1.w[5] == 0x2a2u, "phase1: box1 rp[5]=0x2a2");
    CHECK(g_rp1.w[6] == 0u, "phase1: box1 rp[6]=0");
    CHECK(g_rp1.w[7] == 0x80000000u, "phase1: box1 rp[7]=0x80000000");
    CHECK(g_rp1.w[8] == 0xffffffb5u, "phase1: box1 rp[8]=0xffffffb5");
    CHECK(g_rp1.w[9] == 0x4fu, "phase1: box1 rp[9]=0x4f");
    CHECK(g_rp1.w[10] == 0x80000000u, "phase1: box1 rp[10]=0x80000000");
    CHECK(g_rp1.w[11] == 0x2a2u, "phase1: box1 rp[11]=0x2a2");
    CHECK(g_rp1.w[12] == 0x4fu, "phase1: box1 rp[12]=0x4f");
    CHECK(g_rp1.w[13] == 0x80000000u, "phase1: box1 rp[13]=0x80000000");
    // Box 2 (bottom bar): rp[3]=0x156, rp[6]=0x156, rp[9]=0x1a5, rp[12]=0x1a5
    CHECK(g_rp2.w[0] == 0x1000u, "phase1: box2 rp[0]=0x1000");
    CHECK(g_rp2.w[1] == 0x28u, "phase1: box2 rp[1]=0x28");
    CHECK(g_rp2.w[2] == 0xffffffb5u, "phase1: box2 rp[2]=0xffffffb5");
    CHECK(g_rp2.w[3] == 0x156u, "phase1: box2 rp[3]=0x156");
    CHECK(g_rp2.w[4] == 0x80000000u, "phase1: box2 rp[4]=0x80000000");
    CHECK(g_rp2.w[5] == 0x2a2u, "phase1: box2 rp[5]=0x2a2");
    CHECK(g_rp2.w[6] == 0x156u, "phase1: box2 rp[6]=0x156");
    CHECK(g_rp2.w[7] == 0x80000000u, "phase1: box2 rp[7]=0x80000000");
    CHECK(g_rp2.w[8] == 0xffffffb5u, "phase1: box2 rp[8]=0xffffffb5");
    CHECK(g_rp2.w[9] == 0x1a5u, "phase1: box2 rp[9]=0x1a5");
    CHECK(g_rp2.w[10] == 0x80000000u, "phase1: box2 rp[10]=0x80000000");
    CHECK(g_rp2.w[11] == 0x2a2u, "phase1: box2 rp[11]=0x2a2");
    CHECK(g_rp2.w[12] == 0x1a5u, "phase1: box2 rp[12]=0x1a5");
    CHECK(g_rp2.w[13] == 0x80000000u, "phase1: box2 rp[13]=0x80000000");
    // Phase 1: the init path did NOT run (fadeOutMap returned non-zero).
    CHECK(g_freeTaikouCalls == 0, "phase1: freeTaikou_select NOT called");
    CHECK(gs.overTakeFlg != 3, "phase1: OverTakeFlg NOT set to 3");

    // -- Phase 2: fadeMapMode == 3 (fadeOutMap returns 0) -------------------
    resetState();
    gs.fadeMapMode = 3;  // fadeOutMap(0) returns 0 (the init path runs)
    int ret2 = impl_OverTake_FadeOut();
    CHECK(ret2 == 0, "phase2: return 0");
    CHECK(g_boxCalls == 2, "phase2: two entryFastBox1 calls");
    CHECK(g_freeTaikouCalls == 1, "phase2: freeTaikou_select called once");
    CHECK(gs.overTakeFlg == 3, "phase2: OverTakeFlg set to 3");
    // The letterbox is the same as phase 1.
    CHECK(g_rp1.w[3] == 0u, "phase2: box1 rp[3]=0");
    CHECK(g_rp2.w[3] == 0x156u, "phase2: box2 rp[3]=0x156");
    CHECK(g_rp2.w[9] == 0x1a5u, "phase2: box2 rp[9]=0x1a5");
    CHECK(g_rp2.w[12] == 0x1a5u, "phase2: box2 rp[12]=0x1a5");

    nativeGameSession() = nullptr;
    if (failures == 0) std::printf("over_take_fade_out_test: all checks passed\n");
    return failures;
}
