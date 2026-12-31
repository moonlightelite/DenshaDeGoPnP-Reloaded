// Locks the initTitCircle (0x1fe271) port against the disassembly.
//
// initTitCircle is a one-time title-circle setup (58 instructions,
// 0x1fe270-0x1fe31c): CANCEL phase — for the three entries at slots
// base+0x54/+0x74/+0x94 (base = 0x6e1600), if the stored _spmanage* word
// (slot-4) is non-zero it calls cancelSprShade(&sprshade slot) then
// cancelSprite(&spmanage slot) — passing the SLOT ADDRESSES, not the stored
// pointer values. BUILD phase — titcircle = 0x1e, DAT_006e1634 = 0, then
// for k = 0..2 (i = k*0x1000) it stamps the 8-word payload
// (0x6e / 0x50 / 0x73 / 0 / (i/3) / 0x20 + the two result pointers) into the
// entry at base+0x38+k*0x20, calling getTxmDatHead(*(DAT_006dca7c), 0x46)
// (RE-READ every iteration), entrySprite(0, head, &stack local),
// entrySprShade(sp, 8), shadeAlpha(shade, 0, 0).
//
// The /3 is the magic-multiply division: (i * 0x55555556) signed high word
// minus (i asr 31) -> 0, 1365, 2730 for i = 0, 0x1000, 0x2000.
//
// The observable operations are the cancel checks + calls, the 2 one-time
// stores, the 18 per-entry stores, and the 12 build calls (in the
// original's order). The lock is the exact final state of the 0x6e1600 block
// (every entry word + titcircle + DAT_006e1634 + the untouched pad/tail),
// the exact cancel slot addresses, and the recorded call arguments (incl.
// the DAT_006dca7c re-read per iteration). The phases:
//   1. all three entries live: 3+3 cancel calls with the exact slot
//      addresses; the full build (div3 values 0/1365/2730, every call arg).
//   2. only entry 1 live: exactly 1+1 cancel calls, at entry 1's slots.
//   3. unbound state slot (negative control): no calls, zero writes.
//   4. unbound DAT_006dca7c slot (negative control): the build still runs,
//      passing 0 as the getTxmDatHead argument.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "graphics/init_tit_circle.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

namespace tc = init_tit_circle_detail;

static tc::TitCircleState g_state;
static int32_t g_dat6dca7c = 0;

// ── Recording fixtures ─────────────────────────────────────────────────────
static int n_cancelShade = 0, n_cancelSprite = 0, n_gtx = 0, n_es = 0,
           n_esh = 0, n_sa = 0;
static void* cancelShadeSlots[3];
static void* cancelSpriteSlots[3];
static void* gtxDatArgs[3];
static int gtxIdArgs[3];
static void* esWinArgs[3];
static void* esHeadArgs[3];
static void* esRegArgs[3];
static void* eshSpArgs[3];
static int eshArg2[3];
static void* saShadeArgs[3];
static int saA[3], saB[3];
// The DAT_006dca7c fixture mutates the global on every call (to prove the
// re-read): call k sees preValue, then the global becomes muts[k].
static int32_t preValue = 0;
static const int32_t muts[4] = {0x1001, 0x1002, 0x1003, 0};

static void fxCancelShade(void* slot) { cancelShadeSlots[n_cancelShade] = slot; ++n_cancelShade; }
static void fxCancelSprite(void* slot) { cancelSpriteSlots[n_cancelSprite] = slot; ++n_cancelSprite; }
static void* fxGetTxm(void* dat, int id) {
    gtxDatArgs[n_gtx] = dat;
    gtxIdArgs[n_gtx] = id;
    g_dat6dca7c = muts[n_gtx];
    ++n_gtx;
    return (void*)(0x1000 + n_gtx);
}
static void* fxEntrySprite(void* win, void* head, void* regs) {
    esWinArgs[n_es] = win;
    esHeadArgs[n_es] = head;
    esRegArgs[n_es] = regs;
    ++n_es;
    return (void*)(0x2000 + n_es);
}
static void* fxEntryShade(void* sp, int arg) {
    eshSpArgs[n_esh] = sp;
    eshArg2[n_esh] = arg;
    ++n_esh;
    return (void*)(0x3000 + n_esh);
}
static void fxShadeAlpha(void* shade, int a, int b) {
    saShadeArgs[n_sa] = shade;
    saA[n_sa] = a;
    saB[n_sa] = b;
    ++n_sa;
}

