// src/graphics/proc_intro_menu.h — procIntroMenu @0x1f5354 — the Train
// Gallery / Encyclopedia browser (byte-exact port).
//
// Decoded from the 845-line Ghidra decompile (program `dgf`) plus targeted
// Thumb-2 disassembly spot checks. The brief (local/research/layer_briefs/
// procIntroMenu.md §1) is confirmed: entry 0x1f5354, thumb2, sole caller
// MenuTask @0x1ef8b0 (unconditional every menu frame), state word
// intro_states @0x6dce30 (0 = inactive).
//
// Decompile-vs-disassembly discrepancies found and CORRECTED in this port
// (disassembly is ground truth):
//   * The state-9 "confirm jiggle" nudge is an inlined NEON vadd.i32 pair-add
//     — per-32-bit-lane, NO cross-lane carry. The decompile renders it as a
//     64-bit VectorAdd. Case 6's immediate is `vmov.i8 d16,#0xff` (byte
//     replicated => both lanes 0xffffffff => x-1,y-1), NOT the decompile's
//     0x000000ff (x+0xff,y). Cases 0/2/8 = lane pairs (-1,+1),(+1,+1),(+1,-1).
//   * The outer switch covers states 1..9 ONLY (subs r2,r4,#1; cmp r2,#8;
//     bhi return; 9-entry table @0x1f53b0; states 4 and 5 share the entry
//     0x1f5673; state 8 -> plain return 0). The page jump (commands 10/0xb)
//     lives in the INNER switch (keyproc command) — its table @0x1f557c has
//     11 entries: cmd 5/6 -> return 0.
//   * Page-jump targets resolved from the command-table heads: 0x1f5915
//     (cmd 10, page up) and 0x1f57cf (cmd 0xb, page down). Shared target
//     blocks: 0x1f661e (row 1, page 1), 0x1f6626 (r5=2 only — row target is
//     the r4 live value = intro_states = 3, page 2), 0x1f57f8 (row 5, page
//     3), 0x1f5940 (r4 = r5 = r1 = tab = 0 => row 0, page 0; reached from
//     cmd 10 row==1 and cmd 0xb row<0). Ghidra's "iVar15 = iVar5" at
//     0x1f6626 is a merge artifact — the live r4 is 3, not the command.
//   * The inner case-4 (cmd 4 = right) head is 0x1f59ab, NOT an up-move.
//   * _T_intro_atarrow is char*-stride: byte record stride 0x14 per tab
//     (assembly: mla rX,#0x14,tab,base; base 0x60b468).
//   * The four color words are ONE record array at 0x42ccd8 (state-3 head:
//     movw r8,#0xccd8 / movt r8,#0x42): rec[flag] = {introsel +0, cdc +4
//     (0x42ccdc), cce0 +8 (0x42cce0), cce4 +0xc (0x42cce4)}, 0x10-byte
//     stride, indexed by the _T_intro_sp flag word.
//   * Landed-callee divergences (decompile is ground truth; re-ported here):
//     - Intro_Up/Down_Movecheck (0x1f4ced/0x1f4de5) are NOT unconditional
//       state sets (the native_ports.h:6508 simplification): they return
//       without touching intro_states when prevScroll == scroll, and
//       otherwise rebuild + reposition the 4-row window (with the r==0/r==3
//       park rows writing float x/y into the move objects) before setting
//       state 4/5. Re-ported byte-exact below as introUpMovecheck /
//       introDownMovecheck.
//     - Free_Attach: the landed dual-mode version is called directly; with
//       an unbound sprite-cell resolver the handle walk safely skips and the
//       +0x8/+0xc one-slot cancel path runs (legacy behavior).
//     - Paint_Color / Coating_Color: callers pass spr + 0x18 (verified);
//       the landed ports write at p+0x18.. => effective sprite+0x30.
//
// GameState folds (already mirrored in game_loop.h): intro_states ->
// s.introStates (void*), tab DAT_006dce48 -> s.introstepNo, selection
// DAT_006dce5c -> s.photono, scroll DAT_006dce4c -> s.introPhoto4c,
// prevScroll DAT_006dce50 -> s.introPhoto50, col DAT_006dce54 ->
// s.introPhoto54. Everything else lives in IntroMenuState below (fold list
// for a later GameState pass: row 0x6dce58, cols/rows/strides/perPage
// 0x6dce34..0x6dce44, moveDir/rowDelta 0x6dce60/64, slideDir/exitReason
// 0x6dce68/6c, jiggle 0x6dce74, intro_ret_x/y 0x6de914/18, static proc_time
// 0x6de910, the attach blocks + tables).

#pragma once

#include <cstdint>
#include <cstdlib>

