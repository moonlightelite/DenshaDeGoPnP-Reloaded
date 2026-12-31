#pragma once
// ── Taiken (trial / 体験) menu proc family ────────────────────────────────────
//
// Byte-exact ports of the four Taiken (controller-experience demo) menu procs.
// This is the PROC side; the DESTROY side (Destroy_Taikenmenu) is the sibling
// port in src/graphics/destroy_taikenmenu.h and already owns the block mirror
// (destroy_taikenmenu_detail::p_taikenAttach). These four procs share that same
// 0x6e1558 block and the 0x42ffc8 _t_taiken_sprite / _T_taiken_control table.
//
// ── Source of truth (DUAL decompiler, per the port contract) ─────────────────
//   Ghidra program "dgf" + BinaryNinja "dgf.bndb". The two agree on every one
//   of these; where the raw Ghidra disassembly and the decompiler disagreed
//   (the per-sprite row stride), the DECOMPILER was primary (BN and the Ghidra
//   decompiler independently both compute i*0x28 = i*40, and a 0x28 stride is
//   the only one consistent with the hexdumped table: a 0x108 stride would put
//   sprite[1] past the control rows, while 0x28 matches the per-conIdx 0xc8
//   = 200 control-row base). The block-field addresses are confirmed by BN's
//   data_6e15xx labels (state +0x04, timer +0x08, decide +0x0c, conIdx +0x10,
//   attach +0x1c, moveGrp +0x20, count +0xa4, all relative to 0x6e1558).
//
//   Functions (Ghidra entry / BN mangled):
//     inTaikenMenu       0x1fdfa0 / _Z12inTaikenMenuv    — trial menu on (builder)
//     procTaikenMenu     0x1fe0b0 / _Z14procTaikenMenuv  — per-frame 5-state machine
//     endTaikenMenu      0x1fe1b4 / _Z13endTaikenMenuv   — trial menu off (teardown)
//     get_taikenstates   0x1fe1d0 / _Z16get_taikenstatesv — returns &state (+0x04)
//
// ── Block layout (0x6e1558, 32-bit ARM, verified against BN data_6e15xx) ─────
//   +0x00 con_flg    cached controller-connect flag (getIsDencon()!=0)
//   +0x04 state      5-state machine (0 off; 1..5 the demo phases)
//   +0x08 timer      per-phase frame counter (holds 0x14 = 20 frames)
//   +0x0c decide     set 1 when the decide key fires in phase 3
//   +0x10 conIdx     == con_flg (the controller index, 0 or 1)
//   +0x14 attach     command-attach group base (Free_Attach / Position_Set arg0)
//   +0x1c attachID   the entrySprAttachID handle (group+0x08)
//   +0x20 moveGrp    the entrySprMoveSlowdown handle (group+0x0c)
//   +0x24 + i*4      sprite slots (group+0x10, i in 0..count)
//   +0xa4 count      sprite count for the active con_flg
//
// ── Table (0x42ffc8 _t_taiken_sprite / _T_taiken_control, bindable seam) ─────
//   Per-con_flg control row (stride 0x14, base = tbl + con_flg*0x14):
//     +0x30 count   +0x34 posX   +0x38 posY   +0x3c id2   +0x40 id3
//     (id2/id3 double as the phase-3 Position_Set args; posX/posY are the
//      phase-2 Position_Set args)
//   Per-sprite row (base = tbl + conIdx*0xc8 + i*0x28; 0xc8 = 200):
//     +0x58 txmIndex   +0x60 field04   +0x68 setArg4   +0x70 setArg5   +0x78 field10
//
// ── Callee seams (all existing native_ports.h, called directly) ──────────────
//   inTitPut, getIsDencon, entrySprAttachID, entrySprMoveSlowdown, getTxmDatHead,
//   entrySprite, setSprAttach, Free_Attach, menuSe, Position_Set, menu_subProc_real.
//   The 0x6dca7c txm package and the denkeyP pad state come from the session.
#include <cstdint>

