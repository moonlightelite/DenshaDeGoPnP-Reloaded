// src/graphics/lect_basewindow.h - the byte-exact port of _lect_basewindow
// (0x1c9cf4, 1340 bytes), the lecture textbox background-sprite animator.
//
// Source of truth: Ghidra program `dgf` - _lect_basewindow @ 0x1c9cf4
// (decompile read 2026-10-14, the chibi round; the static data read via
// read-memory). The ORIG is the slot-0 draw callback the lecture word-menu
// engine drives: procLecture state 1 arms it through entryWM_drawF
// (slot0 = this, slot3 = the record's word_menu_cb widget), the engine then
// calls slot0(addr,0,2) once (the open) and slot0(addr,0,0) per frame.
//
// The ORIG reads through the wordmenu-arena copies: param_1 is the engine's
// addr token (instance base + 0x85dc), so param_1+0x7c/+0x80 are the
// defmenu[0x7c]/[0x80] words - what entryWM_XYZ wrote (the word x/y) - and
// param_1+0xb8 is the defmenu[0xb8] word - the record pointer
// entryWM_linkWkSet stored. The port reads the same values from the
// GameState mirrors (wmXYZ) and the current lecture record (kLectDat);
// equivalence documented at the read sites.
//
// The per-slot animation state (the ORIG: token + slot*0xc + 0x1c/0x20/0x24,
// i.e. wordmenu+0x85f8..) lives in g_lectBaseSlots here - the ORIG's private
// state, value semantics identical.
//
// The NEON byte-repack pseudo (VectorShiftRight/VectorShiftLeft over a
// CONCAT44 pair) resolves to the established phase-byte-into-alpha law used
// by every _lect_dispNN body and __attension's port: the 4 color words
// become (phase << 24) | rgb_const.
//
// Static data (read from the ORIG, 2026-10-14):
//   rsp    @ 0x5bbb78  - the RegSprite template (44 bytes) rewritten per draw
//   te_data@ 0x5bbba4  - 20 (x,y) offset pairs + the -1 sentinel; indexed
//                        (style + k) * 8 bytes, k = 0xb (bubble left of
//                        x300) or 0
//   tints  @ 0x1c9f88/90/98 - {0x80606060,0} {0x804c4c4c,0} {0x80565656,0}
//   textures: gamespman 0x13b (the reveal accent), the lect package
//   abs(style)+8 (the bubble; style==1 -> gamespman 0x13d), gamespman
//   0x13c (the corner accent).
#pragma once

#include <cstdint>
#include <cstdio>
#include <cstring>

#include "gamelogic/native_ports.h"  // getTxmDatHead/entrySprite1Ledger/entryFastSprite1
#include "gamelogic/lect_dat.h"      // kLectDat/kLectRecCount
#include "put_wordmenu_msg.h"        // wmsg::host/arenaExt (the engine Host)
#include "free_kanjiman.h"           // impl_freeKanjiman (cancelKanji 0x1e209c)
#include "entry_kanji.h"             // impl_entryKanji (0x1e1f44) + the pipeline binder