static void resetCounters() {
    n_cancelShade = n_cancelSprite = n_gtx = n_es = n_esh = n_sa = 0;
}

int main() {
    tc::p_titCircleState = &g_state;
    tc::p_dat6dca7c = &g_dat6dca7c;
    tc::bindCancelSprShade(fxCancelShade);
    tc::bindCancelSprite(fxCancelSprite);
    tc::bindGetTxmDatHead(fxGetTxm);
    tc::bindEntrySprite(fxEntrySprite);
    tc::bindEntrySprShade(fxEntryShade);
    tc::bindShadeAlpha(fxShadeAlpha);

    // ── Phase 1: all three entries live; the full build ───────────────────
    std::memset(&g_state, 0x77, sizeof g_state);
    resetCounters();
    g_dat6dca7c = 0xABC;
    preValue = 0xABC;
    g_state.entries[0].spmanage = (void*)0xA;
    g_state.entries[1].spmanage = (void*)0xB;
    g_state.entries[2].spmanage = (void*)0xC;
    impl_initTitCircle();

    CHECK(n_cancelShade == 3, "phase1 cancelSprShade 3x");
    CHECK(n_cancelSprite == 3, "phase1 cancelSprite 3x");
    CHECK(cancelShadeSlots[0] == &g_state.entries[0].sprshade,
          "phase1 cancelSprShade arg = entry0 sprshade slot");
    CHECK(cancelShadeSlots[1] == &g_state.entries[1].sprshade,
          "phase1 cancelSprShade arg = entry1 sprshade slot");
    CHECK(cancelShadeSlots[2] == &g_state.entries[2].sprshade,
          "phase1 cancelSprShade arg = entry2 sprshade slot");
    CHECK(cancelSpriteSlots[0] == &g_state.entries[0].spmanage,
          "phase1 cancelSprite arg = entry0 spmanage slot");
    CHECK(cancelSpriteSlots[1] == &g_state.entries[1].spmanage,
          "phase1 cancelSprite arg = entry1 spmanage slot");
    CHECK(cancelSpriteSlots[2] == &g_state.entries[2].spmanage,
          "phase1 cancelSprite arg = entry2 spmanage slot");

    CHECK(g_state.titcircle == 0x1e, "phase1 titcircle = 0x1e");
    CHECK(g_state.dat_6e1634 == 0, "phase1 DAT_006e1634 = 0");
    CHECK(g_state.pad1[0] == 0x77 && g_state.pad1[0x2F] == 0x77,
          "phase1 pad1 untouched");
    CHECK(g_state.tail[0] == 0x77 && g_state.tail[0x1B] == 0x77,
          "phase1 tail untouched");

    static const int32_t want48[3] = {0, 1365, 2730};
    for (int k = 0; k < 3; ++k) {
        const tc::TitCircleEntry& e = g_state.entries[k];
        CHECK(e.w_0x38 == 0x50, "phase1 entry w_0x38 = 0x50");
        CHECK(e.w_0x3c == 0x73, "phase1 entry w_0x3c = 0x73");
        CHECK(e.w_0x40 == 0x6e, "phase1 entry w_0x40 = 0x6e");
        CHECK(e.w_0x44 == 0, "phase1 entry w_0x44 = 0");
        CHECK(e.w_0x48 == want48[k], "phase1 entry w_0x48 = (k*0x1000)/3");
        CHECK(e.w_0x4c == 0x20, "phase1 entry w_0x4c = 0x20");
        CHECK(e.spmanage == (void*)(0x2000 + (k + 1)),
              "phase1 entry spmanage = entrySprite result");
        CHECK(e.sprshade == (void*)(0x3000 + (k + 1)),
              "phase1 entry sprshade = entrySprShade result");
    }

    CHECK(n_gtx == 3 && n_es == 3 && n_esh == 3 && n_sa == 3,
          "phase1 build call counts");
    for (int k = 0; k < 3; ++k) {
        CHECK(gtxIdArgs[k] == 0x46, "phase1 getTxmDatHead id = 0x46");
        CHECK(esWinArgs[k] == nullptr, "phase1 entrySprite win = 0");
        CHECK(esHeadArgs[k] == (void*)(0x1000 + (k + 1)),
              "phase1 entrySprite head = getTxmDatHead result");
        CHECK(esRegArgs[k] != nullptr,
              "phase1 entrySprite received a regs buffer address");
        CHECK(eshSpArgs[k] == (void*)(0x2000 + (k + 1)),
              "phase1 entrySprShade sp = entrySprite result");
        CHECK(eshArg2[k] == 8, "phase1 entrySprShade arg2 = 8");
        CHECK(saShadeArgs[k] == (void*)(0x3000 + (k + 1)),
              "phase1 shadeAlpha shade = entrySprShade result");
        CHECK(saA[k] == 0 && saB[k] == 0, "phase1 shadeAlpha (0, 0)");
    }
    // DAT_006dca7c re-read: iter 0 sees the pre-value, iter 1 sees the
    // mutation of iter 0, iter 2 sees the mutation of iter 1.
    CHECK((intptr_t)gtxDatArgs[0] == (intptr_t)preValue,
          "phase1 DAT_006dca7c arg0 = pre-value (re-read)");
    CHECK((intptr_t)gtxDatArgs[1] == (intptr_t)muts[0],
          "phase1 DAT_006dca7c arg1 = post-iter0 value (re-read)");
    CHECK((intptr_t)gtxDatArgs[2] == (intptr_t)muts[1],
          "phase1 DAT_006dca7c arg2 = post-iter1 value (re-read)");

    // ── Phase 2: only entry 1 live ────────────────────────────────────────
    std::memset(&g_state, 0, sizeof g_state);
    resetCounters();
    g_dat6dca7c = 0x1;
    g_state.entries[1].spmanage = (void*)0xD;
    impl_initTitCircle();
    CHECK(n_cancelShade == 1, "phase2 cancelSprShade 1x (entry 1 only)");
    CHECK(n_cancelSprite == 1, "phase2 cancelSprite 1x (entry 1 only)");
    CHECK(cancelShadeSlots[0] == &g_state.entries[1].sprshade,
          "phase2 cancelSprShade arg = entry1 sprshade slot");
    CHECK(cancelSpriteSlots[0] == &g_state.entries[1].spmanage,
          "phase2 cancelSprite arg = entry1 spmanage slot");
    CHECK(g_state.titcircle == 0x1e && g_state.dat_6e1634 == 0,
          "phase2 build one-time stores still run");
    CHECK(n_gtx == 3 && n_es == 3 && n_esh == 3 && n_sa == 3,
          "phase2 build still runs all 3 entries");

    // ── Phase 3: unbound state slot (negative control) ────────────────────
    std::memset(&g_state, 0x5A, sizeof g_state);
    resetCounters();
    tc::TitCircleState* saved = tc::p_titCircleState;
    tc::p_titCircleState = nullptr;
    impl_initTitCircle();
    CHECK(n_cancelShade == 0 && n_cancelSprite == 0 && n_gtx == 0 &&
              n_es == 0 && n_esh == 0 && n_sa == 0,
          "phase3 no seam calls (unbound state)");
    CHECK(g_state.titcircle == (int32_t)0x5A5A5A5A,
          "phase3 state untouched (unbound)");
    tc::p_titCircleState = saved;

    // ── Phase 4: unbound DAT_006dca7c slot (negative control) ─────────────
    std::memset(&g_state, 0, sizeof g_state);
    resetCounters();
    g_state.entries[0].spmanage = (void*)0xE;
    int32_t* savedDat = tc::p_dat6dca7c;
    tc::p_dat6dca7c = nullptr;
    impl_initTitCircle();
    CHECK(n_gtx == 3, "phase4 getTxmDatHead still called 3x");
    CHECK((intptr_t)gtxDatArgs[0] == 0, "phase4 null dat slot -> arg 0");
    CHECK((intptr_t)gtxDatArgs[2] == 0, "phase4 null dat slot -> arg 0 (iter2)");
    CHECK(g_state.entries[0].spmanage == (void*)(0x2001),
          "phase4 build still runs");
    tc::p_dat6dca7c = savedDat;

    if (failures == 0)
        std::printf("init_tit_circle: all checks passed\n");
    return failures ? 1 : 0;
}