#include "../graphics/destroy_taikenmenu.h"  // destroy_taikenmenu_detail::p_taikenAttach
#include "native_ports.h"
#include "game_loop.h"  // RegSprite / nativeGameSession

namespace dgf {

// Forward decl: the byte-exact menu_subProc_real (0x1f0754) is the dispatcher
// ported in the same batch (see menu_subproc_byteexact.h); procTaikenMenu calls
// it in the controller-divergence case.
int menu_subProc_real(int callMode, int target);

namespace taiken_menu_detail {

// ── Global-data seams (bindable; host binds the production mirrors) ──────────
// 0x42ffc8 _t_taiken_sprite / _T_taiken_control — the taiken data table.
inline const int32_t* p_taikenTable = nullptr;
inline void bindTaikenTable(const int32_t* p) { p_taikenTable = p; }

// 0x6dca7c — the txm package passed to getTxmDatHead (== circle_square_menu's
// p_txm seam; the host binds the same production mirror).
inline const void* p_taikenTxmPool = nullptr;
inline void bindTaikenTxmPool(const void* p) { p_taikenTxmPool = p; }

inline char* blk() { return static_cast<char*>(destroy_taikenmenu_detail::p_taikenAttach); }
inline int& f(char* b, size_t off) { return *reinterpret_cast<int*>(b + off); }

}  // namespace taiken_menu_detail

// ── inTaikenMenu (0x1fdfa0) — build the trial menu ───────────────────────────
// Original address order (Ghidra + BN agree):
//   inTitPut(0xe); con_flg = (getIsDencon()!=0); conIdx = con_flg;
//   count = [tbl+con_flg*0x14+0x30]; attachID = entrySprAttachID(-1, [..+0x3c],
//     [..+0x40], count); moveGrp = entrySprMoveSlowdown(attachID, attachID+4,
//     attachID[0], attachID[1], 0.2); for i in 0..count: sprite from the per-sprite
//     row (field10=[+0x78], field04=[+0x60], field14=0; txm=getTxmDatHead(pool,[+0x58]);
//     entrySprite(0,txm,&rs); setSprAttach(attachID, i, spr, [+0x68], [+0x70])); state=1.
inline void impl_InTaikenMenu() {
    namespace d = taiken_menu_detail;
    char* b = d::blk();
    const int32_t* tbl = d::p_taikenTable;
    if (!b || !tbl) return;
    inTitPut(0xe);
    const int conFlg = (getIsDencon() != 0) ? 1 : 0;
    // Sprite-struct template (the first 44 bytes of the table, 0x42ffc8..+0x2c;
    // decompiler-resolved constants, cross-checked against the hexdump).
    RegSprite rs{};
    rs.flags = 0x8000; rs.field04 = 0; rs.field08 = 0; rs.field0c = 0xffffff38;
    rs.field10 = 0; rs.field14 = 0; rs.cropWidth = 0; rs.cropHeight = 0;
    rs.field20 = 0x1000; rs.field24 = 0x1000; rs.field28 = 0;
    const int32_t* row = tbl + (conFlg * 0x14) / 4;
    const int count = row[0x30 / 4];
    d::f(b, 0x00) = conFlg;          // con_flg
    d::f(b, 0x10) = conFlg;          // conIdx
    d::f(b, 0xa4) = count;           // count
    void* attachID = entrySprAttachID(-1, row[0x3c / 4], row[0x40 / 4], count);
    d::f(b, 0x1c) = static_cast<int>(reinterpret_cast<uintptr_t>(attachID));  // attachID (group+0x08)
    if (attachID) {
        int32_t* av = static_cast<int32_t*>(attachID);
        void* moveGrp = entrySprMoveSlowdown(attachID, static_cast<void*>(av + 1),
                                             av[0], av[1], 0.2f);
        d::f(b, 0x20) = static_cast<int>(reinterpret_cast<uintptr_t>(moveGrp));  // moveGrp (group+0x0c)
    }
    if (count > 0) {
        for (int i = 0; i < count; ++i) {
            const int32_t* srow = tbl + (conFlg * 0xc8 + i * 0x28) / 4;
            rs.field10 = srow[0x78 / 4];
            rs.field04 = srow[0x60 / 4];
            rs.field14 = 0;
            void* txm = getTxmDatHead(d::p_taikenTxmPool, srow[0x58 / 4]);
            void* spr = entrySprite(nullptr, txm, &rs);
            d::f(b, 0x24 + i * 4) = static_cast<int>(reinterpret_cast<uintptr_t>(spr));  // slot[i]
            setSprAttach(attachID, i, spr, srow[0x68 / 4], srow[0x70 / 4]);
        }
    }
    d::f(b, 0x04) = 1;               // state = 1
}

// ── procTaikenMenu (0x1fe0b0) — per-frame 5-state machine ────────────────────
//   if state==0: return 0.
//   if controller diverged (getIsDencon() xor con_flg):
//     Free_Attach(attach, count); SubProc=0x14; result=0; fadeCnt=0;
//     menu_subProc_real(1, 0x14); return 0.
//   switch(state-1):
//     0: state=2.
//     1: Position_Set(attach,[row+0x34],[row+0x38]); state=2; timer++; if timer>0x14: state=3, timer=0.
//     2: if ([pad+0x34]<<26 < 0) [decide key]: menuSe(2); state=4; decide=1; Position_Set(attach,[row+0x3c],[row+0x40]).
//     3: timer++; if timer>0x14: state=5, timer=0.
inline int impl_ProcTaikenMenu() {
    namespace d = taiken_menu_detail;
    char* b = d::blk();
    const int32_t* tbl = d::p_taikenTable;
    if (!b || !tbl) return 0;
    int& state = d::f(b, 0x04);
    if (state == 0) return 0;
    const int live = getIsDencon();
    if ((live == 0 && d::f(b, 0x00) != 0) || (live != 0 && d::f(b, 0x00) == 0)) {
        Free_Attach(b + 0x14, d::f(b, 0xa4));
        if (auto* s = nativeGameSession()) {
            s->subProc = 0x14; s->movieDca70 = 0x14;
            s->movieDca6c = 0; s->movieDca64 = 0;
        }
        menu_subProc_real(1, 0x14);
        return 0;
    }
    const int conIdx = d::f(b, 0x10);
    const int32_t* row = tbl + (conIdx * 0x14) / 4;
    switch (state - 1) {
    case 0:
        state = 2;
        break;
    case 1:
        Position_Set(b + 0x14, row[0x34 / 4], row[0x38 / 4]);
        state = 2;
        {
            int t = d::f(b, 0x08);
            d::f(b, 0x08) = t + 1;
            if (t > 0x14) { state = 3; d::f(b, 0x08) = 0; }
        }
        break;
    case 2: {
        auto* s = nativeGameSession();
        if (s && s->denkeyF) {
            const int bits = *reinterpret_cast<int*>(static_cast<char*>(s->denkeyF) + 0x34);
            if ((bits << 0x1a) < 0) {  // bit 26 set = the decide key
                menuSe(2);
                state = 4;
                d::f(b, 0x0c) = 1;  // decide
                Position_Set(b + 0x14, row[0x3c / 4], row[0x40 / 4]);
            }
        }
        break;
    }
    case 3: {
        int t = d::f(b, 0x08);
        d::f(b, 0x08) = t + 1;
        if (t > 0x14) { state = 5; d::f(b, 0x08) = 0; }
        break;
    }
    default:
        break;
    }
    return 0;
}

// ── endTaikenMenu (0x1fe1b4) — teardown ──────────────────────────────────────
//   Free_Attach(attach, count); state = 0.
inline void impl_EndTaikenMenu() {
    namespace d = taiken_menu_detail;
    char* b = d::blk();
    if (!b) return;
    Free_Attach(b + 0x14, d::f(b, 0xa4));
    d::f(b, 0x04) = 0;
}

// ── get_taikenstates (0x1fe1d0) — returns &state (block+0x04) ────────────────
inline int* impl_GetTaikenStates() {
    char* b = taiken_menu_detail::blk();
    return b ? reinterpret_cast<int*>(b + 0x04) : nullptr;
}

}  // namespace dgf
