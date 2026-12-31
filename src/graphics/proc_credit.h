// src/graphics/proc_credit.h — procCredit (0x1aaf98), the staff-credits
// odometer screen: an 8-digit numeric odometer tallying the value behind
// *DAT_006ce50c, with a fade-in/fade-out ramp and a trailing per-sprite
// alpha pass over the 10 sprite pointers 0x6ce520..0x6ce544.
//
// Byte-exact from the 371-line decompile + 587-instruction disassembly
// (Ghidra `dgf`, verified against the raw bytes this session). creditput
// states: 0 = off, 2 = fade-in (alpha +8/frame, cap 0x80; the shade claim
// happens on the fadeFrame==1 frame), 3 = main tally (alpha keeps ramping
// +8 to 0x80; odometer catch-up + digit peel + staggered slide-in),
// 4 = fade-out (alpha -8/frame floored at 0; then creditput = 3 — the
// original's odd 4->3 return).
//
// Decompiled ground truth (disassembly cross-checked):
//   * State-3 clamp: `if (target >= 0x5f5e0ff /*99999999*/) target = ...`,
//     then `target &= ~(target >> 31)` (negative -> 0).
//   * Catch-up (|displayed-target| > 999): step = (gap/10^k)*10^k where
//     10^k is the largest power-of-ten <= gap (1e7/1e6/1e5/1e4/1e3 chain),
//     added (diff <= 0) or subtracted (diff > 0) per frame; gap <= 999
//     settles displayed = target directly.
//   * Digit peel: slot0 always visible (+0x20 = 0x10); slot i (1..7)
//     visible iff floor(v/10^i) != 0, glyph +0x28 = (v_i % 10) * 0x10;
//     hidden slots get +0x20/+0x5c/+0x60 = 0 and NO +0x28 write (the old
//     glyph sticks). All offsets zeroed by the peel.
//   * Stagger block: the running base is st.stagger + 8 (after a peel the
//     compiler folds the reset into the constant 8 at 0x1ab23c). Slot 0
//     writes t = min(base, 0x10) UNCONDITIONALLY — but only when
//     base >= 0 (the bmi at 0x1ab354 skips slot 0 when base < 0); slots
//     1..7 write t = base - i only when t >= 0, clamped to 0x10.
//     +0x5c = t << 8, +0x60 = (0x14 - t) * 0x400. stagger++ at the end
//     (settle path writes 0 then +1 -> 1). stagger > 0x1a freezes the
//     block (alpha pass only, no increment).
//   * Trailing alpha pass: FIXED 10 iterations (`cmp r2,#0xa; bne`), not a
//     null-terminated walk (the brief was wrong here; the literal at
//     0x1ab144 holds 0x006ce51c so the entries ARE the globals
//     0x6ce520..0x6ce544: main manage, second manage, the 8 digit slots).
//     Null entries are skipped. Per entry: even color words +0x40/+0x48/
//     +0x30/+0x38 = (w & 0x00ffffff) | A<<24; ODD words +0x44/+0x4c/+0x34/
//     +0x3c = 0 (the q8 mask from `vmov.i64 q8,#0xffffff` at 0x1aafc4 —
//     bytes c0 ef 77 0e = NOT(0xff rep << 24) = 0x0000000000ffffff per
//     64-bit half, i.e. lanes [0x00ffffff, 0, 0x00ffffff, 0]; the brief's
//     "odd words preserved" was wrong). Entry r2==2 (the second manage,
//     0x6ce524) uses A = alpha*3/4 (signed round-toward-zero, the
//     `a3 < 0 ? a3+3` correction), everyone else A = alpha. Then, if
//     DAT_006ce51c != 0, shadeAlpha(DAT_006ce51c, alpha, 1).
//
// The fade slot is +0x64 (100) of the two _spmanage objects; the color
// words +0x30..+0x4c are the sprite vertex colours consumed by the
// procSprMove/procSprAttach/procSprShade chain in MenuTask.
//
// Seams: entrySprShade (0x20dd15, stub returns 0), shadeAlpha (0x20e365,
// landed: writes 0xffffffff to shade+0x4c) and shadeEqualParent (0x20e481,
// [REVISIT] (reviewed 2026-09-12) stub) live in gamelogic/native_ports.h — bound here via the
// riltrain.h function-pointer pattern so this header stays independent of
// the include order. An unbound seam is skipped (the original always
// calls; the bindings are the port's wiring).

