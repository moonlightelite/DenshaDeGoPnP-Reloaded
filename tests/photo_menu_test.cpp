// procPhotoMenu (0x1fb2a8) lock tests — the 10-state photo-gallery viewer.
// Locks the brief's 8 behaviours plus the decompile-verified quirks: the
// state-0 gate, the sparse nav scans with unconditional wrap, the exactly-one
// BgPic request + RGB per move, the zoom toggle edge machine, both exit
// paths, all four fade ramps with their exact thresholds, the palette color
// word, the handles[1..count] pre-increment walk, and the next-nav -> state-2
// fallthrough (brief said state stays 3 — decompile wins).
#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "graphics/proc_photo_menu.h"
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

// ── menu-pad seam recorders ─────────────────────────────────────────────────
static int g_padInitCalls = 0, g_padCancelCalls = 0, g_padEntryCalls = 0;
static int g_padEntryLast = -1;
static void padInitRec()   { ++g_padInitCalls; }
static void padEntryRec(int id) { ++g_padEntryCalls; g_padEntryLast = id; }
static void padCancelRec() { ++g_padCancelCalls; }
static void resetPad() {
    g_padInitCalls = g_padCancelCalls = g_padEntryCalls = 0; g_padEntryLast = -1;
}

// ── key dispatch recorder (Photo_Keyproc seam) ──────────────────────────────
static int g_keyCmd = 0;
static int keyRet() { return g_keyCmd; }

// ── fixtures ────────────────────────────────────────────────────────────────
static constexpr int kSprs = 3;
static uint32_t g_sprBuf[kSprs][0x50 / 4];          // Paint_Color targets; the
                                                    // caller passes spr+0x18 and
                                                    // Paint_Color writes at
                                                    // p+0x18.. => sprite+0x30.
static void*     g_handleTab[kSprs + 2];            // DAT_006df338 mirror
static unsigned char g_photoSp[kSprs * 0x18];       // _TP_photo_sp mirror
static unsigned char g_colorSel[4 * 0x10];          // _T_color_photosel mirror
alignas(8) static unsigned char g_tgt[0x80];         // the sprmove entry (a SprMoveEntry: Position_Set writes tgtX / tgtY / done = the original's +0x24 / +0x28 / +0x34)
static unsigned char g_attObj[0x20];                // the sprattach object

static void putPalEntry(int k, uint32_t b, uint32_t g, uint32_t r) {
    std::memcpy(g_colorSel + k * 0x10,      &b, 4);
    std::memcpy(g_colorSel + k * 0x10 + 4,  &g, 4);
    std::memcpy(g_colorSel + k * 0x10 + 8,  &r, 4);
}
static void resetState(GameState& s, PhotoMenuState& st) {
    s = GameState{};
    nativeGameSession() = &s;
    bgstate::g_mdglobal[2] = {};
    bgstate::g_tgtCol[0] = bgstate::g_tgtCol[1] = bgstate::g_tgtCol[2] = 0;
    bgstate::g_bgPicRGBDirty = false;
    bgstate::g_bgwordman.state = 0;
    st = PhotoMenuState{};
    resetPad();
    g_keyCmd = 0;
    std::memset(g_sprBuf, 0, sizeof(g_sprBuf));
    std::memset(g_handleTab, 0, sizeof(g_handleTab));
    std::memset(g_photoSp, 0, sizeof(g_photoSp));
    std::memset(g_colorSel, 0, sizeof(g_colorSel));
    std::memset(g_tgt, 0, sizeof(g_tgt));
    *reinterpret_cast<int*>(g_tgt + offsetof(SprMoveEntry, done)) = 0x5a5a;   // sentinel: the done clear must be a real store
    std::memset(g_attObj, 0, sizeof(g_attObj));
    for (int i = 0; i < kSprs; ++i) {
        g_handleTab[i + 1] = g_sprBuf[i];
        const int pal = (i == 1) ? 2 : i;             // sprite 1 samples entry 2
        std::memcpy(g_photoSp + i * 0x18 + 0x14, &pal, 4);
    }
    putPalEntry(0, 0xA1, 0xB2, 0xC3);
    putPalEntry(2, 0x10, 0x20, 0x30);
    // _commandattach harness: fill ONLY the +8 (sprattach) slot. 8-byte host
    // pointers at both 4-byte-strided slots (+8/+0xc) overlap their tails
    // (the 32-bit original had true 4-byte slots); cancelSprAttach nulls the
    // +8 qword before cancelSprMove reads +0xc, so the sequencing stays safe
    // with +0x10.. zero. Tests needing Position_Set (state 1, exits) write
    // the move pointer at +0xc themselves — no Free_Attach runs there.
    void* ap = g_attObj;  std::memcpy(st.photoAttach + 0x08, &ap, sizeof(void*));
    st.photoSp = g_photoSp;
    st.colorPhotosel = g_colorSel;
    st.spriteCount = kSprs;
    st.spriteHandles = g_handleTab;
    g_attObj[0] = 0x34;                            // base_x sentinel (cancel preserves +0)
    *reinterpret_cast<int*>(g_attObj + 8) = 0x4141; // attach count at +8 (cancel zeroes it)
    g_tgt[0] = 0x56;
    st.at[0] = 0x111; st.at[1] = 0x222; st.at[2] = 0x333; st.at[3] = 0x444;
    st.at[4] = 0;                                     // Free_Attach count 0: no recursion
    st.keyprocTab[0] = keyRet;
}