namespace dgf {
namespace gfx {

// ── The static data (read from the ORIG binary, 2026-10-14) ────────────────

// te_data @ 0x5bbba4: 20 (x,y) pairs + the -1 end. Index (style+k)*2.
constexpr int32_t kLectTeData[41] = {
    0,    0x0d, 0x13, 0x19, 0x0d, 0x1a, 0x11, 0x11, 0x17, 0x19,
    0x11, 0x13, 0x11, 0x26, 0x0b, 0x14, 0x2c, 0x0d, 0x14, 0x2c,
    0x13, 0x14, 0x2e, 0x05, 0x19, 0x30, 0x0d, 0x14, 0x32, 0x13,
    0x14, 0x33, 0x13, 0x10, 0x38, 0x0c, 0x14, 0x38, 0x0d, 0x14, -1};

// The rsp template (the ORIG rewrites +0x04/+0x08/+0x0c/+0x10/+0x14/+0x20
// per draw; the rest persists).
inline RegSprite lectBaseRspTemplate() {
    RegSprite r{};
    r.flags     = 0x8000;
    r.field04   = 0x20;
    r.field08   = 0;
    r.field0c   = 0;
    r.field10   = static_cast<int32_t>(0x80808080u);
    r.field14   = 0;
    r.cropWidth = 0;    // the ORIG's -1 -> the w/2 auto-derivation (0x1b1724);
    r.cropHeight = 0;   // the ORIG's draw renders the FULL texture bounds, so
                        // the impl's batch (which reads the record crop as the
                        // quad size) gets 0 here and falls through to the
                        // record's width/height = the same full-size visual.
    r.field20   = 0x1000;   // the ORIG template @0x5bbb78: scale x 1.0
    r.field24   = 0x1000;   // scale y 1.0
    r.field28   = 0;
    return r;
}

// The per-slot animation state (the ORIG: token + slot*0xc + 0x1c/0x20/0x24).
struct LectBaseSlot {
    int32_t state = 0;  // +0x1c
    int32_t cnt   = 0;  // +0x20
    int32_t f24   = 0;  // +0x24 (the engine's close gate word)
};
// TWO token blocks: the put engine's instance 0 calls the slots with the
// 0x706748 token (wordmenu+0x85dc) and instance 1 with the 0x6fe16c token
// (W) — the ORIG's state words live at token+slot*0xc+0x1c, so the two
// instances animate independent blocks (instance 0's close state machine
// must not see instance 1's armed bubble, else its mode-0 poll never
// reports "idle" and the close stalls).
inline LectBaseSlot g_lectBaseSlots[2][8] = {};

// The animator's transient records of the CURRENT sim tick. The impl's
// sim/render decoupling runs several sim ticks per rendered frame while the
// sprite drain + __cancelentry1 run once per rendered frame; the ORIG
// cancels its transient records every frame, so without a per-tick cancel
// the accumulated ticks' records drain together (the ghost character draws
// at the previous ticks' positions). The animator cancels its own previous
// tick's records at the head of each mode-0 call.
inline void* g_lectBWRecords[8] = {};
inline int g_lectBWRecordCount = 0;
inline void lectBWCancel() {
    namespace sd = dgf::gfx::spritedrain;
    for (int i = 0; i < g_lectBWRecordCount; ++i) {
        if (void* rec = g_lectBWRecords[i]) sd::recStore(rec, 0x04, 0);
        g_lectBWRecords[i] = nullptr;
    }
    g_lectBWRecordCount = 0;
}
inline void lectBWTrack(void* rec) {
    if (rec == nullptr) return;
    if (g_lectBWRecordCount < 8) g_lectBWRecords[g_lectBWRecordCount++] = rec;
}

// The phase-byte pack: both tint words = (phase << 24) | rgb. The low word
// carries the rgb constant, the high word the bare phase (the ORIG writes
// the pair across rec+0x30..0x4c).
inline void lectTintPack(uint32_t phase, uint32_t rgbLow, uint32_t& lo,
                         uint32_t& hi) {
    lo = (phase << 24) | rgbLow;
    hi = phase << 24;
}

// The little-endian word write into a sprite-pool record (the rec tint
// words at +0x30..+0x4c; the same accessor shape as the wmsg/port ones).
inline void lectRecWr32(void* rec, uint32_t off, uint32_t v) {
    std::memcpy(static_cast<char*>(rec) + off, &v, 4);
}

// ── The port ────────────────────────────────────────────────────────────────
// impl_lect_basewindow(token, slotIdx, mode) - the ORIG's (token, slot, mode)
// with the token resolved to the mirrors; the token selects the slot-state
// block (0x706748 = the put engine's instance 0, 0x6fe16c = instance 1/W).
inline int32_t impl_lect_basewindow(uint32_t token, int slotIdx, int mode) {
    auto* s = nativeGameSession();
    if (!s) return 0;
    // The per-tick record lifetime (see the note at g_lectBWRecords): the
    // previous tick's draws cancel before this tick's (the mode-0 animator
    // path only; the mode!=0 arms carry no records).
    if (mode == 0) lectBWCancel();
    if (slotIdx < 0 || slotIdx >= 8) return 0;
    const int block = (token == 0x6fe16cu) ? 1 : 0;
    LectBaseSlot& slot = g_lectBaseSlots[block][slotIdx];

    // mode != 0: the state-arm path (0x1c9d06).
    if (mode != 0) {
        if (mode != 1) {
            slot.state = mode;   // *(token + slot*0xc + 0x1c) = mode
            slot.cnt = 0;
            slot.f24 = 1;        // *(token + slot*0xc + 0x24) = 1
            return 0;
        }
        // mode == 1: the reset (LAB_001c9d98).
        slot.state = 0;
        slot.cnt = 0;
        return 0;
    }

    // mode == 0: the per-frame animator.
    if (slot.state == 0) return 1;

    // The record (the defmenu[0xb8] = the entryWM_linkWkSet's pointer). The
    // ORIG reads DAT_006d42e0 (the engine's current record); the port keys it
    // by lecture ID — the native engine's lectman while its lecture is active
    // (the conductor door-close chain), else the clean-room state's id.
    const int lectId = (s->lectState != 0) ? s->lectman : s->lecture.lectureId;
    if (lectId < 0 || lectId >= kLectRecCount) return 1;
    const int32_t* rec = &kLectDat[lectId * 20];
    const int32_t style = rec[10];          // +0x28 window_style
    const int32_t boxW = rec[8];            // +0x20
    const int32_t boxH = rec[9];            // +0x24
    const int32_t wordX = s->wmXYZ[0];      // the defmenu[0x7c]
    const int32_t wordY = s->wmXYZ[1];      // the defmenu[0x80]

    // The bubble texture (0x1c9d3a): style==1 -> gamespman 0x13d, else the
    // lect package abs(style)+8.
    const int32_t bubbleId =
        (style == 1) ? 0x13d : ((style < 0 ? -style : style) + 8);
    void* bubblePkg = (style == 1) ? s->gameSpMan : s->lecTxmDat;
    void* bubTex = getTxmDatHead(bubblePkg, bubbleId);
    void* accTex = getTxmDatHead(s->gameSpMan, 0x13b);   // the entry fetch
    if (!bubTex || !accTex) return 1;

    // The texture dims: the ORIG reads the TXM_HEAD width0/height0 shorts at
    // +2/+4 (both the gamespman blobs and the lect package's synthesised
    // heads carry them; reading the LectPage struct fields would grab CLUT
    // bytes — the garbage-position defect).
    const auto pageDims = [](const void* tex, int& w, int& h) {
        const auto* u = static_cast<const uint16_t*>(tex);
        w = static_cast<int16_t>(u[1]);
        h = static_cast<int16_t>(u[2]);
    };
    int accW = 0, accH = 0, bubW = 0, bubH = 0;
    pageDims(accTex, accW, accH);
    pageDims(bubTex, bubW, bubH);

    RegSprite rsp = lectBaseRspTemplate();

    // The impl's sprite batch places the quad at [pos, pos + size]; the
    // ORIG's ALSpriteDrawGLES::Draw centers the quad on pos (the corner =
    // the position minus the texture center). Shift the position by half
    // the drawn texture so the impl's law lands the same quad.
    const auto centreToCorner = [](const void* tex, RegSprite& r) {
        if (tex == nullptr) return;
        const auto* u = static_cast<const uint16_t*>(tex);
        r.field08 -= static_cast<int16_t>(u[1]) / 2;
        r.field0c -= static_cast<int16_t>(u[2]) / 2;
    };

    switch (slot.state) {
    case 2: {  // the 11-frame reveal (0x1c9da0)
        const int32_t cnt = slot.cnt;
        // Draw 1: the 0x13b accent rising.
        rsp.field04 = 0x20;
        rsp.field08 = wordX + accW / 2;
        rsp.field0c = wordY + accH / 2 + 0x14 + cnt * -2;
        centreToCorner(accTex, rsp);
        void* rec1 = entrySprite1Ledger(nullptr, accTex, &rsp);
        lectBWTrack(rec1);
        const int32_t iVar7 = (cnt << 7) / 10;
        uint32_t phase = static_cast<uint32_t>(
            (static_cast<uint32_t>(iVar7 * 0x60) & ~static_cast<uint32_t>(
                 static_cast<int32_t>(iVar7 * 0x60) >> 31)) >> 7);
        if (((static_cast<uint32_t>(iVar7 * 3) >> 24) & 7) >> 2 != 0) {
            phase = static_cast<uint32_t>(iVar7 * 0x60 + 0x7f) >> 7;
        }
        // Draw 2: the bubble (the scale flips for the left-side bubbles).
        uint32_t scaleOther = 0xfffff000u;
        rsp.field04 = 0x22;
        const int32_t iVar16 = boxW + wordX + bubW / 2;
        const int32_t iVar8 = iVar16 + 0x14 + cnt * -2;
        rsp.field20 = (iVar8 < 300) ? static_cast<int32_t>(0xfffff000u)
                                    : 0x1000;
        if (iVar8 < 300) scaleOther = 0x1000;
        rsp.field08 = iVar8;
        rsp.field0c = boxH + wordY + bubH / 2;
        {
            uint32_t lo, hi;
            lectTintPack(phase, 0x606060u, lo, hi);
            if (rec1) {
                lectRecWr32(rec1, 0x30, lo); lectRecWr32(rec1, 0x34, hi);
                lectRecWr32(rec1, 0x38, (phase << 24) | 0x565656u); lectRecWr32(rec1, 0x3c, hi);
                lectRecWr32(rec1, 0x40, (phase << 24) | 0x565656u); lectRecWr32(rec1, 0x44, hi);
                lectRecWr32(rec1, 0x48, (phase << 24) | 0x4c4c4cu); lectRecWr32(rec1, 0x4c, hi);
            }
        }
        const int32_t k = (iVar8 < 300) ? 0xb : 0;
        if (style < 0) rsp.field20 = static_cast<int32_t>(scaleOther);
        centreToCorner(bubTex, rsp);
        void* rec2 = entrySprite1Ledger(nullptr, bubTex, &rsp);
        lectBWTrack(rec2);
        // Draw 3: the 0x13c corner accent at the te_data attachment point.
        const int32_t teOff = (style + k) * 2;   // the word index
        rsp.field04 = 0x21;
        rsp.field0c = boxH + wordY + kLectTeData[teOff + 1];
        rsp.field08 = wordX + boxW + kLectTeData[teOff] + 0x14 + cnt * -2;
        {
            uint32_t lo, hi;
            lectTintPack(static_cast<uint32_t>(iVar7), 0x606060u, lo, hi);
            if (rec2) {
                for (int w = 0; w < 4; ++w) {
                    lectRecWr32(rec2, 0x30 + w * 8, lo);
                    lectRecWr32(rec2, 0x34 + w * 8, hi);
                }
            }
        }
        void* corTex = getTxmDatHead(s->gameSpMan, 0x13c);
        centreToCorner(corTex, rsp);
        void* rec3 = corTex ? entryFastSprite1(nullptr, corTex, &rsp) : nullptr;
        lectBWTrack(rec3);
        if (rec3) {
            uint32_t lo, hi;
            lectTintPack(static_cast<uint32_t>(iVar7), 0x606060u, lo, hi);
            lectRecWr32(rec3, 0x30, lo); lectRecWr32(rec3, 0x34, hi);
            rsp.field04 = 0x24;
            rsp.field08 = iVar16 + 0x18;
            lectRecWr32(rec3, 0x38, lo); lectRecWr32(rec3, 0x3c, hi);
            lectRecWr32(rec3, 0x40, lo); lectRecWr32(rec3, 0x44, hi);
            lectRecWr32(rec3, 0x48, lo); lectRecWr32(rec3, 0x4c, hi);
        }
        // Draw 4: the bubble again (the +0x18 x, the 0x24 tag).
        rsp.field04 = 0x24;
        rsp.field08 = iVar16 + 0x18;
        rsp.field0c = boxH + wordY + bubH / 2;
        centreToCorner(bubTex, rsp);
        void* rec4 = entrySprite1Ledger(nullptr, bubTex, &rsp);
        lectBWTrack(rec4);
        if (rec4) {
            uint32_t lo, hi;
            lectTintPack(static_cast<uint32_t>(iVar7), 0x606060u, lo, hi);
            for (int w = 0; w < 4; ++w) {
                lectRecWr32(rec4, 0x30 + w * 8, lo);
                lectRecWr32(rec4, 0x34 + w * 8, hi);
            }
        }
        slot.cnt = cnt + 1;
        if (10 < cnt + 1) {
            slot.state = 3;
            slot.cnt = 0;
            return 1;
        }
        break;
    }
    case 3:
    case 5: {  // the steady draw / the close-prep (0x1c9e66)
        const int32_t cnt = slot.cnt;
        rsp.field04 = 0x20;
        rsp.field08 = wordX + accW / 2;
        rsp.field0c = wordY + accH / 2;
        centreToCorner(accTex, rsp);
        void* rec1 = entrySprite1Ledger(nullptr, accTex, &rsp);
        lectBWTrack(rec1);
        {
            uint32_t lo, hi;
            lectTintPack(0x80u, 0x606060u, lo, hi);   // the DAT_001c9f88 pair
            if (rec1) {
                lectRecWr32(rec1, 0x30, lo); lectRecWr32(rec1, 0x34, 0);
                lectRecWr32(rec1, 0x38, (0x80u << 24) | 0x565656u); lectRecWr32(rec1, 0x3c, 0);
                lectRecWr32(rec1, 0x40, (0x80u << 24) | 0x565656u); lectRecWr32(rec1, 0x44, 0);
                lectRecWr32(rec1, 0x48, (0x80u << 24) | 0x4c4c4cu); lectRecWr32(rec1, 0x4c, 0);
            }
        }
        const int32_t iVar16 = wordX + 0x60 + boxW;
        const int32_t iVar10 = boxH + wordY + bubH / 2;
        rsp.field04 = 0x22;
        rsp.field20 = (iVar16 < 300) ? static_cast<int32_t>(0xfffff000u)
                                     : 0x1000;
        if (style < 0) rsp.field20 = (iVar16 < 300) ? 0x1000 : static_cast<int32_t>(0xfffff000u);
        rsp.field08 = iVar16;
        rsp.field0c = iVar10;
        // The bubble/character draw is UNCONDITIONAL (pTVar3); only the
        // te_data-attached second bubble of the reveal path keys on the
        // side. The 0x80606060 pack covers all four pairs.
        centreToCorner(bubTex, rsp);
        void* rec2 = entrySprite1Ledger(nullptr, bubTex, &rsp);
        lectBWTrack(rec2);
        if (rec2) {
            for (int w = 0; w < 4; ++w) {
                lectRecWr32(rec2, 0x30 + w * 8, static_cast<int32_t>(0x80606060u));
                lectRecWr32(rec2, 0x34 + w * 8, 0);
            }
        }
        // The te_data corner: the 0x13c accent at the attachment point, the
        // FAST creator (the ORIG's entryFastSprite1).
        const int32_t teOff = (style + (iVar16 < 300 ? 0xb : 0)) * 2;
        rsp.field04 = 0x21;
        rsp.field08 = boxW + wordX + kLectTeData[teOff];
        rsp.field0c = boxH + wordY + kLectTeData[teOff + 1];
        void* corTex = getTxmDatHead(s->gameSpMan, 0x13c);
        centreToCorner(corTex, rsp);
        void* rec4 = corTex ? entryFastSprite1(nullptr, corTex, &rsp) : nullptr;
        lectBWTrack(rec4);
        if (rec4) {
            for (int w = 0; w < 4; ++w) {
                lectRecWr32(rec4, 0x30 + w * 8, static_cast<int32_t>(0x80606060u));
                lectRecWr32(rec4, 0x34 + w * 8, 0);
            }
        }
        // The last bubble pass at x + 0x18, the 0x70000000 tint.
        rsp.field04 = 0x24;
        rsp.field08 = iVar16 + 0x18;
        rsp.field0c = iVar10;
        centreToCorner(bubTex, rsp);
        void* rec5 = entrySprite1Ledger(nullptr, bubTex, &rsp);
        lectBWTrack(rec5);
        if (rec5) {
            for (int w = 0; w < 4; ++w) {
                lectRecWr32(rec5, 0x30 + w * 8, 0x70000000);
                lectRecWr32(rec5, 0x34 + w * 8, 0);
            }
        }
        slot.cnt = cnt + 1;
        if (0x10 < cnt + 1) slot.cnt = 0x10;
        if (cnt + 1 < 0x11) slot.cnt = cnt + 1;
        if (slot.state == 5) {
            slot.state = 3;
            slot.cnt = 0;
            return 0;
        }
        break;
    }
    case 4: {  // the hold (0x1c9f2c)
        const int32_t cnt = slot.cnt;
        slot.cnt = cnt + 1;
        if (10 < cnt + 1) {
            // The self-reset: the mode-1 call.
            slot.state = 0;
            slot.cnt = 0;
            return 1;
        }
        break;
    }
    case 6:  // LAB_001c9d98 via the goto: the zero + return 0
        slot.state = 0;
        slot.cnt = 0;
        return 0;
    default:
        break;
    }
    return 0;
}

}  // namespace gfx
}  // namespace dgf