#include "../gamelogic/libc_rand.h"   // the original's libc rand() stream (one stream with the list opens, the menu photograph ...)
#include "../gamelogic/game_loop.h"      // GameState (include BEFORE native_ports.h)
#include "../gamelogic/native_ports.h"   // Position_Set, Paint_Color, Coating_Color,
                                         // Free_Attach, cancelSpr*, getIsDencon,
                                         // getPlayerData, outTitPut, cancelExplainMsg,
                                         // Entry_IntroMenuSprite, Intro_Tra_*
#include "../render/bg_renderer.h"       // com_cancelBgPic, com_freeBgPic, offBgWord
// menuSe arrives via game_loop.h/native_ports.h (src/sound/sound.h)

namespace dgf {

// ── Intro attach block mirror ────────────────────────────────────────────────
// _commandattach record (original 0x94-byte stride with 4-byte slots; the
// host mirror uses 8-byte pointers at the same offsets for +8/+0xc).
struct IntroAttachBlock {
    // The RAW 0x94-byte mirror (the original's 32-bit handle cells — the
    // exact layout Position_Set(+0xc) / Free_Attach(+0x8,+0xc,+0x10+4i) and
    // the 0x94 per-entry stride consume). Handles resolve to host cells
    // through the dgf::s_attachCell seam (native_ports.h); a 0 handle or an
    // unbound seam resolves to null.
    uint32_t head[2];        // +0x00 (unused by this proc)
    uint32_t attachH;        // +0x08  _sprattach handle (the x/y pair)
    uint32_t moveH;          // +0x0c  _sprmove handle (the position target)
    uint32_t spr[0x20];      // +0x10..0x8f  sub-sprite handles
    uint32_t count;          // +0x90
};
static_assert(sizeof(IntroAttachBlock) == 0x94, "attach block is 0x94 bytes");
static_assert(offsetof(IntroAttachBlock, attachH) == 0x08, "attach block layout");
static_assert(offsetof(IntroAttachBlock, moveH)   == 0x0c, "attach block layout");
static_assert(offsetof(IntroAttachBlock, spr)     == 0x10, "attach block layout");
static_assert(offsetof(IntroAttachBlock, count)   == 0x90, "attach block layout");

namespace introseam {
// Handle -> host cell (the same resolver Free_Attach/Position_Set use).
inline void* cellOf(uint32_t h) {
    if (h == 0 || dgf::s_attachCell == nullptr) return nullptr;
    void** c = dgf::s_attachCell(dgf::kAttachCellSprite, 0, h);
    return c ? *c : nullptr;
}
inline char* moveObj(const IntroAttachBlock& b) {   // the move entry (char*)
    if (b.moveH == 0 || dgf::s_attachCell == nullptr) return nullptr;
    void** c = dgf::s_attachCell(dgf::kAttachCellMove, 0, b.moveH);
    return (c && *c) ? static_cast<char*>(*c) : nullptr;
}
inline const int32_t* attachXY(const IntroAttachBlock& b) {  // the x/y pair
    if (b.attachH == 0 || dgf::s_attachCell == nullptr) return nullptr;
    void** c = dgf::s_attachCell(dgf::kAttachCellAttach, 0, b.attachH);
    return (c && *c) ? static_cast<const int32_t*>(*c) : nullptr;
}
inline void* sprObj(const IntroAttachBlock& b, int j) {
    return cellOf(b.spr[j]);
}
inline void* spr18of(const IntroAttachBlock& b, int j) {
    void* o = cellOf(b.spr[j]);
    return o ? static_cast<char*>(o) + 0x18 : nullptr;
}
}  // namespace introseam

// ── IntroMenuState — everything not already folded into GameState ────────────
struct IntroMenuState {
    static constexpr int kMaxEntries = 44;  // _T_proto_movie is int[44]
    static constexpr int kColorRecs  = 64;  // color records @0x42ccd8, 0x10 stride

    // grid geometry — DAT_006dce34/38/3c/40/44
    int cols    = 0;   // 0x6dce34 grid columns
    int rows    = 0;   // 0x6dce38 row count
    int strideX = 0;   // 0x6dce3c cell stride X
    int strideY = 0;   // 0x6dce40 cell stride Y
    int perPage = 0;   // 0x6dce44 entries per page
    int row     = 0;   // 0x6dce58 row cursor (no GameState mirror yet)

    // move feedback — DAT_006dce60 (2 words)
    int moveDir  = 0;  // 1 = up, 2 = down
    int rowDelta = 0;

    // arrow slide dir + exit reason — DAT_006dce68 (2 words)
    int slideDir   = 0;  // 0/1 — the ±0x50 arrow-object slide
    int exitReason = 0;  // 0x6dce6c: 1 -> photo/movie ring, 2 -> model ring