int main() {
    BindMenuPadPut(padInitRec, padEntryRec, padCancelRec);
    GameState s;
    PhotoMenuState st;

    // ── 1. state 0 gate: return, nothing touched ────────────────────────────
    {
        resetState(s, st);
        st.state = 0;
        st.procTime = 7;
        bgstate::g_mdglobal[2].queueReq = 5;
        procPhotoMenu(st);
        Check(st.procTime == 7, "gate: proc_time untouched at state 0");
        Check(bgstate::g_mdglobal[2].queueReq == 5, "gate: bg slot untouched at state 0");
        Check(g_padCancelCalls == 0, "gate: no pad calls at state 0");
        Check(g_sprBuf[0][12] == 0, "gate: no paint at state 0");
    }

    // ── 2. state 1: reposition + state = 2 ──────────────────────────────────
    {
        resetState(s, st);
        st.state = 1;
        {   // Position_Set path: the move pointer lives at +0xc (no Free_Attach here)
            void* tp = g_tgt; std::memcpy(st.photoAttach + 0x0c, &tp, sizeof(void*));
        }
        procPhotoMenu(st);
        Check(st.state == 2, "state1: -> 2");
        const int tx = *reinterpret_cast<int*>(g_tgt + offsetof(SprMoveEntry, tgtX));
        const int ty = *reinterpret_cast<int*>(g_tgt + offsetof(SprMoveEntry, tgtY));
        const int tz = *reinterpret_cast<int*>(g_tgt + offsetof(SprMoveEntry, done));
        Check(tx == 0x111 && ty == 0x222, "state1: Position_Set(at[0], at[1])");
        Check(tz == 0, "state1: move entry +0x34 zeroed");
        Check(st.procTime == 0, "state1: proc_time untouched");
    }

    // ── 3. state 2 fade-in: paint + tail, transition at old t > 0x14 ───────
    {
        resetState(s, st);
        st.state = 2;
        st.procTime = 3;
        procPhotoMenu(st);
        const uint32_t a3 = static_cast<uint32_t>(3) * 0x6000000u;
        Check(g_sprBuf[0][12] == (0xC3u << 16 | 0xB2u << 8 | 0xA1u | a3),
              "state2: sprite0 color = B|G<<8|R<<16|alpha (entry 0)");
        Check(g_sprBuf[0][13] == 0, "state2: interleaved word +0x1c zeroed");
        // sprite 2's palette idx is 2 as well (i==2 -> pal=i): painted with entry 2.
        Check(g_sprBuf[2][12] == (0x30u << 16 | 0x20u << 8 | 0x10u | a3),
              "state2: sprite2 color (entry 2)");
        Check(st.procTime == 4 && st.state == 2, "state2: tail t++ and stay");
        // handles[0] never touched (pre-increment walk):
        static uint32_t sentinel[0x38 / 4] = {1, 2, 3, 4};
        g_handleTab[0] = sentinel;
        procPhotoMenu(st);
        Check(sentinel[0] == 1 && sentinel[3] == 4, "state2: handles[0] skipped");
        g_handleTab[0] = nullptr;
        // Ramp to the threshold: old t = 0x14 -> stays; old t = 0x15 -> state 3.
        st.procTime = 0x14;
        procPhotoMenu(st);
        Check(st.state == 2 && st.procTime == 0x15, "state2: t=0x14 keeps fading");
        procPhotoMenu(st);
        Check(st.state == 3 && st.procTime == 0, "state2: old t=0x15 -> state 3, t=0");
    }

    // ── 4. state 2 latch gate: no paint, tail still runs ────────────────────
    {
        resetState(s, st);
        st.state = 2;
        st.cmd5Latch = 1;
        st.procTime = 2;
        procPhotoMenu(st);
        Check(g_sprBuf[0][12] == 0, "state2 latch: paint skipped");
        Check(st.procTime == 3, "state2 latch: tail still t++");
    }

    // ── 5. state 3, unbound command: default -> return, nothing changes ─────
    {
        resetState(s, st);
        st.state = 3;
        st.photoIndex = 9;
        g_keyCmd = 0;
        procPhotoMenu(st);
        Check(st.state == 3 && st.photoIndex == 9, "state3: cmd 0 default returns");
        Check(g_padCancelCalls == 0 && bgstate::g_mdglobal[2].queueReq == 0,
              "state3: cmd 0 has no side effects");
    }

    // ── 6. nav prev (cmd 1): sparse scan, BgPic swap, attach free ───────────
    {
        resetState(s, st);
        st.state = 3;
        st.photoIndex = 5;
        st.trainPhotoFlag[2] = 1;                     // candidates 4,3 are zero
        st.trainPhotoFlag[9] = 1;
        for (int i = 0; i < 44; ++i) st.photoImage[i] = 0x500 + i;
        g_keyCmd = 1;
        g_attObj[0] = 0x34; *reinterpret_cast<int*>(g_attObj + 8) = 0x4141; g_tgt[0] = 0x56;
        void* ap = g_attObj; std::memcpy(st.photoAttach + 0x08, &ap, sizeof(void*));

        procPhotoMenu(st);
        Check(st.photoIndex == 2, "prev: sparse scan skips zero flags (5->2)");
        Check(st.navFlag == 0, "prev: _20_ cleared");
        Check(st.state == 3, "prev: state stays 3 (brief-confirmed)");
        Check(bgstate::g_mdglobal[2].picIdx == 0x502, "prev: entryBgPic(2, image[2], 0)");
        Check(bgstate::g_mdglobal[2].procId == 0 && bgstate::g_mdglobal[2].queueReq == 1,
              "prev: proc 0 / queueReq 1");
        Check(bgstate::g_tgtCol[0] == 0x80 && bgstate::g_tgtCol[1] == 0x80 &&
              bgstate::g_tgtCol[2] == 0x80, "prev: setBgPicRGB(0x80,0x80,0x80)");
        Check(*reinterpret_cast<int*>(g_attObj + 8) == 0 && g_attObj[0] == 0x34,
              "prev: sprattach count@+8 zeroed, base_x preserved (0x20d914)");
        Check(g_padCancelCalls == 0,
              "prev: NO cancelMenuPadPut (case-1 returns before the shared tail)");
        void* ap2; std::memcpy(&ap2, st.photoAttach + 0x08, sizeof(void*));
        Check(ap2 == nullptr, "prev: sprattach slot nulled");
        void* tp2; std::memcpy(&tp2, st.photoAttach + 0x0c, sizeof(void*));
        Check(tp2 == nullptr, "prev: sprmove slot nulled (Position_Set then no-ops)");
        Check(bgstate::g_bgwordman.state == 0, "prev: no onBgWord on nav");
    }

    // ── 7. prev wrap: 0 -> 0x2b unconditionally ─────────────────────────────
    {
        resetState(s, st);
        st.state = 3;
        st.photoIndex = 0;
        // flag[0x2b] deliberately ZERO — wrap must take it anyway.
        st.photoImage[0x2b] = 0x777;
        g_keyCmd = 1;
        procPhotoMenu(st);
        Check(st.photoIndex == 0x2b, "prev: wrap 0 -> 0x2b without flag check");
        Check(bgstate::g_mdglobal[2].picIdx == 0x777, "prev wrap: BgPic gets image[0x2b]");
    }

    // ── 8. nav next (cmd 2): sparse scan + falls into case-1 (state = 2!) ───
    {
        resetState(s, st);
        st.state = 3;
        st.photoIndex = 2;
        st.trainPhotoFlag[4] = 1;                     // candidate 3 zero, 4 set
        st.photoImage[4] = 0x604;
        g_keyCmd = 2;
        void* ap = g_attObj; std::memcpy(st.photoAttach + 0x08, &ap, sizeof(void*));
        procPhotoMenu(st);
        Check(st.photoIndex == 4, "next: sparse scan forward (2->4)");
        Check(st.state == 2, "next: DECOMPILE QUIRK — falls into case-1, state = 2");
        Check(bgstate::g_mdglobal[2].picIdx == 0x604, "next: entryBgPic(2, image[4], 0)");
        Check(bgstate::g_tgtCol[0] == 0x80 && bgstate::g_tgtCol[2] == 0x80,
              "next: setBgPicRGB(0x80,0x80,0x80)");
        Check(g_padCancelCalls == 0,
              "next: NO cancelMenuPadPut (early return inside the case-1 block)");
    }
    {
        // Corrected: re-run and assert the real count (0 cancels on next).
        resetState(s, st);
        st.state = 3;
        st.photoIndex = 0;
        st.trainPhotoFlag[1] = 1;
        g_keyCmd = 2;
        procPhotoMenu(st);
        Check(st.photoIndex == 1 && st.state == 2, "next(2): scan + state 2");
        Check(g_padCancelCalls == 0, "next: NO cancelMenuPadPut (early return in case-1)");
    }

    // ── 9. next wrap: 0x2b -> 0 unconditionally ─────────────────────────────
    {
        resetState(s, st);
        st.state = 3;
        st.photoIndex = 0x2b;
        st.photoImage[0] = 0x800;
        g_keyCmd = 2;
        procPhotoMenu(st);
        Check(st.photoIndex == 0, "next: wrap 0x2b -> 0 without flag check");
        Check(bgstate::g_mdglobal[2].picIdx == 0x800, "next wrap: BgPic gets image[0]");
    }

    // ── 10. index bounds across repeated wraps ──────────────────────────────
    {
        resetState(s, st);
        st.state = 3;
        st.photoIndex = 0x2a;
        g_keyCmd = 2;
        for (int i = 0; i < 100; ++i) {
            procPhotoMenu(st);
            if (st.state != 2) { Check(false, "bounds: next keeps re-fading"); break; }
            st.state = 3;                              // re-arm nav
            if (st.photoIndex < 0 || st.photoIndex > 0x2b) {
                Check(false, "bounds: index left [0,0x2b]"); break;
            }
        }
        Check(true, "bounds: 100 next-wraps stay in range");
        st.photoIndex = 1;
        g_keyCmd = 1;
        for (int i = 0; i < 100; ++i) {
            procPhotoMenu(st);
            if (st.photoIndex < 0 || st.photoIndex > 0x2b) {
                Check(false, "bounds: prev left [0,0x2b]"); break;
            }
        }
        Check(true, "bounds: 100 prev-wraps stay in range");
    }

    // ── 11. zoom toggle: first press (sub 0) -> latch, sub=1, state 10 ──────
    {
        resetState(s, st);
        st.state = 3;
        st.zoomSub = 0;
        st.cmd5Latch = 0;
        g_keyCmd = 5;
        procPhotoMenu(st);
        Check(st.cmd5Latch == 1, "zoom1: latch set");
        Check(st.zoomSub == 1, "zoom1: sub = 1");
        Check(st.state == 10, "zoom1: state = 10");
        Check(g_padCancelCalls == 1, "zoom1: cancelMenuPadPut via tail");
        Check(g_padInitCalls == 0 && g_padEntryCalls == 0, "zoom1: no pad re-init");
    }

    // ── 12. state 10 zoom-open fade: alpha (0x14-t)*A, transition t+1 > 0x14 ─
    {
        resetState(s, st);
        st.state = 10;
        st.procTime = 0;
        st.cmd5Latch = 1;                              // latch must NOT gate 9/10
        procPhotoMenu(st);
        const uint32_t a20 = static_cast<uint32_t>(0x14) * 0x6000000u;   // 0x78000000
        Check(g_sprBuf[0][12] == (0xC3u << 16 | 0xB2u << 8 | 0xA1u | a20),
              "state10: alpha (0x14-t)*A painted DESPITE latch=1 (no gate)");
        Check(st.procTime == 1 && st.state == 10, "state10: t++ and stay");
        st.procTime = 0x13;                            // t+1 = 0x14, not > 0x14
        procPhotoMenu(st);
        Check(st.state == 10 && st.procTime == 0x14, "state10: t=0x13 keeps fading");
        procPhotoMenu(st);                             // t=0x14: t+1 > 0x14
        Check(st.state == 3 && st.procTime == 0, "state10: t=0x14 -> state 3, t=0");
    }

    // ── 13. zoom second press (sub 1): latch clear, sub=0, state 9 ──────────
    {
        resetState(s, st);
        st.state = 3;
        st.zoomSub = 1;
        st.cmd5Latch = 1;
        g_keyCmd = 5;
        procPhotoMenu(st);
        Check(st.cmd5Latch == 0, "zoom2: latch cleared");
        Check(st.zoomSub == 0, "zoom2: sub = 0");
        Check(st.state == 9, "zoom2: state = 9");
        Check(g_padInitCalls == 1 && g_padEntryCalls == 1 && g_padEntryLast == 0x11,
              "zoom2: initMenuPadPut + entryMenuPadPut(0x11)");
        Check(g_padCancelCalls == 0, "zoom2: no cancel on the re-init path");
    }

    // ── 14. state 9 zoom-return fade: alpha t*A, transition t+1 > 0x13 ──────
    {
        resetState(s, st);
        st.state = 9;
        st.procTime = 0x12;
        procPhotoMenu(st);
        const uint32_t a18 = static_cast<uint32_t>(0x12) * 0x6000000u;
        Check(g_sprBuf[0][12] == (0xC3u << 16 | 0xB2u << 8 | 0xA1u | a18),
              "state9: alpha t*A");
        Check(st.state == 9 && st.procTime == 0x13, "state9: t=0x12 keeps fading");
        procPhotoMenu(st);                             // t=0x13: t+1 = 0x14 > 0x13
        Check(st.state == 3 && st.procTime == 0, "state9: t=0x13 -> state 3, t=0");
    }

    // ── 15. cmd 5 while zoomed, first press: latch only, no state change ────
    {
        resetState(s, st);
        st.state = 3;
        st.zoomSub = 1;
        st.cmd5Latch = 0;
        g_keyCmd = 5;
        procPhotoMenu(st);
        Check(st.cmd5Latch == 1 && st.zoomSub == 1 && st.state == 3,
              "zoom-while-zoomed: latch set, no state change");
        Check(g_padCancelCalls == 1, "zoom-while-zoomed: tail cancel ran");
    }

    // ── 16. cmd 5 second press with sub 0: latch cleared, no state change ───
    {
        resetState(s, st);
        st.state = 3;
        st.zoomSub = 0;
        st.cmd5Latch = 1;
        g_keyCmd = 5;
        procPhotoMenu(st);
        Check(st.cmd5Latch == 0 && st.zoomSub == 0 && st.state == 3,
              "zoom2-sub0: latch cleared, no state change");
        Check(g_padInitCalls == 1 && g_padEntryLast == 0x11,
              "zoom2-sub0: pad re-init still runs");
    }

    // ── 17. exit cmd 7: reason 1, state 6, onBgWord + autobgpic tint ────────
    {
        resetState(s, st);
        st.state = 3;
        st.photoIndex = 7;
        st.zoomSub = 1;
        bgstate::g_mdglobal[2].queueReq = 2;
        bgstate::g_mdglobal[2].cdBuf = 5;
        bgstate::g_bgwordman.state = 1;
        g_keyCmd = 7;
        {   // Position_Set(at[2],at[3]) runs BEFORE com_cancelBgPic: move ptr needed
            void* tp = g_tgt; std::memcpy(st.photoAttach + 0x0c, &tp, sizeof(void*));
        }
        procPhotoMenu(st);
        Check(st.exitReason == 1, "exit7: _12_ = 1");
        Check(st.state == 6, "exit7: state = 6");
        Check(bgstate::g_mdglobal[2].queueReq == 0, "exit7: com_cancelBgPic(2) (queue 2->0)");
        Check(bgstate::g_bgwordman.state == 2, "exit7: onBgWord (1 -> 2)");
        Check(s.bgPicR == 0x4c && s.bgPicG == 0x50 && s.bgPicB == 0x38,
              "exit7: _com_autobgpic_menu tint 0x4c/0x50/0x38");
        const int tx = *reinterpret_cast<int*>(g_tgt + offsetof(SprMoveEntry, tgtX));
        const int ty = *reinterpret_cast<int*>(g_tgt + offsetof(SprMoveEntry, tgtY));
        Check(tx == 0x333 && ty == 0x444, "exit7: Position_Set(at[2], at[3])");
        Check(g_padCancelCalls == 1, "exit7: exactly one cancelMenuPadPut");
        Check(st.zoomSub == 1, "exit7: zoomSub untouched by exit");
    }

    // ── 18. exit cmd 8: reason 2, state 6, NO onBgWord / NO tint ────────────
    {
        resetState(s, st);
        st.state = 3;
        st.photoIndex = 3;
        bgstate::g_mdglobal[2].queueReq = 2;
        g_keyCmd = 8;
        bgstate::g_mdglobal[2].cdBuf = 5;
        bgstate::g_bgwordman.state = 1;
        {   // Position_Set(at[2],at[3]) runs BEFORE com_cancelBgPic: move ptr needed
            void* tp = g_tgt; std::memcpy(st.photoAttach + 0x0c, &tp, sizeof(void*));
        }
        procPhotoMenu(st);
        Check(st.exitReason == 2, "exit8: _12_ = 2");
        Check(st.state == 6, "exit8: state = 6");
        Check(bgstate::g_mdglobal[2].queueReq == 0, "exit8: com_cancelBgPic(2)");
        Check(bgstate::g_bgwordman.state == 1, "exit8: NO onBgWord (state stays 1)");
        Check(s.bgPicR == 0 && s.bgPicG == 0 && s.bgPicB == 0,
              "exit8: NO _com_autobgpic_menu tint");
        Check(g_padCancelCalls == 1, "exit8: one cancelMenuPadPut (shared tail)");
    }

    // ── 19. state 6 close fade: alpha (100-t)*A, -> state 8 at t >= 99 ──────
    {
        resetState(s, st);
        st.state = 6;
        st.procTime = 0;
        procPhotoMenu(st);
        const uint32_t a100 = static_cast<uint32_t>(100) * 0x6000000u;   // truncates!
        Check(g_sprBuf[0][12] == (0xC3u << 16 | 0xB2u << 8 | 0xA1u | a100) &&
              a100 == 0x58000000u,
              "state6: alpha (100-t)*A truncated to 0x58000000 at t=0");
        Check(st.procTime == 1 && st.state == 6, "state6: t++ and stay");
        st.procTime = 98;
        procPhotoMenu(st);
        Check(st.state == 6 && st.procTime == 99, "state6: t=98 keeps fading");
        procPhotoMenu(st);                             // t=99: t+1 = 100 not < 100
        Check(st.state == 8 && st.procTime == 0, "state6: t=99 -> state 8, t reset");
        // state 8 is terminal in this proc (default):
        bgstate::g_mdglobal[2].queueReq = 9;
        procPhotoMenu(st);
        Check(bgstate::g_mdglobal[2].queueReq == 9 && st.state == 8,
              "state8: terminal (outer default) — exit consumer drives the close");
    }

    // ── 20. state 6 latch gate: no paint, counter still runs ────────────────
    {
        resetState(s, st);
        st.state = 6;
        st.cmd5Latch = 1;
        st.procTime = 5;
        procPhotoMenu(st);
        Check(g_sprBuf[0][12] == 0, "state6 latch: paint skipped");
        Check(st.procTime == 6, "state6 latch: counter still runs");
    }

    std::printf("photo_menu_test: %d checks, %d failures\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}
// REGISTER: add_executable(dgf_photo_menu_test tests/photo_menu_test.cpp) + gfx_fp_flags + link dgf_gamelogic + add_test
