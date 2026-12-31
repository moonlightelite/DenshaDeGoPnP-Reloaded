// Title state shadow (menus_b Stage 1; notes: local/research/area_menus_b_2026-10-17.md).
//
// Byte-exact counters, transitions and prompt alpha of the original's title states 7, 8, 9 and 11. It runs once
// per main-loop frame while the live screen is Title and draws nothing. Its record is separate from the session's
// titleman fields (procToTitle and the DGF_TITLEMAN_DBG print read those), and its side effects are not performed:
// sprites, sounds, BgPic, the fade enable and endLoadPut. State 11 waits for the TXM load; the caller feeds "not
// ready", so the shadow holds there (not modelled).
//
// Decompile sources (Ghidra and Binary Ninja agree on every line used here):
//   state 7  __tm_title             0x1f10d4
//   state 8  __tm_pushstart_wait    0x1f0f90
//   state 9  __tm_pushstart_decide  0x1f0ec0
//   state 10 __tm_tomovie           0x1f0e04 (the timeout target; the shadow stops there)
//   state 11 __tm_tomenu            0x1f14a8
//   procTitle dispatch              0x1f1709 (table indexed by titleman)
//   titleman record at 0x6dcba8: +0x8 S (0x6dcbb0), +0xc counter (0x6dcbb4), +0x10 S3 (0x6dcbb8), +0x14 done (0x6dcbbc)
//   DebugStartDia 0x6c8758 (no port binding, so false); DebugStartLine 0x6c8754 (state.debugStartLine)
#pragma once

#include <cstdio>
#include <cstdlib>