// ── The Host binding (the lecture word-menu slots) ─────────────────────────
// The ORIG arms the slots through entryWM_drawF → the defmenu template →
// the arena copy; the impl's entryWM_drawF records the same values in the
// GameState::wmDrawF mirror. These adapters dispatch the engine's slot
// calls through that mirror: slot0 = _lect_basewindow (armed iff the
// mirror's word 0 != 0), slot3 = the record's word_menu_cb (the ORIG cb
// address in the mirror's word 3 → the ported _lect_* body below). The
// unmapped cb addresses no-op (the documented gap — the ports exist for
// the bodies decoded/commented so far).
#include <optional>

namespace dgf {
namespace gfx {

// The ORIG draw-cb address → the ported body. The addresses = the Thumb
// entry values the lect records store at +0x30 (the kLectDat rec[12]).
struct LectCbMapEntry {
    uint32_t addr;
    int (*fn)(void*, int, int);
};
inline const LectCbMapEntry kLectCbMap[] = {
    {0x1c78d1, _lect_navi0m},   {0x1c79a5, _lect_navi250m},
    {0x1c7a79, _lect_naviin},   {0x1c7b4d, _lect_stop},
    {0x1c7c21, _lect_limt00_0}, {0x1c7cf5, _lect_limt00_1},
    {0x1c7dc9, _lect_limt00_2}, {0x1c7e9d, _lect_limt01},
    {0x1c7f71, _lect_cond20},   {0x1c7fa5, _lect_cond18},
    {0x1c8095, _lect_cond17},
    {0x1c80c9, _lect_cond13},   {0x1c812d, _lect_cond11},
    {0x1c8165, _lect_cond10},   {0x1c81f9, _lect_cond06},
    {0x1c822d, _lect_cond05},   {0x1c81ad, _lect_cond08},
    {0x1c8261, _lect_cond03},
    {0x1c83d9, _lect_sigl05},   {0x1c8535, _lect_sigl01},
    {0x1c8691, _lect_sigl00},   {0x1c8865, _lect_disp19},
    {0x1c88e5, _lect_disp18},   {0x1c8975, _lect_disp17},
    {0x1c8a89, _lect_disp16},   {0x1c8b89, _lect_disp14},
    {0x1c8c8d, _lect_disp13},   {0x1c8dd1, _lect_disp12},
    {0x1c8f09, _lect_disp11},   {0x1c94c9, _lect_disp07},
    {0x1c95e1, _lect_disp06},   {0x1c96e5, _lect_disp05},
    {0x1c986d, _lect_disp04},   {0x1c99ed, _lect_disp03},
    {0x1c9b7d, _lect_disp02},   {0x1c9c49, _lect_disp01},
};

// The token → the Host-arena pointer (the ORIG's 0x6f5b90 defmenu base =
// the impl arena base; the tokens = the defmenu base + the instance slot
// offsets 0x85dc/0x10bb8).
inline void* lectTokenToArena(uint32_t token) {
    auto& h = wmsg::host();
    const uint32_t off = token - 0x6f5b90u;
    if (off >= wmsg::kArenaSize) return nullptr;
    return h.arena + off;
}

// bindLectWordmenu() — binds the engine Host seams for the lecture word
// menu. Called once at boot (main.cpp, after the GameState exists). The
// slots bind on BOTH hosts (the open path reads wordmenu::host(), the
// per-frame engine reads wmsg::host()), and arenaExt aliases the ORIG's
// [defmenu][wordmenu] contiguous span so the engine reads the memory the
// open path wrote.
inline void bindLectWordmenu() {
    auto& wh = wordmenu::host();
    auto& h = wmsg::host();
    wmsg::arenaExt = wh.defmenu;  // the [defmenu][arena] span base

    // The slot adapters (the identical captureless lambdas for both hosts).
    const auto slot0 = [](uint32_t token, int32_t slot, int32_t mode) -> int32_t {
        auto* s = nativeGameSession();
        if (!s || s->wmDrawF[0] == nullptr) return 0;
        return impl_lect_basewindow(token, slot, mode);
    };
    const auto slot3 = [](uint32_t addr, int32_t slot, int32_t mode) -> int32_t {
        auto* s = nativeGameSession();
        if (!s) return 0;
        const auto cb =
            static_cast<uint32_t>(reinterpret_cast<uintptr_t>(s->wmDrawF[3]));
        if (cb == 0) return 0;
        for (const auto& e : kLectCbMap) {
            if (e.addr == cb) {
                return e.fn(lectTokenToArena(addr), slot, mode);
            }
        }
        return 0;  // the unmapped cb body (the documented gap)
    };
    for (int inst = 0; inst < 2; ++inst) {
        wh.slotCb[inst][0] = slot0;
        h.slotCb[inst][0] = slot0;
        wh.slotCb[inst][3] = slot3;
        h.slotCb[inst][3] = slot3;
    }
    wh.defCb[0] = slot0;
    // The ORIG's wordmenu[0] common callback = the defmenu[0] copy (the
    // basewindow); the ALL-EQUAL reopen path calls it with (W,0,5) — the
    // close-prep state arm.
    wh.commonCb = slot0;
    // The engine seams (the wmsg Host).
    h.getMenuKey = [](int32_t i) -> int32_t { return getMenuKey(i); };
    h.checkZenkaku = [](const char* p) -> int32_t {
        return checkZenkaku(reinterpret_cast<const unsigned char*>(p)) ? 1 : 0;
    };
    h.checkUsableHankaku = [](const char* p) -> int32_t {
        return checkUsableHankaku(
                   const_cast<unsigned char*>(
                       reinterpret_cast<const unsigned char*>(p)))
                   ? 1
                   : 0;
    };
    h.getNumber = [](const char* p, int32_t* out) -> const char* {
        return reinterpret_cast<const char*>(
            _getnumber(reinterpret_cast<unsigned char*>(const_cast<char*>(p)),
                       out));
    };
    h.getNumberN = [](const char* p, int32_t* out, int32_t n) -> const char* {
        // The impl's _getnumberN (0x1e25f5) is void and does not advance
        // the cursor (the incomplete port); the engine's contract returns
        // the post-scan cursor. Return the input unchanged — the escape
        // cursor advances stay the documented gap until the port is
        // completed (the lecture text is plain; the escapes are rare).
        _getnumberN(reinterpret_cast<unsigned char*>(const_cast<char*>(p)),
                    out, n);
        return p;
    };
    h.drawFPartsInit = [](void* token) {
        impl_drawF_partsinit(
            static_cast<uint32_t>(reinterpret_cast<uintptr_t>(token)));
    };
    // The close tail's glyph-record sweep (the persistent-record cleanup —
    // entry_kanji.h releaseAllGlyphRecords).
    wh.releaseGlyphRecords = []() {
        entry_kanji_detail::releaseAllGlyphRecords();
    };
    // The glyph engine (2026-11-03, the kanji glyph round): the word-menu
    // text entryKanji (0x1e1f44), the per-slot release cancelKanji
    // (0x1e209c = impl_freeKanjiman over the kanjiSys mirror) and the
    // "~c R, G, B " colour escape parse (_setcolor 0x1e2645).
    h.entryKanji = [](void* hwin, const char* cur, int32_t x, int32_t y,
                      int32_t mode) -> void* {
        return entry_kanji_detail::impl_entryKanji(hwin, cur, x, y, mode);
    };
    h.cancelKanji = [](void* p) {
        if (p != nullptr) {
            const void* slot = *static_cast<void* const*>(p);
            entry_kanji_detail::releaseGlyphSprite(slot);
        }
        impl_freeKanjiman(p);
    };
    h.setColor = [](const char* p, int32_t* out) -> const char* {
        return reinterpret_cast<const char*>(_setcolor(
            reinterpret_cast<unsigned char*>(const_cast<char*>(p)), out));
    };
}

}  // namespace gfx
}  // namespace dgf
