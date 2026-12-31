// procIntroMenu (0x1f5354) lock tests — the Train Gallery browser.
// Locks: the state-0 gate, the arrow ±0x50 slide with the ±0xfff wrap-zero,
// the up/down/left/right nav (occupied-skip, scroll pinning, the arrow
// Position_Set args, the movecheck re-entry states), cancel → state 6 +
// pad cancel, confirm → jiggle vs exit, the page-jump row/page tables, the
// state-4/5 scroll ramp (the halved-color law + procTime + the free → state 3),
// state 6 exit fade, and the state 9 jiggle settle. Attach cells are u32
// handles resolved through the dgf::s_attachCell seam (the same resolver
// Position_Set/Free_Attach/introseam use — one mode, no divergence).
#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "graphics/proc_intro_menu.h"

#include <cstdint>
#include <cstdio>
#include <cstring>

using namespace dgf;

static int g_checks = 0;
static int g_fails = 0;
static int Check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) { ++g_fails; std::printf("FAIL %s\n", what); }
    return ok;
}

// ── The attach registry: handle -> host cell ────────────────────────────────
static constexpr int kHandles = 64;
static void* g_cells[kHandles] = {};
static uint32_t g_nextHandle = 1;
static uint32_t regNew(void* cell) {
    const uint32_t h = g_nextHandle++;
    g_cells[h] = cell;
    return h;
}
// Kind-aware resolver: the move cells and sprite cells share the registry —
// the intro port reads whatever pointer the cell holds.
static void** introResolver(int kind, int idx, uint32_t h) {
    (void)kind; (void)idx;
    if (h == 0 || h >= kHandles) return nullptr;
    return &g_cells[h];
}

// A move entry (a SprMoveEntry: Position_Set writes the original's +0x24/+0x28/+0x34 = tgtX / tgtY / done).
static SprMoveEntry g_moveBuf = {};
// A sprite entry (Paint_Color writes +0x18..+0x30; Coating_Color +0x18+idx*8 of the sortsprite).
static uint32_t g_sprBuf[0x40 / 4 + 8] = {};
// An attach pair (the x/y ints read directly).
static int32_t g_attXY[2] = {};

static GameState s;
static IntroMenuState st;
static int g_keyCmd = 0;               // the keyproc command cell
static int keyCmd0() { return g_keyCmd; }

static void resetAll() {
    s = GameState{};
    st = IntroMenuState{};
    nativeGameSession() = &s;
    std::memset(&g_moveBuf, 0, sizeof(g_moveBuf));
    std::memset(g_sprBuf, 0, sizeof(g_sprBuf));
    g_attXY[0] = -77; g_attXY[1] = -78;   // distinct sentinels
    dgf::BindAttachCell(&introResolver);
    dgf::BindIntroMenuPadCancel(nullptr);
    introMenuPadCancelCalls()[0] = 0;
    // The command keyproc: a settable command for dencon 0.
    g_keyCmd = 0;
    st.keyproc[0] = &keyCmd0;
}

// Nav harness: a 3-col grid, 8 rows, scroll 0, row 3 (mid-window).
static void primeNav() {
    resetAll();
    st.cols = 3; st.rows = 8; st.perPage = 9;
    st.strideX = 0x60; st.strideY = 0x52;
    s.introPhoto4c = 0;     // scroll
    st.row = 3;
    s.introPhoto54 = 1;     // column
    s.introstepNo = 0;      // tab 0
    s.introStates = reinterpret_cast<void*>(static_cast<intptr_t>(3));
    // tAtarrow[0] (tab 0): navX 0x10, navY 0x14, exitX 0x18, exitY 0x1c.
    st.tAtarrow[0] = 0x10; st.tAtarrow[1] = 0x14;
    st.tAtarrow[2] = 0x18; st.tAtarrow[3] = 0x1c;
    // The arrow move object.
    st.arr.moveH = regNew(&g_moveBuf);
    // Every entry unoccupied.
    for (int e = 0; e < IntroMenuState::kMaxEntries; ++e) {
        // spFlag(e, 0) = 0: tSp[e*0x54 + 0x14]
        int zero = 0;
        std::memcpy(st.tSp + e * 0x54 + 0x14, &zero, 4);
    }
}

