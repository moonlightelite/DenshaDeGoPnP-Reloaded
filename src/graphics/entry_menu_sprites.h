// src/graphics/entry_menu_sprites.h — the Entry_* menu-sprite producers,
// byte-exact ports of the original's sprite-claim + attach helpers used by
// inkeyP (0x1f1918) when the menu builds its live sprites.
//
// Ported per-function from the Ghidra `dgf` decompiles (verified against the
// disassembly where the decompiler is ambiguous). Each port mirrors the
// decompiled C exactly, calling the entrySprShade / shadeAlpha / ... seams
// through the bindable function pointers in entry_detail below. This keeps
// the header fully self-contained (no native_ports.h include — that header
// is not self-contained, see proc_credit.h's rationale) and lets the tests
// bind fakes to observe the call shape.
//
// The no-op placeholders for these functions in native_ports.h are REMOVED
// and replaced by these definitions (the standalone-port pattern of
// proc_credit.h: the port is the function; the no-op was a stub). An unbound
// seam is skipped (the original always calls; the bindings are the port's
// wiring). The host (main.cpp) binds the seams to the real native_ports.h
// targets; the tests bind fakes.
//
// Address legend (Thumb +1 stripped):
//   Entry_Shadow           0x21f848
//   Entry_ExamMenuSprite   0x1f3fd8
//   Entry_ModelMenuSprite  0x1fa6dc
//   Entry_PhotoMenuSprite  0x1faff4
//   Entry_IntroMenuSprite  0x1f4b41
//   Entry_MenuArrowSprite  0x21e510
//   Entry_MenuCommandSprite_0 0x21a3b0

#pragma once

#include <cstdint>
#include <cstddef>
#include <algorithm>
#include <cstring>

#include "menu_attach_shadow.h"