    int jiggle   = 0;  // 0x6dce74 confirm-jiggle countdown (0x1e frames)
    int retX     = 0;  // 0x6de914 intro_ret_x
    int retY     = 0;  // 0x6de918 intro_ret_y
    int procTime = 0;  // 0x6de910 static proc_intro_menu()::proc_time

    // the arrow's own _commandattach block (0x6de874 intro_arr_attach):
    // +0xc = arrow move object (Position_Set), +0x10/+0x14 = the two
    // sliding arrow objects (+0x64 words, the ±0x50 slide).
    IntroAttachBlock arr{};

    // 0x6dce7c intro_nor_attach — per-entry attach blocks, 0x94-byte stride.
    IntroAttachBlock nor[kMaxEntries]{};

    // 0x6dce78 _T_intro_at — 0x10-byte records: [+0] layout X, [+4] layout Y,
    // [+0xc] sub-sprite count. (kept flat, 4 ints per entry)
    int32_t tAt[kMaxEntries * 4] = {};

    // 0x6de7ec _T_intro_sp — 0x54-byte records; per-sub-sprite flag word at
    // +0x14 + k*0x1c (k = 0..2 stays inside the record). Raw bytes: the
    // occupied-skip reads use the exact byte arithmetic.
    unsigned char tSp[kMaxEntries * 0x54] = {};

    // 0x60b468 _T_intro_atarrow — per-tab 0x14-BYTE records:
    // [+0] nav X, [+4] nav Y, [+8] exit X, [+0xc] exit Y (5 ints per tab).
    int32_t tAtarrow[16] = {};

    // _T_intropage — 8-byte records, [+4] = scroll row of the page.
    int32_t tIntropage[8] = {};

    // 0x6de7f0 _T_proto_movie — per-train photo/movie availability (0 = ok).
    int32_t protoMovie[kMaxEntries] = {};

    // color records @0x42ccd8: rec[flag] = { introsel, cdc, cce0, cce4 }.
    // Index = the _T_intro_sp flag word; the original indexes 0x42ccd8 +
    // flag*0x10 (flag values are small color ids).
    int32_t colorRec[kColorRecs][4] = {};

    // Intro_Keyproc[getIsDencon()] @0x42ce68 — unported fn-ptr table;
    // indexed by dencon (0 = digital, 2/3 = detent, 4 = analog). Unbound
    // entries yield command 0 (no-op).
    int (*keyproc[5])() = {};