#pragma once

#include <cstdint>
#include <vector>

namespace dgf {

// ── procCredit state block (0x6ce4f8..0x6ce548) ─────────────────────────────
// Every field is pinned to its source global. creditput itself lives in
// GameState (0x1ab62d outCredit); these fold in later.
struct CreditState {
    int   alpha = 0;             // 0x6ce4fc master alpha 0..0x80 (+-8/frame)
    int   fadeFrame = 0;         // 0x6ce500 fade frame counter (states 2/4 -> 0x10)
    int   stagger = 0;           // 0x6ce504 digit slide-in counter (>0x1a freezes)
    int*  targetPtr = nullptr;   // 0x6ce50c pointer to the live target value
    int   displayed = 0;         // 0x6ce510 currently displayed odometer value
    void* shadow = nullptr;      // 0x6ce51c _sprshade* (entrySprShade claim, frame 1)
    void* mainManage = nullptr;  // 0x6ce520 first _spmanage (+0x64 fade slot)
    void* secondManage = nullptr;// 0x6ce524 second _spmanage (alpha*3/4 entry)
    void* digit[8] = {};         // 0x6ce528..0x6ce544 — one sprite per decimal place
};

// Shared by the menu task and sprite owner; one live menu per session.
inline CreditState& menuCreditState() { static CreditState st; return st; }

// The entrySprShade claim log (the original claims the shade exactly once,
// on the fadeFrame == 1 frame of state 2, with tag 5).
struct CreditShadeCall {
    void* manage;   // the _spmanage passed (DAT_006ce520)
    int   tag;      // the tag argument (5)
};
inline std::vector<CreditShadeCall>& creditShadeLog() {
    static std::vector<CreditShadeCall> v;
    return v;
}
inline void clearCreditLog() { creditShadeLog().clear(); }

// Seams (the riltrain.h bindable-function-pointer pattern).
// (2026-10-14) LP64: the shade = the sprite address; `unsigned` truncated it.
using EntrySprShadeFn = uintptr_t (*)(void*, int);
inline EntrySprShadeFn s_entrySprShade = nullptr;
inline void BindEntrySprShade(EntrySprShadeFn f) { s_entrySprShade = f; }

using ShadeAlphaFn = void (*)(void*, int, int);
inline ShadeAlphaFn s_shadeAlpha = nullptr;
inline void BindShadeAlpha(ShadeAlphaFn f) { s_shadeAlpha = f; }

using ShadeEqualParentFn = void (*)(void*);
inline ShadeEqualParentFn s_shadeEqualParent = nullptr;
inline void BindShadeEqualParent(ShadeEqualParentFn f) { s_shadeEqualParent = f; }

namespace credit_detail {

// Digit-slot field writers (+0x20 visibility, +0x28 glyph frame, +0x5c/+0x60
// staggered slide offsets). void* because the slots are raw sprite records.
inline void vis(void* p, int v)   { *reinterpret_cast<int*>(static_cast<char*>(p) + 0x20) = v; }
inline void glyph(void* p, int v) { *reinterpret_cast<int*>(static_cast<char*>(p) + 0x28) = v; }
inline void offX(void* p, int v)  { *reinterpret_cast<int*>(static_cast<char*>(p) + 0x5c) = v; }
inline void offY(void* p, int v)  { *reinterpret_cast<int*>(static_cast<char*>(p) + 0x60) = v; }

// The digit peel (LAB_001ab178): formats `v` (== the displayed value) into
// the 8 slots, units first, leading zeros suppressed.
inline void peel(CreditState& st, int v) {
    void* s0 = st.digit[0];
    vis(s0, 0x10);                 // slot 0 always visible
    offY(s0, 0);
    offX(s0, 0);
    glyph(s0, (v % 10) * 0x10);
    v /= 10;
    for (int i = 1; i < 8; ++i) {
        void* p = st.digit[i];
        if (v == 0) {              // (v % 10 == 0) && (v == 0) — hide slot i..7
            vis(p, 0);             // NOTE: +0x28 NOT written; old glyph sticks
            offY(p, 0);
            offX(p, 0);
        } else {
            offY(p, 0);
            offX(p, 0);
            glyph(p, (v % 10) * 0x10);
            vis(p, 0x10);
        }
        v /= 10;
    }
}

// The staggered slide-in block (LAB_001ab246). `base` is the running
// stagger value (st.stagger + 8; 8 straight after a peel). Slot 0 writes
// unconditionally once base >= 0; slots 1..7 only when base - i >= 0.
inline void staggerBlock(CreditState& st, int base) {
    if (base >= 0) {               // the bmi at 0x1ab354 skips slot 0 when < 0
        int t = base < 0x11 ? base : 0x10;   // min(base, 0x10)
        offX(st.digit[0], t << 8);
        offY(st.digit[0], (0x14 - t) * 0x400);
    }
    for (int i = 1; i < 8; ++i) {
        int t = base - i;
        if (t < 0) continue;                 // bmi skip
        if (t >= 0x10) t = 0x10;             // it ge -> 0x10
        offX(st.digit[i], t << 8);
        offY(st.digit[i], (0x14 - t) * 0x400);
    }
}

}  // namespace credit_detail

// ── procCredit (0x1aaf98) ────────────────────────────────────────────────────
inline void procCredit(GameState& s, CreditState& st) {
    if (s.creditput == 0) return;
    if (s.creditput != 3) {
        if (s.creditput == 4) {
            // Fade-out: alpha -8/frame floored 0; slide = fadeFrame * 0x300.
            st.alpha -= 8;
            if (st.alpha < 0) st.alpha = 0;
            const int nf = st.fadeFrame + 1;
            const int slide = st.fadeFrame * 0x300;
            st.fadeFrame = nf;
            *reinterpret_cast<int*>(static_cast<char*>(st.mainManage) + 0x64) = slide;
            *reinterpret_cast<int*>(static_cast<char*>(st.secondManage) + 0x64) = slide;
            if (0x10 < nf) s.creditput = 3;   // the original's odd 4 -> 3 return
        } else if (s.creditput == 2) {
            // Fade-in: alpha +8/frame capped 0x80; shade claim on frame 1;
            // slide = (0x10 - fadeFrame) * 0x80.
            st.alpha += 8;
            if (0x80 < st.alpha) st.alpha = 0x80;
            if (st.fadeFrame == 1) {
                if (s_entrySprShade) {
                    st.shadow = reinterpret_cast<void*>(s_entrySprShade(st.mainManage, 5));
                    creditShadeLog().push_back({st.mainManage, 5});
                }
                if (s_shadeAlpha) s_shadeAlpha(st.shadow, 0, 0);
                // The original always calls shadeEqualParent with the claimed
                // shade (entrySprShade never returns null there); the port
                // stub does, so skip the null pointer like the shadeAlpha tail.
                if (st.shadow && s_shadeEqualParent) s_shadeEqualParent(st.shadow);
            }
            const int nf = st.fadeFrame + 1;
            const int slide = (0x10 - st.fadeFrame) * 0x80;
            st.fadeFrame = nf;
            *reinterpret_cast<int*>(static_cast<char*>(st.mainManage) + 0x64) = slide;
            *reinterpret_cast<int*>(static_cast<char*>(st.secondManage) + 0x64) = slide;
            if (0x10 < nf) s.creditput = 3;
        }
    } else {
        // State 3: the main tally. Alpha keeps ramping +8 to 0x80.
        st.alpha += 8;
        if (0x80 < st.alpha) st.alpha = 0x80;
        int target = *st.targetPtr;
        if (target >= 0x5f5e0ff) target = 0x5f5e0ff;   // 99999999 cap (cmp ge)
        target &= ~(target >> 31);                     // bic asr #31: negative -> 0
        if (st.displayed == target) {
            if (st.stagger > 0x1a) {
                // frozen: alpha pass only, stagger untouched
            } else if (st.stagger != 0) {
                credit_detail::staggerBlock(st, st.stagger + 8);
                st.stagger = st.stagger + 1;
            } else {
                credit_detail::peel(st, st.displayed);
                credit_detail::staggerBlock(st, 8);    // base 8 == 0 + 8
                st.stagger = 1;                        // 0 written, then +1
            }
        } else {
            const int diff = st.displayed - target;
            const int gap = diff < 0 ? -diff : diff;
            int nv = target;
            if (999 < gap) {
                if (diff <= 0) {   // upward catch-up (target above displayed)
                    if (gap < 10000000) {
                        if (gap < 1000000) {
                            if (gap < 100000) {
                                if (gap < 10000) nv = (gap / 1000) * 1000 + st.displayed;
                                else              nv = (gap / 10000) * 10000 + st.displayed;
                            } else                nv = (gap / 100000) * 100000 + st.displayed;
                        } else                    nv = (gap / 1000000) * 1000000 + st.displayed;
                    } else                        nv = (gap / 10000000) * 10000000 + st.displayed;
                } else {           // downward catch-up (target below displayed)
                    if (gap < 10000000) {
                        if (gap < 1000000) {
                            if (gap < 100000) {
                                if (gap < 10000) nv = (gap / 1000) * -1000 + st.displayed;
                                else              nv = (gap / 10000) * -10000 + st.displayed;
                            } else                nv = (gap / 100000) * -100000 + st.displayed;
                        } else                    nv = (gap / 1000000) * -1000000 + st.displayed;
                    } else                        nv = (gap / 10000000) * -10000000 + st.displayed;
                }
            }
            st.displayed = nv;
            credit_detail::peel(st, st.displayed);
            credit_detail::staggerBlock(st, 8);
            st.stagger = 1;
        }
    }

    // ── trailing alpha pass (LAB_001aafba): runs in every active state ──────
    {
        const int a = st.alpha;
        int a3 = a * 3;
        if (a3 < 0) a3 += 3;                     // signed round-toward-zero /4
        const uint32_t spec = static_cast<uint32_t>(a3 >> 2) << 24;
        const uint32_t nrm  = static_cast<uint32_t>(a) << 24;
        // The list is the global pointer block 0x6ce520..0x6ce544 (the literal
        // at 0x1ab144 holds 0x006ce51c; entries are read at +4 steps). Fixed
        // 10 iterations; null entries skipped.
        void* list[10] = { st.mainManage, st.secondManage,
                           st.digit[0], st.digit[1], st.digit[2], st.digit[3],
                           st.digit[4], st.digit[5], st.digit[6], st.digit[7] };
        for (int i = 0; i < 10; ++i) {
            char* p = static_cast<char*>(list[i]);
            if (p == nullptr) continue;
            const uint32_t A = (i == 1) ? spec : nrm;   // r2==2 -> 0x6ce524
            uint32_t w;
            w = *reinterpret_cast<uint32_t*>(p + 0x40);
            *reinterpret_cast<uint32_t*>(p + 0x40) = (w & 0x00FFFFFFu) | A;
            *reinterpret_cast<uint32_t*>(p + 0x44) = 0;
            w = *reinterpret_cast<uint32_t*>(p + 0x48);
            *reinterpret_cast<uint32_t*>(p + 0x48) = (w & 0x00FFFFFFu) | A;
            *reinterpret_cast<uint32_t*>(p + 0x4c) = 0;
            w = *reinterpret_cast<uint32_t*>(p + 0x30);
            *reinterpret_cast<uint32_t*>(p + 0x30) = (w & 0x00FFFFFFu) | A;
            *reinterpret_cast<uint32_t*>(p + 0x34) = 0;
            w = *reinterpret_cast<uint32_t*>(p + 0x38);
            *reinterpret_cast<uint32_t*>(p + 0x38) = (w & 0x00FFFFFFu) | A;
            *reinterpret_cast<uint32_t*>(p + 0x3c) = 0;
        }
        if (st.shadow && s_shadeAlpha) s_shadeAlpha(st.shadow, st.alpha, 1);
    }
}

}  // namespace dgf