namespace dgf::titleshadow {

struct Shadow {
    bool active = false;    // the live screen is Title
    bool stopped = false;   // reached state 10 (__tm_tomovie 0x1f0e04, not modelled)
    int titleman = 7;       // state; the title starts at state 7 (0x1f10d4, notes: "7 at the start")
    int S = 0;              // +0x8 (0x6dcbb0)
    int counter = 0;        // +0xc (0x6dcbb4)
    int S3 = 0;             // +0x10 (0x6dcbb8)
    int done = 0;           // +0x14 (0x6dcbbc)
    int promptAlpha = 0;    // alpha byte of the prompt colour words +0x30..+0x4c; 0 at entry (descriptor 0x6090e8)
    int frame = 0;          // steps since the title was entered
    int lead = 0;           // ticks the title task spends in its init states (1, 2) before the first state-7 call: the shadow idles for them
    bool returning = false; // the title restarted from the TOP menu (lead ticks), not the boot
};

// The title restart after the TOP menu's Escape (SubProc 7 totitle_fadeout 0x1efea8 -> initTitle 0x1f1660, then the states 1 and 2): per tick of the original's capture
// (tools/lane/orig_submenu_capture.sh MODE title, cTop_n): procToTitle's 121st call (counter 120) also runs initTitle (titleman 1); the next ticks run state 1 -> 2, 2, 2
// and state 2 -> 7; the first __tm_title call (counter 1) follows, i.e. 4 ticks of lead after the tick that left the TOP fade.
inline constexpr int kTitleReturnLead = 4;

// __tm_tomenu: the menu queue is started at counter 0x3c (60) and checkTxmDat (0x1f14a8) first succeeds on the tick whose counter is 63 in the
// original (per-tick capture mg_tt: S3 = counter - 63; done at S3 = 21, counter 83); the caller feeds txmReady only from this counter on.
inline constexpr int kTxmReadyCounter = 63;

// DGF_TITLE_PROMPT_DBG (default off): print the shadow after each frame.
inline bool promptDbg() {
    static const bool on = std::getenv("DGF_TITLE_PROMPT_DBG") != nullptr;
    return on;
}

// DGF_TITLE_NO_ATTRACT (default off): the attract-mode auto-confirm on the Title screen is skipped, so a timing run
// holds the title until a key (the Title case of the attract block in main.cpp; SubChoose keeps its confirm).
inline bool attractConfirmOff() {
    static const bool off = std::getenv("DGF_TITLE_NO_ATTRACT") != nullptr;
    return off;
}

// The sound calls of the title states (VoicePlay, SePlay): the shadow is a header with no sound layer, main.cpp binds them.
struct AudioHooks {
    void (*voicePlay)(int code) = nullptr;
    void (*sePlay)(int code) = nullptr;
    void (*bgmPlay)(int id, int loop) = nullptr;
};
// The BgPic calls of the title states (the renderer binds them; the shadow draws nothing):
//   titleStart(cnt): the title scene's BG request (_com_autobgpic_title 0x1aa75c, slot 1 pic 0x46) after com_initBgPic; called on the shadow's first step (the first
//                    __tm_title call), cnt = the __in_0 call counter of the BG at that tick in the original's capture (boot 6, restart after the TOP 3)
//   toMenu():        __tm_tomenu at counter 0x3c: com_cancelBgPic(1) (the title BG becomes the secondary record, __out_0) + _com_autobgpic_menu (tgt colour, slot 0 request)
//                    + procBgPic + MenuQueue + startLoadPut
//   topCancel():     totitle_fadeout / procToTitle at counter 0: com_cancelBgPic(0) (the menu photo becomes the secondary record, __out_0)
//   loaded():        __tm_tomenu: checkTxmDat succeeded -> endLoadPut (the "loading" blades of procLoadPut end), S3 = 1
struct BgHooks {
    void (*titleStart)(int cnt) = nullptr;
    void (*toMenu)() = nullptr;
    void (*topCancel)() = nullptr;
    void (*loaded)() = nullptr;
};
inline BgHooks& bgHooks() {
    static BgHooks h;
    return h;
}
inline constexpr int kBootInCnt = 5;      // __in_0's call counter of the title BG after the procBgPic of the first __tm_title tick (the timeline row with counter 1: s1_cnt 5; the frames
                                          // ti_10 .. ti_60 of the port at MAE 0.06 - 0.6 with this value, one tick off with 6)
inline constexpr int kReturnInCnt = 3;    // ... after the title restarted from the TOP menu (capture mg_tt, cTop_n)
inline AudioHooks& audioHooks() {
    static AudioHooks h;
    return h;
}

// Called once per main-loop frame with whether the live screen is Title. It re-arms on the edge into Title, so
// Playing frames (which skip the menu block) cannot leave a stale record behind.
inline void observe(Shadow& sh, bool onTitle, int lead = 0) {
    if (onTitle && !sh.active) {
        sh = Shadow{};
        sh.active = true;
        sh.lead = lead;
        sh.returning = lead > 0;
    } else if (!onTitle) {
        sh.active = false;
    }
}

inline void toPushWait(Shadow& sh) {
    sh.titleman = 8;        // __tm_title 0x1f10d4: state 8
    sh.S = 0;               // 0x1f10d4: S, counter and S3 are zeroed on entry
    sh.counter = 0;
    sh.S3 = 0;
}

inline void toDecide(Shadow& sh) {
    sh.titleman = 9;        // __tm_pushstart_wait 0x1f0f90: state 9
    sh.S = 0;               // 0x1f0f90: S, counter and S3 are zeroed on entry
    sh.counter = 0;
    sh.S3 = 0;
}

inline void toMenu(Shadow& sh) {
    sh.titleman = 11;       // __tm_pushstart_decide 0x1f0ec0: state 11
    sh.S = 0;               // 0x1f0ec0: S, counter and S3 are zeroed on entry
    sh.counter = 0;
    sh.S3 = 0;
}

// __tm_title (state 7), 0x1f10d4. The first call builds the scene (_com_autobgpic_title, six entrySprite calls,
// the sprite cancels), which is not modelled; only its S flag is set.
inline void stepTitle(Shadow& sh, bool debugPath) {
    if (sh.S == 0) sh.S = 1;        // 0x1f10d4: the first call sets S = 1
    if (debugPath) {                // 0x1f10d4: DebugStartDia or DebugStartLine -> state 8 at once
        toPushWait(sh);
        return;
    }
    sh.counter += 1;                // 0x1f10d4: counter + 1 is stored before the test
    if (sh.counter > 30) {          // 0x1e = 30 (0x1f10d4): counter > 30 -> state 8
        toPushWait(sh);
    }
}

// __tm_pushstart_wait (state 8), 0x1f0f90: VoicePlay(0x81b) (TITLE_CALL.wav) at counter 0, before anything else, and SePlay(0) on the Enter key.
inline void stepPushWait(Shadow& sh, bool debugPath, bool keyHeld) {
    const int c = sh.counter;                       // 0x1f0f90: the counter before the increment
    if (c == 0 && audioHooks().voicePlay) audioHooks().voicePlay(0x81b);
    sh.promptAlpha = (c % 120) * 128 / 120;         // 0x78 = 120, 0x80 = 128 (0x1f0f90): ((c % 0x78) * 0x80) / 0x78
    sh.counter = c + 1;                             // 0x1f0f90: *(param_1+0xc) = counter + 1
    if (debugPath) {                                // 0x1f0f90 else branch: DebugStart* -> state 9
        toDecide(sh);
        return;
    }
    if (keyHeld) {                                  // 0x800 = Enter (0x1f0f90 getMenuKey(0) & 0x800; warning_screen_input.md:11)
        if (audioHooks().sePlay) audioHooks().sePlay(0);   // 0x1f0f90: SePlay(0)
        toDecide(sh);
        return;
    }
    if (sh.counter > 3000) {                        // 0xbb8 = 3000 (0x1f0f90): timeout
        sh.titleman = 10;                           // 0x1f0f90: state 10 (__tm_tomovie 0x1f0e04)
        sh.S = 0;
        sh.counter = 0;
        sh.S3 = 0;
    }
}

// __tm_pushstart_decide (state 9), 0x1f0ec0. The com_cancelAutoBgPic at counter 0 is not performed.
inline void stepDecide(Shadow& sh, bool debugPath) {
    const int c = sh.counter;                       // 0x1f0ec0: the counter before the increment
    sh.promptAlpha = (c & 1) ? 0x80 : 0x68;         // 0x80000000 / 0x68000000 (0x1f0ec0): blink by counter bit 0, top byte
    if (debugPath) {                                // 0x1f0ec0 else branch: DebugStart* -> state 11
        toMenu(sh);
        return;
    }
    sh.counter = c + 1;                             // 0x1f0ec0
    if (sh.counter > 60) {                          // 0x3c = 60 (0x1f0ec0): counter > 60 -> state 11
        toMenu(sh);
    }
}

// __tm_tomenu (state 11), 0x1f14a8. BgmPlay(0x1b, 1) at counter 0 (the menu music starts here; the title itself has no music). TitleBGFadeoutEnable at
// counter 0, the title release at counter 30 (0x1e), the BgPic and menu queue at counter 60 (0x3c) and endLoadPut are not performed. The TXM wait is
// fed by the caller; "not ready" holds the state here.
inline void stepToMenu(Shadow& sh, bool txmReady) {
    const int c = sh.counter;
    if (c == 0 && audioHooks().bgmPlay) audioHooks().bgmPlay(0x1b, 1);   // 0x1f14a8 (0x1f150e): BgmPlay(0x1b, 1)
    if (c == 0) sh.promptAlpha = 0;                 // 0x1f14a8: the alpha bytes are cleared at counter 0
    if (c == 0x3c && bgHooks().toMenu) bgHooks().toMenu();   // 0x1f14a8 (counter 0x3c): the BgPic hand-over and the menu queue
    if (sh.S3 == 0) {                               // 0x1f14a8: wait for the TXM load
        if (txmReady) {                             // 0x1f14a8: checkTxmDat -> endLoadPut -> S3 = 1
            if (bgHooks().loaded) bgHooks().loaded();
            sh.S3 = 1;
        }
        sh.counter = c + 1;                         // 0x1f14a8: the counter runs while it waits
        return;
    }
    sh.S3 += 1;                                     // 0x1f14a8: S3 counts the frames after the load
    if (sh.S3 > 20) {                               // 0x14 = 20 (0x1f14a8): done, and the counter is not incremented
        sh.done = 1;                                // 0x1f14a8: +0x14 (0x6dcbbc); procTitle returns done == 1
        return;
    }
    sh.counter = c + 1;                             // 0x1f14a8
}

// One frame of the shadow. keyHeld is the raw Enter level (bit 0x800 of getMenuKey(0)); debugStartLine is
// state.debugStartLine; txmReady is the state-11 TXM poll, which the caller passes as false (not modelled).
inline void step(Shadow& sh, bool keyHeld, bool debugStartDia, int debugStartLine, bool txmReady) {
    if (!sh.active || sh.stopped || sh.done) return;
    if (sh.lead > 0) { sh.lead -= 1; return; }      // the init states 1 / 2 of a restarted title: nothing of the shadow runs yet
    sh.frame += 1;
    const bool debugPath = debugStartDia || debugStartLine != 0;  // 0x6c8758 / 0x6c8754: the debug branch of states 7, 8 and 9
    switch (sh.titleman) {
        case 7:  stepTitle(sh, debugPath); break;                 // __tm_title 0x1f10d4
        case 8:  stepPushWait(sh, debugPath, keyHeld); break;     // __tm_pushstart_wait 0x1f0f90
        case 9:  stepDecide(sh, debugPath); break;                // __tm_pushstart_decide 0x1f0ec0
        case 11: stepToMenu(sh, txmReady); break;                 // __tm_tomenu 0x1f14a8
        default: sh.stopped = true; break;                        // 10 = __tm_tomovie 0x1f0e04 (not modelled)
    }
    if (promptDbg()) {
        std::printf("[titleshadow] f=%d tm=%d counter=%d S=%d S3=%d done=%d alpha=0x%02x key=%d%s\n",
                    sh.frame, sh.titleman, sh.counter, sh.S, sh.S3, sh.done,
                    sh.promptAlpha, keyHeld ? 1 : 0, sh.stopped ? " stopped(tm10)" : "");
    }
}

}  // namespace dgf::titleshadow