    const int32_t* atRec(int entry) const { return tAt + entry * 4; }
    int spFlag(int entry, int k) const {
        int v;
        __builtin_memcpy(&v, tSp + entry * 0x54 + k * 0x1c + 0x14, 4);
        return v;
    }
    const int32_t* colorOf(int flag) const { return colorRec[flag]; }
};

namespace introseam {
inline int32_t& objWord(void* o, intptr_t off) {
    return *reinterpret_cast<int32_t*>(static_cast<char*>(o) + off);
}
inline void* spr18(void* s) { return static_cast<char*>(s) + 0x18; }
}  // namespace introseam

// ── Bindable seams ───────────────────────────────────────────────────────────
// cancelMenuPadPut (0x1efd9c, ps2-sdk pad-queue op) is unported anywhere in
// src/ (the proc_replay_menu.h/proc_photo_menu.h seams are per-header). Bind
// with BindIntroMenuPadCancel in production.
inline void (*s_introMenuPadCancel)() = nullptr;
inline void BindIntroMenuPadCancel(void (*fn)()) { s_introMenuPadCancel = fn; }
inline int (&introMenuPadCancelCalls())[1] { static int c[1] = {0}; return c; }
inline void introCancelMenuPadPut() {
    ++introMenuPadCancelCalls()[0];
    if (s_introMenuPadCancel) s_introMenuPadCancel();
}

// ── Intro_Up_Movecheck (0x1f4ced) — re-ported byte-exact ────────────────────
// The landed native_ports.h stub (unconditional introStates=4) contradicts
// the binary: the real function no-ops when the scroll row did not change,
// and otherwise re-enters the 4-window rows (scroll..scroll+3) into the
// bands (0x90/0xe2/0x134) with the park row (scroll+3) at 0x1fc — the r==0
// row additionally re-enters through Entry_IntroMenuSprite and gets its
// float x/y written into the move object (y = -56.0f bits 0xc2600000) —
// then sets intro_states = 4.
inline void introUpMovecheck(GameState& s, IntroMenuState& st) {
    using introseam::objWord;
    using introseam::spr18;
    if (s.introPhoto50 == s.introPhoto4c) return;
    s.introPhoto50 = s.introPhoto4c;
    const int cols = st.cols;
    int i = cols * s.introPhoto4c;
    const int bound = cols * (s.introPhoto4c + 4);
    for (int k = 0; i < bound; ++i, ++k) {
        IntroAttachBlock& b = st.nor[i];
        switch (k / cols) {
        case 0:
            // HintPreloadData(block+0x134) — cache preload (pld); no
            // architectural effect, omitted.
            (void)Entry_IntroMenuSprite(i, 0);
            if (char* mo = introseam::moveObj(b)) {
                const float fy = static_cast<float>(st.tAt[i * 4 + 1]);
                int32_t bits;
                __builtin_memcpy(&bits, &fy, 4);
                objWord(mo, 4) = static_cast<int32_t>(0xc2600000u);  // -56.0f
                objWord(mo, 0) = bits;                               // (float)tAt.y
            }
            Position_Set(&b, st.tAt[i * 4 + 0], 0x90);
            break;
        case 1: Position_Set(&b, st.tAt[i * 4 + 0], 0xe2);   break;
        case 2: Position_Set(&b, st.tAt[i * 4 + 0], 0x134);  break;
        case 3: Position_Set(&b, st.tAt[i * 4 + 1], 0x1fc);  break;
        }
    }
    s.introStates = reinterpret_cast<void*>(static_cast<intptr_t>(4));
}

// ── Intro_Down_Movecheck (0x1f4de5) — re-ported byte-exact ──────────────────
// Same prevScroll==scroll gate; rebuilds rows (row-3..row): park row (row-3)
// at -0x38 with X = tAt+4, rows row-2/row-1/row at 0x90/0xe2/0x134; the
// row-3 class re-enters via Entry_IntroMenuSprite and writes 508.0f bits
// (0x43fe0000) into move+4. Sets intro_states = 5.
inline void introDownMovecheck(GameState& s, IntroMenuState& st) {
    using introseam::objWord;
    if (s.introPhoto50 == s.introPhoto4c) return;
    s.introPhoto50 = s.introPhoto4c;
    const int cols = st.cols;
    int i = cols * (st.row - 3);
    const int bound = cols * st.row + cols;
    for (int k = 0; i < bound; ++i, ++k) {
        IntroAttachBlock& b = st.nor[i];
        switch (k / cols) {
        case 0: Position_Set(&b, st.tAt[i * 4 + 1], -0x38); break;
        case 1: Position_Set(&b, st.tAt[i * 4 + 0], 0x90);  break;
        case 2: Position_Set(&b, st.tAt[i * 4 + 0], 0xe2);  break;
        case 3:
            // HintPreloadData(block+0x134) — omitted (pld prefetch).
            (void)Entry_IntroMenuSprite(i, 0);
            if (char* mo = introseam::moveObj(b))
                objWord(mo, 4) = static_cast<int32_t>(0x43fe0000u);  // 508.0f
            Position_Set(&b, st.tAt[i * 4 + 0], 0x134);
            break;
        }
    }
    s.introStates = reinterpret_cast<void*>(static_cast<intptr_t>(5));
}

// ── page-jump shared tail (LAB_001f57fc..LAB_001f5e06) ──────────────────────
inline void introPageJumpTail(GameState& s, IntroMenuState& st, int tab, int rowT, int page) {
    const int cols = st.cols;
    st.row = rowT;
    menuSe(1);
    // free the current page's first 0x10 attach blocks (literal bound)
    {
        const int start = cols * s.introPhoto4c;
        for (int k = 0; k < 0x10; ++k) {
            const int i = start + k;
            Free_Attach(&st.nor[i], st.tAt[i * 4 + 3]);
        }
    }
    // scroll = _T_intropage[page*8+4] (byte offset page*8+4)
    s.introPhoto4c = st.tIntropage[page * 2 + 1];
    st.rowDelta = st.row;
    s.photono = cols * st.row;
    s.introPhoto54 = 0;
    s.introPhoto50 = s.introPhoto4c;
    const int base = cols * s.introPhoto4c;
    if (base < base + st.perPage) {
        for (int i = base; i < base + st.perPage; ++i)
            (void)Entry_IntroMenuSprite(i, st.perPage);
        for (int i = base, k = 0; i < base + st.perPage; ++i, ++k) {
            const int r = k / cols;
            const int rowBase = (r == 0) ? 0x90 : (r == 1) ? 0xe2 : 0x134;
            Position_Set(&st.nor[i], st.tAt[i * 4 + 0], rowBase);
        }
    }
    const int32_t* aa = st.tAtarrow + tab * 5;  // 0x14-byte records
    Position_Set(&st.arr,
                 s.introPhoto54 * st.strideX + aa[0],
                 st.strideY * (st.row - s.introPhoto4c) + aa[1]);
    s.introStates = reinterpret_cast<void*>(static_cast<intptr_t>(2));  // LAB_001f5e06
}

// ── procIntroMenu (0x1f5354) — the browser state machine ────────────────────
inline int procIntroMenu(GameState& s, IntroMenuState& st) {
    using introseam::objWord;
    using introseam::spr18;

    const int state = static_cast<int>(reinterpret_cast<intptr_t>(s.introStates));
    if (state == 0) return 0;

    // top: the arrow-object slide (every frame, any state). intro_arr_attach
    // +0x10/+0x14 (arr.spr[0]/spr[1]) get ±0x50 on their +0x64 word, wrapping
    // (both reset to 0) at ±0xfff of the +0x10 object.
    void* arr0 = introseam::sprObj(st.arr, 0);
    void* arr1 = introseam::sprObj(st.arr, 1);
    if (st.slideDir == 0) {
        if (arr0 && arr1) {
            objWord(arr0, 0x64) += 0x50;
            objWord(arr1, 0x64) -= 0x50;
            if (objWord(arr0, 0x64) > 0xfff) {
                objWord(arr0, 0x64) = 0;
                objWord(arr1, 0x64) = 0;
            }
        }
    } else if (st.slideDir == 1 && arr0 && arr1) {
        objWord(arr0, 0x64) -= 0x50;
        objWord(arr1, 0x64) += 0x50;
        if (objWord(arr0, 0x64) < -0xfff) {
            objWord(arr0, 0x64) = 0;
            objWord(arr1, 0x64) = 0;
        }
    }

    // pre-switch captures (iVar2 = scroll, uVar3 = intro_ret_y in the
    // decompile; the case-3/case-4 within-row Position_Set uses the captured
    // scroll — nothing on those paths mutates it first, but the capture is
    // kept for literalness).
    const int scrollAtEntry = s.introPhoto4c;
    const int retYAtEntry = st.retY;
    const int tab = s.introstepNo;
    const int cols = st.cols;
    const int rows = st.rows;
    const int32_t* aa = st.tAtarrow + tab * 5;  // 0x14-byte records

    switch (state) {
    case 1: {  // layout
        Position_Set(&st.arr,
                     s.introPhoto54 * st.strideX + aa[0],
                     st.strideY * (st.row - s.introPhoto4c) + aa[1]);
        const int base = s.introPhoto4c * cols;
        const int end = base + st.perPage;
        for (int i = base, k = 0; i < end; ++i, ++k) {
            const int r = k / cols;
            const int rowBase = (r == 0) ? 0x90 : (r == 1) ? 0xe2 : 0x134;
            Position_Set(&st.nor[i], st.tAt[i * 4 + 0], rowBase);
        }
        s.introStates = reinterpret_cast<void*>(static_cast<intptr_t>(2));  // LAB_001f5e06
        break;
    }
    case 2: {  // fade-in
        const int t = st.procTime;
        if (t < 0x15) {
            st.procTime = t + 1;
            Intro_Tra_Alphacolor((t + 1) * 6, 0);
        } else {
            st.procTime = t + 1;
            Intro_Tra_Posicolor();
            s.introStates = reinterpret_cast<void*>(static_cast<intptr_t>(3));
            st.procTime = 0;
        }
        break;
    }
    case 3: {  // active navigation (keyproc command dispatch)
        const int dencon = getIsDencon();
        const int cmd =
            (dencon >= 0 && dencon <= 4 && st.keyproc[dencon]) ? st.keyproc[dencon]() : 0;
        switch (cmd) {
        case 1: {  // up
            if (st.row < 1) return 0;
            st.row--;
            st.moveDir = 1;
            st.rowDelta--;
            s.photono = s.introPhoto54 + cols * st.row;
            while (st.spFlag(s.photono, 0) == 2) {  // occupied-skip: slide left
                s.introPhoto54--;
                s.photono = cols * st.row + s.introPhoto54;
            }
            int d;
            if (st.row < rows - 3) {
                d = st.row - s.introPhoto4c;
                if (d < 0) {
                    d = 0;
                    s.introPhoto4c = st.row;  // scroll pins, cursor at window top
                }
            } else {
                d = st.row - s.introPhoto4c;
            }
            Position_Set(&st.arr, s.introPhoto54 * st.strideX + aa[0], st.strideY * d + aa[1]);
            introUpMovecheck(s, st);
            Intro_Tra_Posicolor();
            if (static_cast<int>(reinterpret_cast<intptr_t>(s.introStates)) == 4) {
                // blank the incoming (scroll) row's sprites — the state-4
                // transition then fades them back in.
                const int w0 = cols * s.introPhoto4c;
                for (int i = w0, k = 0; i < w0 + cols * 4; ++i, ++k) {
                    if (k / cols == 0 && st.nor[i].count > 0) {
                        for (int j = 0; j < st.nor[i].count; ++j)
                            Paint_Color(introseam::spr18of(st.nor[i], j), 0);
                    }
                }
            }
            menuSe(0);
            break;
        }
        case 2: {  // down
            if (rows - 1 <= st.row) return 0;
            const int newRow = st.row + 1;
            st.moveDir = 2;
            s.photono = s.introPhoto54 + cols * newRow;
            while (st.spFlag(s.photono, 0) == 2) {  // occupied-skip: slide left
                s.introPhoto54--;
                s.photono = cols * newRow + s.introPhoto54;
            }
            int d;
            if (newRow < 3) {
                d = newRow - s.introPhoto4c;
            } else {
                d = newRow - s.introPhoto4c;
                if (d == 3) {
                    s.introPhoto4c = st.row - 1;  // old row - 1 == newRow - 2
                    d = newRow - s.introPhoto4c;
                }
            }
            const int x = st.strideX * s.introPhoto54 + aa[0];
            const int y = st.strideY * d + aa[1];
            st.rowDelta++;
            st.row = newRow;
            Position_Set(&st.arr, x, y);
            introDownMovecheck(s, st);
            Intro_Tra_Posicolor();
            menuSe(0);
            break;
        }
        case 3: {  // left
            if (s.introPhoto54 > 0) {
                s.introPhoto54--;
                s.photono = cols * st.row + s.introPhoto54;
                Position_Set(&st.arr, st.strideX * s.introPhoto54 + aa[0],
                             st.strideY * (st.row - scrollAtEntry) + aa[1]);
                Intro_Tra_Posicolor();
                menuSe(0);
                return 0;
            }
            if (st.row < 1) return 0;
            st.row--;
            s.introPhoto54 = cols - 1;
            const int rowBase = st.row * cols;
            st.rowDelta--;
            s.photono = s.introPhoto54 + rowBase;
            if (st.spFlag(s.photono, 0) == 2) {
                int f;
                int prev = s.photono;
                do {
                    f = st.spFlag(prev - 1, 0);  // flag of sel-1 (the one-ahead read)
                    s.introPhoto54--;
                    s.photono = rowBase + s.introPhoto54;
                    prev = s.photono;
                } while (f == 2);
            }
            int d = st.row - s.introPhoto4c;
            if (st.row < rows - 3 && d == -1) {
                d = 0;
                s.introPhoto4c = st.row;
            }
            Position_Set(&st.arr, st.strideX * s.introPhoto54 + aa[0], st.strideY * d + aa[1]);
            introUpMovecheck(s, st);
            Intro_Tra_Posicolor();
            menuSe(0);
            break;
        }
        case 4: {  // right
            if (s.introPhoto54 < cols - 1) {
                const int newCol = s.introPhoto54 + 1;
                const int sel = st.row * cols + newCol;
                if (st.spFlag(sel, 0) != 2) {
                    s.introPhoto54 = newCol;
                    s.photono = sel;
                    Position_Set(&st.arr, st.strideX * newCol + aa[0],
                                 st.strideY * (st.row - scrollAtEntry) + aa[1]);
                    Intro_Tra_Posicolor();
                    menuSe(0);
                    return 0;
                }
            }
            if (rows - 1 <= st.row) return 0;
            const int newRow = st.row + 1;
            s.introPhoto54 = 0;
            int d = newRow - s.introPhoto4c;
            if (2 < newRow && d == 3) {
                s.introPhoto4c = st.row - 1;
                d = newRow - s.introPhoto4c;
            }
            s.photono = cols * newRow;
            const int x = aa[0];  // col == 0: strideX*0 + atarrow
            const int y = st.strideY * d + aa[1];
            st.rowDelta++;
            st.row = newRow;
            Position_Set(&st.arr, x, y);
            introDownMovecheck(s, st);
            Intro_Tra_Posicolor();
            menuSe(0);
            break;
        }
        case 7:  // cancel
            s.introStates = reinterpret_cast<void*>(static_cast<intptr_t>(6));
            introCancelMenuPadPut();
            menuSe(3);
            break;
        case 8:  // exit to the Model ring (Model tab only)
            if (tab != 1) {
                com_cancelBgPic(0);
                st.exitReason = 2;
                s.introStates = reinterpret_cast<void*>(static_cast<intptr_t>(7));
                introCancelMenuPadPut();
                outTitPut();
                menuSe(2);
            }
            break;
        case 9: {  // confirm / exit to the photo-movie ring
            if (tab == 1) {
                (void)getPlayerData();
                if (st.protoMovie[s.photono] == 0 && st.jiggle == 0) {
                    const int off = s.photono;
                    menuSe(4);
                    IntroAttachBlock& b = st.nor[off];
                    const int32_t* xy = introseam::attachXY(b);
                    if (xy == nullptr) { menuSe(2); break; }
                    st.retX = xy[0];
                    st.retY = xy[1];
                    void* spr = introseam::spr18of(b, 0);
                    if (spr != nullptr) {
                        Coating_Color(spr, 0x80505aa2u, 0);
                        Coating_Color(spr, 0x800f1933u, 1);
                        Coating_Color(spr, 0x80505aa2u, 2);
                        Coating_Color(spr, 0x800f1933u, 3);
                    }
                    s.introStates = reinterpret_cast<void*>(static_cast<intptr_t>(9));
                    st.jiggle = 0x1e;
                } else {
                    com_cancelBgPic(0);
                    st.exitReason = 1;
                    s.introStates = reinterpret_cast<void*>(static_cast<intptr_t>(7));
                    introCancelMenuPadPut();
                    outTitPut();
                    menuSe(2);
                }
            } else {
                com_cancelBgPic(0);
                st.exitReason = 1;
                s.introStates = reinterpret_cast<void*>(static_cast<intptr_t>(7));
                introCancelMenuPadPut();
                outTitPut();
                menuSe(2);
            }
            break;
        }
        case 10: {  // page up (Model tab only)
            if (tab != 0) return 0;
            int rowT, page;
            if (st.row > 5)       { rowT = 5; page = 3; }
            else if (st.row > 3)  { rowT = 3; page = 2; }   // 0x1f6626: r4 keeps 3
            else if (st.row > 1)  { rowT = 1; page = 1; }
            else if (st.row <= 0) return 0;
            else                  { rowT = 0; page = 0; }   // row==1: r4=r5=tab=0
            introPageJumpTail(s, st, tab, rowT, page);
            break;
        }
        case 0xb: {  // page down (Model tab only)
            if (tab != 0) return 0;
            int rowT, page;
            if (st.row < 0)       { rowT = 0; page = 0; }   // 0x1f5940: r4=r5=tab=0
            else if (st.row == 0) { rowT = 1; page = 1; }
            else if (st.row < 3)  { rowT = 3; page = 2; }   // 0x1f6626: r4 keeps 3
            else if (st.row > 4)  return 0;
            else                  { rowT = 5; page = 3; }
            introPageJumpTail(s, st, tab, rowT, page);
            break;
        }
        default:
            break;
        }
        break;
    }
    case 4:
    case 5: {  // scroll transition (up = 4, down = 5)
        const bool isDown = (state == 5);
        const int t = st.procTime;
        if (t < 0x14) {
            // part A — fade OUT the departing row (halved RGB, halved alpha;
            // alpha = min(cce4, (0x14-t)*6))
            {
                const int aRow = isDown ? cols * (st.row - 3) : cols * (s.introPhoto4c + 3);
                const int lim = (0x14 - t) * 6;
                for (int i = aRow, k = 0; k < cols; ++k, ++i) {
                    if (st.tAt[i * 4 + 3] > 0) {
                        IntroAttachBlock& b = st.nor[i];
                        for (int j = 0; j < st.tAt[i * 4 + 3]; ++j) {
                            const int flag = st.spFlag(i, j);
                            const int32_t* cr = st.colorOf(flag);
                            int a = cr[3];
                            if (lim <= a) a = lim;
                            Paint_Color(introseam::spr18of(b, j),
                                        (cr[2] / 2) << 16 | (cr[1] / 2) << 8 |
                                            (cr[0] / 2) | (a / 2) << 24);
                        }
                    }
                }
            }
            // part B — fade IN the incoming row (alpha = min(cce4, 6t))
            {
                const int bRow = isDown ? cols * st.row : cols * s.introPhoto4c;
                const int lim = (t * 2 + t) * 2;  // 6t
                for (int i = bRow, k = 0; k < cols; ++k, ++i) {
                    if (st.tAt[i * 4 + 3] > 0) {
                        IntroAttachBlock& b = st.nor[i];
                        for (int j = 0; j < st.tAt[i * 4 + 3]; ++j) {
                            const int flag = st.spFlag(i, j);
                            const int32_t* cr = st.colorOf(flag);
                            int a = cr[3];
                            if (lim <= a) a = lim;
                            Paint_Color(introseam::spr18of(b, j),
                                        (cr[2] / 2) << 16 | (cr[1] / 2) << 8 |
                                            (cr[0] / 2) | (a / 2) << 24);
                        }
                    }
                }
            }
            // tail — full-color repaint of the selected entry
            // (alpha = min(cce4, 12t)), scanning the window page range
            {
                const int lim = (t * 2 + t) * 4;  // 12t
                const int base = cols * s.introPhoto4c;
                for (int i = base; i < base + st.perPage; ++i) {
                    if (i == s.photono && st.tAt[i * 4 + 3] > 0) {
                        IntroAttachBlock& b = st.nor[i];
                        for (int j = 0; j < st.tAt[i * 4 + 3]; ++j) {
                            const int flag = st.spFlag(i, j);
                            const int32_t* cr = st.colorOf(flag);
                            int a = cr[3];
                            if (lim <= a) a = lim;
                            Paint_Color(introseam::spr18of(b, j),
                                        cr[2] << 16 | cr[1] << 8 | cr[0] | a << 24);
                        }
                    }
                }
            }
            st.procTime = t + 1;
            return 0;
        }
        // past the ramp: free the departed row, back to state 3
        {
            const int fRow = isDown ? cols * (st.row - 3) : cols * (s.introPhoto4c + 3);
            for (int k = 0; k < cols; ++k) {
                const int i = fRow + k;
                Free_Attach(&st.nor[i], st.tAt[i * 4 + 3]);
            }
        }
        s.introStates = reinterpret_cast<void*>(static_cast<intptr_t>(3));
        Intro_Tra_Posicolor();
        st.procTime = 0;
        break;
    }
    case 6: {  // exit fade
        if (st.procTime == 0) {
            Position_Set(&st.arr, aa[2], aa[3]);  // park at the tab's exit slot
            const int base = s.introPhoto4c * cols;
            for (int i = base, k = 0; i < base + st.perPage; ++i, ++k) {
                const int r = k / cols;
                const int rowBase = (r == 0) ? -0x38 : (r == 1) ? 0xe2 : 0x1fc;
                Position_Set(&st.nor[i], st.tAt[i * 4 + 1], rowBase);
            }
            if (st.exitReason != 0) {
                offBgWord();
                cancelExplainMsg();
            }
        }
        const int a = 0x13 - st.procTime;
        st.procTime = st.procTime + 1;
        Intro_Tra_Alphacolor(a * 6, 0);
        if (st.procTime > 0x13) {
            s.introStates = reinterpret_cast<void*>(static_cast<intptr_t>(8));
            st.procTime = 0;
        }
        break;
    }
    case 7: {  // secondary close fade with the selected-entry pulse
        if (st.procTime < 0x28) {
            const int i = s.photono;
            if (st.tAt[i * 4 + 3] > 0) {
                IntroAttachBlock& b = st.nor[i];
                if ((st.procTime & 1) == 0) {
                    for (int j = 0; j < st.tAt[i * 4 + 3]; ++j) {
                        const int32_t* cr = st.colorOf(st.spFlag(i, j));
                        Paint_Color(introseam::spr18of(b, j),
                                    cr[2] << 16 | cr[1] << 8 | cr[0] | cr[3] << 24);
                    }
                } else {
                    for (int j = 0; j < st.tAt[i * 4 + 3]; ++j) {
                        const int32_t* cr = st.colorOf(st.spFlag(i, j));
                        Paint_Color(introseam::spr18of(b, j),
                                    cr[1] << 8 | cr[2] << 16 | cr[0] |
                                        (cr[3] + 0x20) * 0x1000000);
                    }
                }
            }
            st.procTime = st.procTime + 1;
        } else {
            s.introStates = reinterpret_cast<void*>(static_cast<intptr_t>(6));
            Intro_Tra_Posicolor();
            st.procTime = 0;
            com_freeBgPic(0);
        }
        break;
    }
    case 9: {  // confirm jiggle (~30 frames; per-lane NEON nudges)
        IntroAttachBlock& b = st.nor[s.photono];
        int32_t* xy = const_cast<int32_t*>(introseam::attachXY(b));
        if (xy == nullptr) return 0;
        xy[0] = st.retX;
        xy[1] = retYAtEntry;
        // rand()%9 — the original is an inlined NEON vadd.i32 of lane pairs
        // (NO cross-lane carry); case 4 nudges nothing; case 6 is
        // vmov.i8 #0xff => (-1,-1), NOT the decompile's (0xff,0).
        switch (libcrand::stream().next() % 9) {
        case 0: xy[0] += -1; xy[1] += 1;  break;  // 0x1ffffffff
        case 1: xy[1] += 1;               break;
        case 2: xy[0] += 1; xy[1] += 1;   break;  // 0x100000001
        case 3: xy[0] += -1;              break;
        case 5: xy[0] += 1;               break;
        case 6: xy[0] += -1; xy[1] += -1; break;  // vmov.i8 #0xff
        case 7: xy[1] += -1;              break;
        case 8: xy[0] += 1; xy[1] += -1;  break;  // 0xffffffff00000001
        default: break;
        }
        st.jiggle = st.jiggle - 1;
        if (st.jiggle < 1) {
            st.jiggle = 0;
            s.introStates = reinterpret_cast<void*>(static_cast<intptr_t>(3));
            xy[1] = st.retY;
            xy[0] = st.retX;
            void* spr = introseam::spr18of(b, 0);
            if (spr != nullptr) Paint_Color(spr, 0x80808080u);
        }
        break;
    }
    default:
        break;  // state 8: terminal — the wrapper hands off to
                // ModelMenu/PhotoMenu/MovieMenu (outer table: plain return)
    }
    return 0;
}

}  // namespace dgf