namespace dgf {

// The bindable seams (the riltrain.h function-pointer pattern). The host
// binds these to the real native_ports.h targets; the tests bind fakes.
namespace entry_detail {

// (2026-10-14) The original is ARM32 (the pointer = 32-bit = the return is
// the full sprite address). The reimpl is LP64: returning `unsigned`
// TRUNCATED the 64-bit sprite pointer and every later write through the
// "shade" segfaulted (the clearMenuSpritePath -> cancelSprShade crash at the
// run start). Return the full pointer width instead.
using SprShadeFn = uintptr_t (*)(void*, int);         // entrySprShade
inline SprShadeFn s_sprShade = nullptr;
inline void bindSprShade(SprShadeFn f) { s_sprShade = f; }

using AlphaFn = void (*)(void*, int, int);            // shadeAlpha
inline AlphaFn s_alpha = nullptr;
inline void bindAlpha(AlphaFn f) { s_alpha = f; }

// --- Shared sprite-layer seams (for all Entry_* producers; bound by the
// host / tests). Defined once here; referenced by name from each port.
using AttachIdFn = void* (*)(int, int, int, int);       // entrySprAttachID (0x0020d89c)
inline AttachIdFn s_attachId = nullptr;
inline void bindAttachId(AttachIdFn f) { s_attachId = f; }

using MoveSlowFn = void* (*)(void*, void*, int, int, float);  // entrySprMoveSlowdown (0x0020da18)
inline MoveSlowFn s_moveSlowdown = nullptr;
inline void bindMoveSlowdown(MoveSlowFn f) { s_moveSlowdown = f; }

using GetTxmFn = void* (*)(void*, int);               // getTxmDatHead (0x00213ffc)
inline GetTxmFn s_getTxm = nullptr;
inline void bindGetTxm(GetTxmFn f) { s_getTxm = f; }

using EntrySpriteFn = void* (*)(void*, void*, const void*);  // entrySprite (0x001b1724)
inline EntrySpriteFn s_entrySprite = nullptr;
inline void bindEntrySprite(EntrySpriteFn f) { s_entrySprite = f; }

using SetAttachFn = void (*)(void*, int, void*, int, int);  // setSprAttach (0x0020d920)
inline SetAttachFn s_setAttach = nullptr;
inline void bindSetAttach(SetAttachFn f) { s_setAttach = f; }

}  // namespace entry_detail

// MenuAttachShadow / menuAttachShadow(): the full-width attach / move pointers of the command_attach rows,
// defined in menu_attach_shadow.h (shared with the allmenu_* / cursor2 / menu_texmap readers).

// ============================================================================
// Entry_Shadow (0x21f848) — the shadow sprite entry.
//
// Decompiled:
//   p_Var1 = entrySprShade(*(_spmanage **)(param_1 + (param_3 + 4) * 4), param_6);
//   param_4[param_2] = p_Var1;
//   iVar2 = __aeabi_idiv(param_5, param_6);
//   shadeAlpha(p_Var1, param_5, iVar2);
//
// p1 = the _commandattach block; the (p3+4)-th word is the owning _spmanage*.
// p4[p2] receives the claimed _sprshade*; its alpha is set to p5 with the
// per-tag divisor p5/p6 (the shade ramp factor).
inline void Entry_Shadow(void* p1, int p2, int p3, void** p4, int p5, int p6) {
    void* spmanage = *reinterpret_cast<void**>(static_cast<char*>(p1) + (p3 + 4) * 4);
    void* sh = nullptr;
    if (entry_detail::s_sprShade)
        sh = reinterpret_cast<void*>(entry_detail::s_sprShade(spmanage, p6));
    p4[p2] = sh;
    if (entry_detail::s_alpha)
        entry_detail::s_alpha(sh, p5, p5 / p6);
}


// ============================================================================
// menu_cmd_detail — data-table accessors + data-access seams for
// Entry_MenuCommandSprite_0 (0x21a3b0). Self-contained; references the
// shared sprite-layer seams in entry_detail by name. The host binds the
// data tables to the real global mirrors; the tests bind fakes.
//
// _regsprite template (0x432940, 12 words, LE):
//   w0=0x8000 w1=w2=0 w3=0xffffff9c w4..w7=0 w8=w9=0x1000 w10=w11=0
// _menuwk original pointer fields: counts@+0x24 extras@+0x2c items@+0x30.
// These are NOT inline arrays. The host passes their resolved, full-width
// views separately from the raw menu context, preserving independent storage.
// ============================================================================
namespace menu_cmd_detail {

struct MenuCommandRows {
    const int16_t* counts = nullptr;
    const int16_t* extras = nullptr;
    const int16_t* items = nullptr;
    size_t size = 0;
};

// MMenu_Gettop @0x219c44, dual-decompiled: signed halfword arithmetic
// over the original scalar context (not the host MMenuWk wrapper).
inline int commandPageTop(const void* context) {
    const auto get = [&](int offset) {
        int16_t value;
        std::memcpy(&value, static_cast<const uint8_t*>(context) + offset, 2);
        return value;
    };
    const int total = get(8);
    const int visible = std::min(total, int(get(12)));
    int top = static_cast<int16_t>(get(10) - visible / 2 + ((visible & 1) ^ 1));
    top = std::max(top, 0);
    if (top + visible >= total) top = static_cast<int16_t>(total - visible);
    return top;
}

// Shared global data-table accessors (host binds to real mirrors).
inline uint8_t* command_attach   = nullptr;   // 0x6f32f0 (stride 0x94/row)
inline uint8_t* sprite_max       = nullptr;   // 0x6f57f0 (word per row: count)
inline uint8_t* pmenufunc0       = nullptr;   // 0x6f5874 (pmenufunc block base)
inline uint8_t* print_rimit      = nullptr;   // 0x6f5870 (scalar int)
inline uint8_t* addr_0           = nullptr;   // 0x6f5884 (word)
inline uint8_t* chuo_tbl         = nullptr;   // 0x432970 (_T_change_chuotbl)
inline uint8_t* dat_006dca74     = nullptr;   // 0x6dca74 (TXM package/head)
inline uint8_t* color_train      = nullptr;   // 0x6180c8 (_T_color_trainselection)

// _T_entry_command_N bases (stride 0x14 for N in {0,1,2,10}; 0x50 for
// N in {5,6,7,8} and {11,12,13,14,15} line-select tables).
inline uint8_t* entry_cmd[16] = {};   // 16 slots: indices 0..15 (15 = conductor, type 0xf)
// entry_cmd[0]=0x61e2e8 [1]=0x61e158 [2]=0x61dfc8 [5]=0x61d988 [6]=0x61d348
// [7]=0x61cd08 [8]=0x61c6c8 [10]=0x61c538 [11]=0x61bef8 (Yamanote)
// [12]=0x61b8b8 (Chuo) [13]=0x61b278 (Osaka) [14]=0x61ac38 (Tokaido)
// [15]=conductor (type 0xf) — bound by host when the conductor menu is live

// XYZ tables.
inline uint8_t* xyz_selection      = nullptr;   // 0x61a5b8 (stride 0xc)
inline uint8_t* xyz_trainsel       = nullptr;   // 0x6195e8 (stride 0xc)
inline uint8_t* xyz_trainsel_plus  = nullptr;   // 0x6194c8 (stride 0x10)

// Data-access seams (MY OWN — not shared with the sibling's producers).
using GetPlayerDataFn = uintptr_t (*)();               // host-width getPlayerData address
inline GetPlayerDataFn s_getPlayerData = nullptr;
inline void bindGetPlayerData(GetPlayerDataFn f) { s_getPlayerData = f; }

using GetGameDataFn = void* (*)(int);                  // getGameData_direct
inline GetGameDataFn s_getGameDataDirect = nullptr;
inline void bindGetGameDataDirect(GetGameDataFn f) { s_getGameDataDirect = f; }

using MenuGettopFn = int (*)(void*);                   // MMenu_Gettop (0x219c45)
inline MenuGettopFn s_menuGettop = nullptr;
inline void bindMenuGettop(MenuGettopFn f) { s_menuGettop = f; }

// gameDataCost: reads ->diagram_metadata_ptr_24->cost_38 from a DGF_GameData*.
inline int (*gameDataCost)(void*) = nullptr;
inline void bindGameDataCost(int (*f)(void*)) { gameDataCost = f; }

// _regsprite (48 bytes, 12 words) — initialized from the 0x432940 template.
struct RegSprite {
    uint32_t flags, f04, f08, f0c, f10, f14, f18, f1c, f20, f24, f28, f2c;
};

// word accessor.
template <typename T = uint32_t> inline T& w(uint8_t* base, int off) {
    return *reinterpret_cast<T*>(base + off);
}

}  // namespace menu_cmd_detail

// ============================================================================
// Entry_MenuCommandSprite_0 (0x21a3b0) — the per-row sprite builder for the
// Yamanote/Chuo/Osaka/Tokaido/Conductor line-select + command lists.
// Slot index 0xc = CLEAR-RANK BADGE: shown iff diagram's new_notice
// (raw +0x4c)==0 AND clear_rank (raw +8)!=0, textured by clear_rank+0x15a.
// ============================================================================
inline void Entry_MenuCommandSprite_0(int p1, void* p2,
                                     const menu_cmd_detail::MenuCommandRows& rows) {
    namespace cd = menu_cmd_detail;
    using cd::w;

    if (!p2 || !rows.counts || p1 < 0 || static_cast<size_t>(p1) >= rows.size) return;
    auto* wk = static_cast<char*>(p2);
    const uint16_t type = *reinterpret_cast<uint16_t*>(wk + 0x0);
    if (static_cast<unsigned>(type) - 0xbu < 5u && (!rows.items || !rows.extras)) return;

    cd::RegSprite rs;
    rs.flags = 0x8000;
    rs.f04 = 0; rs.f08 = 0; rs.f0c = 0xffffff9c;
    rs.f10 = 0; rs.f14 = 0; rs.f18 = 0; rs.f1c = 0;
    rs.f20 = 0x1000; rs.f24 = 0x1000; rs.f28 = 0; rs.f2c = 0;

    const int iVar3 = p1 * 0x94;
    const int iVar25 = p1 * 4;
    uint8_t* puVar27 = cd::command_attach + iVar3;

    int iVar6 = 0;   // MMenu_Gettop(p2)
    if (cd::s_menuGettop) iVar6 = cd::s_menuGettop(p2);
    uintptr_t iVar7 = 0;   // getPlayerData(), not a 32-bit numeric value
    if (cd::s_getPlayerData) iVar7 = cd::s_getPlayerData();

    // Both decompilers at 0x21a3b0: halfword arrays indexed by row*2.
    int iVar17 = rows.counts[p1];
    w(cd::sprite_max, iVar25) = static_cast<uint32_t>(iVar17);

    int local_90 = p1;
    int local_b0 = 0;

    if (static_cast<unsigned>(type) - 0xbu < 5u) { // original unsigned range test
        local_90 = p1;
        if (type == 0xc)
            local_90 = static_cast<int>(w(cd::chuo_tbl, iVar25));
        int16_t sVar2 = rows.items[p1];
        if (sVar2 == -2) {
            iVar17 += 6;
        } else {
            if (sVar2 != -1) {
                int iVar14p = rows.extras[p1];
                iVar17 += iVar14p;
                w(cd::sprite_max, iVar25) = static_cast<uint32_t>(iVar17);
                local_b0 = static_cast<int>(30.0f - static_cast<float>(iVar14p - 1) * 7.5f);
                goto lab_0021a46e;
            }
            iVar17 += 1;
        }
        w(cd::sprite_max, iVar25) = static_cast<uint32_t>(iVar17);
        local_b0 = 0;
    } else {   // type >= 0x10
        local_90 = 0;
        local_b0 = 0;
    }

lab_0021a46e:
    {
        int iVar14a = static_cast<int>(w(cd::print_rimit, 0)) + iVar6;
        w(cd::command_attach, iVar3 + 0x90) = static_cast<uint32_t>(iVar17);

        void* piVar8 = nullptr;
        if (p1 < iVar14a) {
            if (p1 < iVar6) {
                if (entry_detail::s_attachId)
                    piVar8 = entry_detail::s_attachId(-1, -600, -0x38, iVar17);
            } else {
                if (entry_detail::s_attachId)
                    piVar8 = entry_detail::s_attachId(-1, 0x2ee,
                        (p1 - iVar6) * (static_cast<int>(w(cd::pmenufunc0, 0xc)) + 0x38)
                            + static_cast<int>(w(cd::pmenufunc0, 4)), iVar17);
            }
        } else {
            if (entry_detail::s_attachId)
                piVar8 = entry_detail::s_attachId(-1, 600, 0x1a4, iVar17);
        }
        w(cd::command_attach, iVar3 + 8) = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(piVar8));
        menuAttachShadow(iVar3).attach = piVar8;

        uint32_t uVar9 = 0;
        if (piVar8 && entry_detail::s_moveSlowdown) {
            int* pi = reinterpret_cast<int*>(piVar8);
            void* ms = entry_detail::s_moveSlowdown(piVar8,
                static_cast<char*>(piVar8) + 4, pi[0], pi[1], 0.3f);
            uVar9 = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(ms));
            menuAttachShadow(iVar3).move = ms;
        }
        w(cd::command_attach, iVar3 + 0xc) = uVar9;
    }

    // The addr_0 type-switch (no default: addr_0 unchanged for types 3,4,9,11+).
    switch (type) {
        case 0:  w<uint64_t>(cd::addr_0, 0) = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(cd::entry_cmd[0]))  + p1 * 0x14; break;
        case 1:  w<uint64_t>(cd::addr_0, 0) = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(cd::entry_cmd[1]))  + p1 * 0x14; break;
        case 2:  w<uint64_t>(cd::addr_0, 0) = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(cd::entry_cmd[2]))  + p1 * 0x14; break;
        case 5:  w<uint64_t>(cd::addr_0, 0) = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(cd::entry_cmd[5]))  + p1 * 0x50; break;
        case 6:  w<uint64_t>(cd::addr_0, 0) = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(cd::entry_cmd[6]))  + p1 * 0x50; break;
        case 7:  w<uint64_t>(cd::addr_0, 0) = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(cd::entry_cmd[7]))  + p1 * 0x50; break;
        case 8:  w<uint64_t>(cd::addr_0, 0) = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(cd::entry_cmd[8]))  + p1 * 0x50; break;
        case 10: w<uint64_t>(cd::addr_0, 0) = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(cd::entry_cmd[10])) + p1 * 0x14; break;
    }

    if (static_cast<int>(w(cd::sprite_max, iVar25)) > 0) {
        const int iVar6b = p1 * 0x50;
        int iVar14 = 0;
        uint8_t* puVar28 = cd::xyz_selection;
        const uintptr_t iVar17d = p1 * 0x4c + iVar7;   // the row's diagram base
        uint8_t* puVar18 = cd::entry_cmd[11] + iVar6b;   // Yamanote
        uint8_t* puVar26 = cd::xyz_trainsel;
        uint8_t* puVar19 = cd::entry_cmd[12] + iVar6b;   // Chuo
        uint8_t* puVar20 = cd::entry_cmd[13] + iVar6b;   // Osaka
        uint8_t* puVar21 = cd::entry_cmd[14] + iVar6b;   // Tokaido
        int iVar30 = 0;
        int iVar13 = 0;
        uint8_t* puVar15 = nullptr;
        int iVar16 = 0, iVar24 = 0;
        uint32_t uVar22 = 0;
        void* p_Var12 = nullptr;
        void* tex = nullptr;
        uint8_t* addr_base = reinterpret_cast<uint8_t*>(w<uint64_t>(cd::addr_0, 0));

        do {
            if (iVar14 == 0) {
                rs.f20 = 0x1001;
                rs.f24 = 0x1001;
            lab_0021a5de:
            rs.f04 = w(puVar26, 0);
            switch (type) {
                case 0xb: {
                    // Yamanote (entry_cmd[11])
                    puVar15 = puVar18;
                    if (iVar14 != 0xc) { iVar24 = 0; iVar16 = 0; break; }
                    if (static_cast<int>(w(reinterpret_cast<uint8_t*>(iVar17d), 0x4c)) == 0 &&
                        static_cast<int>(w(reinterpret_cast<uint8_t*>(iVar17d), 8)) != 0) {
                        if (p1 != 0) {
                            rs.flags = 0x40008000;
                            iVar16 = 0x154;
                            iVar24 = -0x1e;
                            w(cd::entry_cmd[11], p1 * 0x50 + 0x30) =
                                static_cast<int>(w(reinterpret_cast<uint8_t*>(iVar17d), 8)) + 0x15a;
                            break;
                        }
                        puVar15 = cd::entry_cmd[11];
                        goto lab_0021aaa8;
                    } else {
                        goto lab_0021aadc;
                    }
                }
                case 0xc: {
                    // Chuo (entry_cmd[12])
                    puVar15 = puVar19;
                    if (iVar14 == 0xc) {
                        auto* db = reinterpret_cast<uint8_t*>((local_90 + 0xb) * 0x4c + iVar7);
                        if (static_cast<int>(w(db, 0x4c)) != 0 ||
                            (iVar13 = static_cast<int>(w(db, 8)),
                             iVar13 == 0))
                            goto lab_0021aadc;
                        if (p1 == 0) { puVar15 = cd::entry_cmd[12]; goto lab_0021aaa8; }
                        rs.flags = 0x40008000;
                        iVar24 = -0x1e;
                        w(cd::entry_cmd[12], p1 * 0x50 + 0x30) = iVar13 + 0x15a;
                        iVar16 = 0x154;
                    } else { iVar24 = 0; iVar16 = 0; }
                    break;
                }
                case 0xd: {
                    // Osaka (entry_cmd[13])
                    puVar15 = puVar20;
                    if (iVar14 == 0xc) {
                        auto* db = reinterpret_cast<uint8_t*>((p1 + 0x1e) * 0x4c + iVar7);
                        if (static_cast<int>(w(db, 0x4c)) != 0 ||
                            (iVar13 = static_cast<int>(w(db, 8)),
                             iVar13 == 0))
                            goto lab_0021aadc;
                        if (p1 == 0) { puVar15 = cd::entry_cmd[13]; goto lab_0021aaa8; }
                        rs.flags = 0x40008000;
                        iVar24 = -0x1e;
                        w(cd::entry_cmd[13], p1 * 0x50 + 0x30) = iVar13 + 0x15a;
                        iVar16 = 0x154;
                    } else { iVar24 = 0; iVar16 = 0; }
                    break;
                }
                case 0xe: {
                    // Tokaido (entry_cmd[14])
                    puVar15 = puVar21;
                    if (iVar14 == 0xc) {
                        auto* db = reinterpret_cast<uint8_t*>((p1 + 0x2b) * 0x4c + iVar7);
                        if (static_cast<int>(w(reinterpret_cast<uint8_t*>(iVar17d), 0x4c)) != 0 ||
                            (iVar13 = static_cast<int>(w(db, 8)),
                             iVar13 == 0))
                            goto lab_0021aadc;
                        if (p1 == 0) { puVar15 = cd::entry_cmd[14]; goto lab_0021aaa8; }
                        rs.flags = 0x40008000;
                        iVar24 = -0x1e;
                        w(cd::entry_cmd[14], p1 * 0x50 + 0x30) = iVar13 + 0x15a;
                        iVar16 = 0x154;
                    } else { iVar24 = 0; iVar16 = 0; }
                    break;
                }
                case 0xf: {
                    // Conductor (entry_cmd[15])
                    if ((iVar14 == 0xc) &&
                        (static_cast<int>(w(reinterpret_cast<uint8_t*>(iVar17d), 0x4c)) == 0)) {
                        iVar13 = static_cast<int>(
                            w(reinterpret_cast<uint8_t*>(iVar7), (p1 + 0x3d) * 0x4c + 8));
                        iVar24 = 0;
                        iVar16 = 0;
                        if (iVar13 != 0) {
                            rs.flags = 0x40008000;
                            iVar16 = 0x154;
                            w(cd::entry_cmd[15], p1 * 0x50 + 0x30) = iVar13 + 0x15a;
                            iVar24 = -0x1e;
                        }
                    } else { iVar24 = 0; iVar16 = 0; }
                    iVar13 = static_cast<int>(w(cd::entry_cmd[15], iVar30 + iVar6b));
                    goto lab_0021a60e;
                }
                default: {
                    // Standard path (command types 0,1,2,3,4,5,6,7,8,9,10)
                    // HintPreloadData(puVar28 + 0x14) -- no seam (arbitrary-effect).
                    rs.f04 = w(puVar28, 0);
                    iVar13 = static_cast<int>(w(addr_base, iVar30));
                    tex = entry_detail::s_getTxm
                        ? entry_detail::s_getTxm(cd::dat_006dca74, iVar13)
                        : nullptr;
                    p_Var12 = entry_detail::s_entrySprite
                        ? entry_detail::s_entrySprite(nullptr, tex, &rs)
                        : nullptr;
                    w(puVar27, 0x10) = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p_Var12));
                    if (entry_detail::s_setAttach)
                        entry_detail::s_setAttach(
                            menuAttachShadow(iVar3).attach,
                            iVar14, p_Var12,
                            static_cast<int>(w(puVar28, 4)), static_cast<int>(w(puVar28, 8)));
                    goto lab_0021a63e;
                }
            }
            // Post-switch: for `break` cases (read tex ID from puVar15, create sprite).
            iVar13 = static_cast<int>(w(puVar15, iVar30));
            lab_0021a60e:
            tex = entry_detail::s_getTxm
                ? entry_detail::s_getTxm(cd::dat_006dca74, iVar13)
                : nullptr;
            p_Var12 = entry_detail::s_entrySprite
                ? entry_detail::s_entrySprite(nullptr, tex, &rs)
                : nullptr;
            w(puVar27, 0x10) = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p_Var12));
            goto lab_0021a622;
            lab_0021aaa8:
            // Badge, p1==0: create sprite with H_WIN=p1, then attach.
            tex = entry_detail::s_getTxm
                ? entry_detail::s_getTxm(cd::dat_006dca74, static_cast<int>(w(puVar15, iVar30)))
                : nullptr;
            p_Var12 = entry_detail::s_entrySprite
                ? entry_detail::s_entrySprite(reinterpret_cast<void*>(p1), tex, &rs)
                : nullptr;
            // The raw mirror remains 32-bit; never reload a host pointer
            // from two adjacent raw sprite slots.
            w(puVar27, 0x10) = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p_Var12));
            iVar24 = -0x1e;
            iVar16 = 0x15a;
            goto lab_0021a622;
            lab_0021aadc:
            // No badge: create sprite with H_WIN=0, then attach.
            tex = entry_detail::s_getTxm
                ? entry_detail::s_getTxm(cd::dat_006dca74, static_cast<int>(w(puVar15, iVar30)))
                : nullptr;
            p_Var12 = entry_detail::s_entrySprite
                ? entry_detail::s_entrySprite(nullptr, tex, &rs)
                : nullptr;
            w(puVar27, 0x10) = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p_Var12));
            if (p1 == 0) { iVar24 = -0x1e; iVar16 = 0x15a; }
            goto lab_0021a622;
            lab_0021a622:
            // Common attach (badge arms).
            if (entry_detail::s_setAttach)
                entry_detail::s_setAttach(
                    menuAttachShadow(iVar3).attach,
                    iVar14, p_Var12,
                    static_cast<int>(w(puVar26, 4)) + iVar16,
                    iVar24 + static_cast<int>(w(puVar26, 8)));
            } else {
                rs.f20 = 0x1000;
                rs.f24 = 0x1000;
                if (iVar14 < 0xd) goto lab_0021a5de;
                // Digit/badge path (iVar14 >= 0xd)
                int16_t sVar2d = rows.items[p1];
                if (sVar2d == -2) {
                    // 0x21a3b0 price path: metadata cost, six decimal
                    // glyphs from least significant to most significant.
                    rs.f04 = w(cd::xyz_trainsel_plus, (iVar14 - 1) * 0x10);
                    int cost = 0;
                    if (cd::chuo_tbl && cd::s_getGameDataDirect && cd::gameDataCost) {
                        const int index = static_cast<int>(w(cd::chuo_tbl, type * 4 + 0x14)) + local_90;
                        if (void* data = cd::s_getGameDataDirect(index)) cost = cd::gameDataCost(data);
                    }
                    if (iVar14 == 13 && cd::color_train) {
                        // Original globals 0x619314..0x619484: four
                        // alpha words per digit, relative to 0x6180c8.
                        // Leading zeros are hidden; the units stay visible.
                        int divisor = 1;
                        for (int digit = 0; digit < 6; ++digit) {
                            const uint32_t alpha = digit == 0 || cost / divisor != 0 ? 128u : 0u;
                            for (int corner = 0; corner < 4; ++corner)
                                w(cd::color_train, 0x124c + digit * 0x40 + corner * 0x10) = alpha;
                            divisor *= 10;
                        }
                    }
                    static constexpr int divisors[6] = {1, 10, 100, 1000, 10000, 100000};
                    const int digit = iVar14 - 13;
                    iVar16 = digit >= 0 && digit < 6
                        ? (digit == 5 ? cost / divisors[digit] : cost / divisors[digit] % 10) + 0x14c
                        : 0;
                    iVar24 = 4;
                    uVar22 = 2;
                    tex = entry_detail::s_getTxm
                        ? entry_detail::s_getTxm(cd::dat_006dca74, iVar16)
                        : nullptr;
                    p_Var12 = entry_detail::s_entrySprite
                        ? entry_detail::s_entrySprite(nullptr, tex, &rs)
                        : nullptr;
                    w(puVar27, 0x10) = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p_Var12));
                } else {
                    // Else path (sVar2 != -2)
                    uVar22 = (sVar2d == -1) ? 1u : 0u;
                    iVar24 = static_cast<int>(uVar22) * 2;
                    iVar16 = (iVar14 - 0xd + static_cast<int>(uVar22) * 6) * 0x10;
                    rs.f04 = w(cd::xyz_trainsel_plus, iVar16);
                    tex = entry_detail::s_getTxm
                        ? entry_detail::s_getTxm(cd::dat_006dca74, static_cast<int>(w(cd::xyz_trainsel_plus, iVar16 + 0xc)))
                        : nullptr;
                    p_Var12 = entry_detail::s_entrySprite
                        ? entry_detail::s_entrySprite(nullptr, tex, &rs)
                        : nullptr;
                    w(puVar27, 0x10) = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p_Var12));
                }
                const int local_c8 = iVar14 - 0xd;
                iVar16 = (local_c8 + (static_cast<int>(uVar22) + iVar24) * 2) * 0x10;
                if (entry_detail::s_setAttach)
                    entry_detail::s_setAttach(
                        menuAttachShadow(iVar3).attach,
                        iVar14, p_Var12,
                        static_cast<int>(w(cd::xyz_trainsel_plus, iVar16 + 4)) + local_b0,
                        static_cast<int>(w(cd::xyz_trainsel_plus, iVar16 + 8)));
            }
            lab_0021a63e:
            iVar14 += 1;
            // Do not form out-of-range pointers into the unused layout
            // table or advance beyond the thirteen base train records.
            if (static_cast<unsigned>(type) - 0xbu < 5u) {
                if (iVar14 <= 13) puVar26 += 0xc;
            } else {
                puVar28 += 0xc;
            }
            iVar30 += 4;
            puVar27 += 4;
        } while (iVar14 < static_cast<int>(w(cd::sprite_max, iVar25)));
        (void)puVar19; (void)puVar20; (void)puVar21; (void)iVar17d;
    }
}