static int moveX() { return g_moveBuf.tgtX; }
static int moveY() { return g_moveBuf.tgtY; }

int main() {
    // ── A. the state-0 gate ───────────────────────────────────────────────
    {
        resetAll();
        s.introStates = nullptr;
        Check(procIntroMenu(s, st) == 0, "gate: state 0 returns 0");
    }
    // ── B. the arrow slide ────────────────────────────────────────────────
    {
        resetAll();
        s.introStates = reinterpret_cast<void*>(static_cast<intptr_t>(3));
        st.arr.spr[0] = regNew(g_sprBuf);
        st.arr.spr[1] = regNew(g_sprBuf + 8);
        introseam::objWord(g_sprBuf, 0x64) = 0x30;
        introseam::objWord(g_sprBuf + 8, 0x64) = 0x30;
        st.slideDir = 0;
        procIntroMenu(s, st);
        Check(introseam::objWord(g_sprBuf, 0x64) == 0x80 &&
              introseam::objWord(g_sprBuf + 8, 0x64) == static_cast<int32_t>(-0x20),
              "slide dir 0: +0x50 / -0x50 lanes");
        // The wrap: drive lane 0 past +0xfff.
        introseam::objWord(g_sprBuf, 0x64) = 0xff0;
        introseam::objWord(g_sprBuf + 8, 0x64) = 0;
        procIntroMenu(s, st);   // 0xff0 + 0x50 = 0x1040 > 0xfff -> the wrap
        Check(introseam::objWord(g_sprBuf, 0x64) == 0 &&
              introseam::objWord(g_sprBuf + 8, 0x64) == 0,
              "slide: the +0xfff wrap zeroes BOTH lanes");
        // dir 1 symmetric.
        st.slideDir = 1;
        introseam::objWord(g_sprBuf, 0x64) = -0x10;
        procIntroMenu(s, st);
        Check(introseam::objWord(g_sprBuf, 0x64) == -0x60,
              "slide dir 1: -0x50 lane");
    }
    // ── C. up-nav (cmd 1) ─────────────────────────────────────────────────
    {
        primeNav();
        g_keyCmd = 1;
        s.introPhoto50 = 1;   // != scroll 0 so the movecheck FIRES
        procIntroMenu(s, st);
        Check(st.row == 2, "up: row decremented");
        Check(st.moveDir == 1 && st.rowDelta == -1, "up: the move words");
        Check(s.photono == 3 * 2 + 1, "up: photono = col + cols*row");
        // The arrow Position_Set: x = 54*strideX + navX, y = strideY*(row-scroll)+navY.
        Check(moveX() == 1 * 0x60 + 0x10, "up: arrow x = 54*strideX + atarrow");
        Check(moveY() == 0x52 * 2 + 0x14, "up: arrow y = strideY*d + atarrow");
        Check(s.introStates == reinterpret_cast<void*>(static_cast<intptr_t>(4)),
              "up: introUpMovecheck re-entry -> state 4");
        Check(s.introPhoto50 == 0, "up: the movecheck synced the scroll snapshot");
    }
    {
        // row 0: up returns without moving.
        primeNav();
        st.row = 0;
        g_keyCmd = 1;
        procIntroMenu(s, st);
        Check(st.row == 0 && moveX() == 0 && moveY() == 0,
              "up: row 0 gated (no motion)");
    }
    // ── D. down-nav (cmd 2) with the scroll pin ───────────────────────────
    {
        primeNav();
        st.row = 2;             // newRow 3: d = 3 -> the pin path (scroll = row-1)
        s.introPhoto4c = 0;
        g_keyCmd = 2;
        s.introPhoto50 = 5;
        procIntroMenu(s, st);
        Check(st.row == 3, "down: row incremented");
        Check(s.introPhoto4c == 1, "down: scroll pinned to old row (d==3)");
        Check(moveY() == 0x52 * 2 + 0x14, "down: arrow y with the re-pin (d=newRow-(old-1))");
        Check(s.introStates == reinterpret_cast<void*>(static_cast<intptr_t>(5)),
              "down: introDownMovecheck -> state 5");
    }
    // ── E. cancel (cmd 7) ─────────────────────────────────────────────────
    {
        primeNav();
        g_keyCmd = 7;
        procIntroMenu(s, st);
        Check(s.introStates == reinterpret_cast<void*>(static_cast<intptr_t>(6)),
              "cancel: state 6");
        Check(introMenuPadCancelCalls()[0] == 1, "cancel: one pad cancel");
    }
    // ── F. confirm (cmd 9, tab 1): jiggle start vs exit ───────────────────
    {
        primeNav();
        s.introstepNo = 1;      // tab 1
        st.row = 0; s.introPhoto54 = 0; s.photono = 0;
        st.protoMovie[0] = 0;   // available
        // The entry attach pair for the retX/retY stash.
        st.nor[0].attachH = regNew(g_attXY);
        st.nor[0].spr[0] = regNew(g_sprBuf);
        g_keyCmd = 9;
        procIntroMenu(s, st);
        Check(s.introStates == reinterpret_cast<void*>(static_cast<intptr_t>(9)),
              "confirm: state 9 (the jiggle)");
        Check(st.jiggle == 0x1e, "confirm: the 0x1e-frame jiggle countdown");
        Check(st.retX == -77 && st.retY == -78, "confirm: retX/retY from the attach pair");
        Check(g_sprBuf[0x30 / 4] == 0x80505aa2u && g_sprBuf[0x34 / 4] == 0,
              "confirm: Coating idx 0 at sortsprite +0x18 (record +0x30, zeroed tail)");
        Check(g_sprBuf[0x38 / 4] == 0x800f1933u && g_sprBuf[0x3c / 4] == 0,
              "confirm: Coating idx 1 at sortsprite +0x20 (record +0x38, zeroed tail)");
    }
    {
        primeNav();
        s.introstepNo = 1;
        st.row = 0; s.introPhoto54 = 0; s.photono = 0;
        st.protoMovie[0] = 1;   // UNAVAILABLE -> the exit path
        g_keyCmd = 9;
        procIntroMenu(s, st);
        Check(st.exitReason == 1 && s.introStates ==
              reinterpret_cast<void*>(static_cast<intptr_t>(7)),
              "confirm unavailable: exit reason 1 -> state 7");
        Check(introMenuPadCancelCalls()[0] == 1, "confirm unavailable: one pad cancel");
    }
    // ── G. the page-jump tables (tab 0 only) ──────────────────────────────
    {
        primeNav();
        st.row = 4;             // >3 -> rowT 3, page 2
        st.tIntropage[2 * 2 + 1] = 3;   // page 2's scroll row
        g_keyCmd = 10;
        procIntroMenu(s, st);
        Check(st.row == 3 && s.introPhoto4c == 3,
              "page up row 4: rowT 3, scroll from _T_intropage[page]");
        Check(s.introStates == reinterpret_cast<void*>(static_cast<intptr_t>(2)),
              "page jump: state 2 (the fade-in opener)");
        // tab != 0: gated out.
        primeNav();
        s.introstepNo = 1; g_keyCmd = 10;
        procIntroMenu(s, st);
        Check(s.introStates == reinterpret_cast<void*>(static_cast<intptr_t>(3)),
              "page up: tab != 0 gated (state unchanged)");
    }
    {
        primeNav();
        st.row = 2;             // <3 -> rowT 3, page 2
        st.tIntropage[2 * 2 + 1] = 3;
        g_keyCmd = 0xb;
        procIntroMenu(s, st);
        Check(st.row == 3 && s.introPhoto4c == 3, "page down row 2: rowT 3, page 2");
        // row > 4: gated.
        primeNav();
        st.row = 5; g_keyCmd = 0xb;
        procIntroMenu(s, st);
        Check(st.row == 5, "page down row 5: gated");
    }
    // ── H. the state-4 scroll ramp: the halved-color law ──────────────────
    {
        primeNav();
        s.introPhoto4c = 1;     // the departing row is cols*(4c+3) = 3 in dir up
        st.row = 0;
        st.procTime = 5;
        s.introStates = reinterpret_cast<void*>(static_cast<intptr_t>(4));
        // The departing row entry (up: scroll+3 = 4? cols*(4c+3) = 1*4 = 4):
        // color record {c0, c1, c2, a} = {0x40, 0x30, 0x20, 0x7f}.
        st.colorRec[0][0] = 0x40; st.colorRec[0][1] = 0x30;
        st.colorRec[0][2] = 0x20; st.colorRec[0][3] = 0x7f;
        // tSp flag 0 (default) -> colorOf(0); the entry's sub-count via tAt.
        st.tAt[12 * 4 + 3] = 1;
        st.nor[12].spr[0] = regNew(g_sprBuf);
        procIntroMenu(s, st);
        const int lim = (0x14 - 5) * 6;      // 0x54
        int a = 0x7f < lim ? 0x7f : lim;     // min
        const uint32_t want = (0x20u / 2) << 16 | (0x30u / 2) << 8 |
                              (0x40u / 2) | static_cast<uint32_t>(a / 2) << 24;
        Check(g_sprBuf[0x30 / 4] == want,
              "ramp: the departing row halved color (Paint at color-block +0x18)");
        Check(st.procTime == 6, "ramp: procTime incremented");
        // Drive past the ramp: the free + state 3.
        s.introStates = reinterpret_cast<void*>(static_cast<intptr_t>(4));
        st.procTime = 0x14;
        procIntroMenu(s, st);
        Check(s.introStates == reinterpret_cast<void*>(static_cast<intptr_t>(3)) &&
              st.procTime == 0, "ramp past 0x14: freed + state 3");
    }
    // ── I. the state-6 exit fade ──────────────────────────────────────────
    {
        primeNav();
        s.introstepNo = 0;
        s.introStates = reinterpret_cast<void*>(static_cast<intptr_t>(6));
        st.procTime = 0;
        procIntroMenu(s, st);   // frame 0: the park + the counter -> 1
        Check(moveX() == 0x18 && moveY() == 0x1c,
              "exit fade: the arrow parked at the tab exit slot (procTime 0 frame)");
        st.procTime = 0x13;
        procIntroMenu(s, st);
        Check(s.introStates == reinterpret_cast<void*>(static_cast<intptr_t>(8)) &&
              st.procTime == 0, "exit fade: past 0x13 -> terminal state 8");
    }
    // ── J. the state-9 jiggle settle ──────────────────────────────────────
    {
        primeNav();
        s.introStates = reinterpret_cast<void*>(static_cast<intptr_t>(9));
        s.photono = 0;
        st.jiggle = 1;          // settles this frame
        st.retX = 0x5a5a; st.retY = 0x6a6a;
        st.nor[0].attachH = regNew(g_attXY);
        st.nor[0].spr[0] = regNew(g_sprBuf);
        g_attXY[0] = 1; g_attXY[1] = 2;
        procIntroMenu(s, st);
        Check(st.jiggle == 0 && g_attXY[0] == 0x5a5a && g_attXY[1] == 0x6a6a,
              "jiggle settle: the x/y restored from ret");
        Check(g_sprBuf[0x30 / 4] == 0x80808080u, "jiggle settle: the 0x80808080 repaint");
        Check(s.introStates == reinterpret_cast<void*>(static_cast<intptr_t>(3)),
              "jiggle settle: back to state 3");
    }

    std::printf("intro_menu_test: %d checks, %d failures\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}