// ============================================================================
// Entry_MenuArrowSprite (0x21e510) — the menu arrow-sprite builder.
// Builds a single arrow sprite into the command_attach row (stride 0x94),
// attaches it, creates a sprite with texture 0x149/0x14a (param_6 0/1),
// attaches it at (param_4, param_5), creates a shade (ramp 10), stores the
// shade in Arrow_shade[param_6], and sets alpha (0x80, ramp 0xc).
// _regsprite template at 0x61e498 (12 words).
// Arrow_shade base = 0x6f53e0 + 0x600 = 0x6f59e0 (3 words, param_6 0..2).
// ============================================================================
namespace menu_arrow_detail {
// Arrow_shade: 3 void* (shade pointers for arrow type 0/1/2). Original 0x6f59e0.
inline void* arrow_shade[3] = { nullptr, nullptr, nullptr };
}  // namespace menu_arrow_detail

inline void Entry_MenuArrowSprite(int p1, int p2, int p3, int p4, int p5, int p6) {
    namespace cd = menu_cmd_detail;
    using cd::w;

    int iVar3 = p1 * 0x94;
    w(cd::command_attach, iVar3 + 0x90) = 1;

    // entrySprAttachID(-1, 0x2ee, p3, 1)
    int* piVar2 = nullptr;
    if (entry_detail::s_attachId)
        piVar2 = reinterpret_cast<int*>(entry_detail::s_attachId(-1, 0x2ee, p3, 1));
    int iVar5 = piVar2 ? *piVar2 : 0;
    int iVar7 = piVar2 ? piVar2[1] : 0;
    w(cd::command_attach, iVar3 + 8) = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(piVar2));
    menuAttachShadow(iVar3).attach = piVar2;

    // entrySprMoveSlowdown(piVar2, piVar2+1, iVar5, iVar7, 0.2f)
    if (!piVar2) return; // host pool exhaustion: do not create an orphan sprite
    void* pMove = nullptr;
    if (entry_detail::s_moveSlowdown && piVar2)
        pMove = entry_detail::s_moveSlowdown(piVar2, piVar2 + 1, iVar5, iVar7, 0.2f);
    uint32_t uVar5 = pMove ? static_cast<uint32_t>(reinterpret_cast<uintptr_t>(pMove)) : 0;
    w(cd::command_attach, iVar3 + 0xc) = uVar5;
    menuAttachShadow(iVar3).move = pMove;
    if (!pMove) return; // owner will release the attachment on failed creation

    // Write position/size into the move record.
    if (pMove) {
        auto* mv = static_cast<uint8_t*>(pMove);
        // Two pointer fields precede the targets in the host's packed
        // SprMoveEntry. ARM offsets would overwrite pY on a 64-bit host.
        constexpr int target = 0x14 + 2 * sizeof(void*) + 8;
        w(mv, target) = static_cast<uint32_t>(p2);
        w(mv, target + 4) = static_cast<uint32_t>(p3);
        w(mv, target + 16) = 0;
    }

    // _regsprite template (0x61e498, 12 words).
    struct RegSprite {
        uint32_t w[12];
    } rs;
    rs.w[0] = 0x00008000;
    rs.w[1] = 0x00000001;
    rs.w[2] = 0xfffffd12;
    rs.w[3] = 0x00000000;
    rs.w[4] = 0x80808080;
    rs.w[5] = 0x00000000;
    rs.w[6] = 0x00000000;
    rs.w[7] = 0x00000000;
    rs.w[8] = 0x00001000;
    rs.w[9] = 0x00001000;
    rs.w[10] = 0x00000000;
    rs.w[11] = 0x00000000;

    void* p_Var6 = nullptr;
    if (p6 == 0) {
        void* tex = entry_detail::s_getTxm
            ? entry_detail::s_getTxm(cd::dat_006dca74, 0x149)
            : nullptr;
        p_Var6 = entry_detail::s_entrySprite
            ? entry_detail::s_entrySprite(nullptr, tex, &rs)
            : nullptr;
        w(cd::command_attach, iVar3 + 0x10) = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p_Var6));
    } else if (p6 == 1) {
        void* tex = entry_detail::s_getTxm
            ? entry_detail::s_getTxm(cd::dat_006dca74, 0x14a)
            : nullptr;
        p_Var6 = entry_detail::s_entrySprite
            ? entry_detail::s_entrySprite(nullptr, tex, &rs)
            : nullptr;
        w(cd::command_attach, iVar3 + 0x10) = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p_Var6));
    } else {
        p_Var6 = *reinterpret_cast<void**>(cd::command_attach + iVar3 + 0x10);
    }

    // setSprAttach(attachID, 0, sprite, p4, p5)
    if (entry_detail::s_setAttach)
        entry_detail::s_setAttach(
            menuAttachShadow(iVar3).attach,
            0, p_Var6, p4, p5);

    // entrySprShade(sprite, 10) -> shade; store in arrow_shade[p6].
    // Split out (backlog, see the arrow-trail record): the arrow trail group is not created,
    // so the arrows keep master's no-trail look. The original builds the group here
    // (Entry_MenuArrowSprite 0x21e510, entrySprShade(sprite, 10)). The port's selection-move
    // rebuild never re-enters this builder, and the cancelled trail groups were still drawn for
    // about 0.5 s (traces M45/M46).
    void* p_Var3 = nullptr;
    menu_arrow_detail::arrow_shade[p6] = p_Var3;

    // shadeAlpha(shade, 0x80, 0xc)
    if (entry_detail::s_alpha)
        entry_detail::s_alpha(p_Var3, 0x80, 0xc);
}
}  // namespace dgf
