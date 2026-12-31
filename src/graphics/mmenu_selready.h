#pragma once
// ── __MM_menuselready (0x21921d) — the menuwk+0x40 hub state ────────────────
// Byte-exact from the 547-line decompile + the item-adjust disassembly
// (0x2192f8..). Key-bit map (keyinfo): 0x20 confirm, 0x40 cancel, 0x1000
// cursor-up, 0x4000 cursor-down, 0x8000 L1 (prev ring / value-1), 0x2000 R1
// (next ring / value+1); the value-adjust direction reads sub-bits 0x8000
// (bit15) / 0x2000 (bit13) of the same word.
//
// TWO cursor fields (the disasm-proven split):
//   +0x04 — the ROW cursor: MenuTask's type dispatch and the cursor
//           up/down walk read/write it (menu.h's doc sel_index).
//   +0x0a — the VALUE index: the item-value adjust loads/stores the
//           valtbl(+0x38)/maxtbl(+0x34) arrays by i16(+0x0a) (disasm
//           ldrsh [r4,#0xa] @0x219312); seeded from desc+0x22 (the
//           persistent selection).
// The valtbl entries are u16 values (0xffff = "unset"); maxtbl entries are
// i16 maxima (0x15 = the fixed-0x14 special; <10 → the max-1 wrap; >=10 →
// the 0 floor).
//
// Subsystem touches: the type-6 volume write-back lands in getOptionData()
// at +0x20..+0x2c/+0x26/+0x0b (×0x333); the L1/R1 ring walks train_senno +
// the per-ring descriptor +0x22 mirrors + MMenu_Open; the music preview
// (type 6 idx 0) uses _T_music_table/BgmPlay with the 0x32 latch; the denkey
// hold gates the ring entry (s_denkeyFlag seam — no hardware → 0). The
// replay/type-0xe confirms call Set_Inside_Train (landed [REVISIT] (reviewed 2026-09-12) stub).

#include "../gamelogic/game_loop.h"
#include "../gamelogic/native_ports.h"
#include "../sound/bgm.h"
#include "mmenu.h"
#include <cstring>
#include <cstdint>

namespace dgf {

// The denkey hold flag word (denkeyP+0x2c): bits 0x10000/0x40000 gate the
// ring entry (<<0x10/<<0x12 sign tests); no hardware in the clean room →
// the seam defaults to 0 (the NORMAL path).
inline int (*s_denkeyFlag)() = nullptr;
inline void BindDenkeyFlag(int (*f)()) { s_denkeyFlag = f; }
inline int denkeyFlag() { return s_denkeyFlag ? s_denkeyFlag() : 0; }

// train_senno/music_waitcnt/chgmode — defined in mmenu.h (the include
// order: mmenu.h precedes this header via menu.h's wiring).
using dgf::trainSenno;
using dgf::musicWaitcnt;
using dgf::chgmode;

// _T_music_table (0x432920; Ghidra and Binary Ninja read the same words; ELF bytes 17 00 00 00 / 18 / 1b / 1c / fd 08 / c7 0c / 55 0d / 00): the
// BGM ids the sound-options screen's music row (type 6, row 0) previews: Bgm0023, Bgm0024, Bgm0027, Bgm0028, Bgm2301, Bgm3271, Bgm3413.
inline int (&musicTable())[8] {
    static int t[8] = {0x17, 0x18, 0x1b, 0x1c, 0x8fd, 0xcc7, 0xd55, 0};
    return t;
}

// entryMenuPadPut (0x1efcb8) — the pad-hint seam (per-header pattern).
inline void (*s_selreadyPadPut)(int) = nullptr;
inline void BindSelreadyPadPut(void (*f)(int)) { s_selreadyPadPut = f; }
inline void entryMenuPadPut(int id) { if (s_selreadyPadPut) s_selreadyPadPut(id); }

// fwd: the window clamp (defined below the tail; both need each other).
inline int menuselClamp(const MMenuWk& w);

// ── The chgmode tail (LAB_0021945c/0021945e) ────────────────────────────────
// mode -> the next state: proc(+0x18) = mode (old -> field22 +0x16),
// changed +0x1a = 1, field28 +0x1c = 0, state_a +0x0e = 0, state_fn per the
// map. mode 4: state_a = the post-move clamp; when it equals the pre-move
// clamp the window did not shift -> the nomove twin 0x218e95.
inline void menuselTail(MMenuWk& w, int mode, int preClamp, int padDisc) {
    const uint16_t oldProc = wk16(w, WK_FAMPROC);
    wk16(w, WK_FAMPROC)  = static_cast<uint16_t>(mode);
    wk16(w, WK_FIELD22)  = oldProc;
    wk16(w, WK_MAINFLAG) = 1;
    wk16(w, 0x28) = 0;
    wk16(w, 0x10) = 0;
    switch (mode & 0xffff) {
    case 1:      wk32(w, WK_STATE_FN) = 0x218db1; break;  // __MM_menuopen
    case 2:      wk32(w, WK_STATE_FN) = 0x21921d; break;  // self
    case 3:      wk32(w, WK_STATE_FN) = 0x218ed5; break;  // seldecide
    case 4:      wk32(w, WK_STATE_FN) = 0x218e55; break;  // selmove
    case 5:      wk32(w, WK_STATE_FN) = 0x218e15; break;  // selerror
    case 0xfffe: wk32(w, WK_STATE_FN) = 0x218df1; break;  // intclose
    case 0xffff: wk32(w, WK_STATE_FN) = 0x218f15; break;  // menuclose
    default: return;                                      // chgmode 0 -> stay
    }
    if (mode == 4) {
        wk16(w, 0x28) = static_cast<uint16_t>(padDisc);   // the wrap disc (view+0x1c)
        const int post = menuselClamp(w);
        if (preClamp == post) wk32(w, WK_STATE_FN) = 0x218e95;  // nomove
    }
}

// The pre-move window clamp (both cursor paths compute it; the tail
// recomputes post-move): top = max(0, sel - vis/2 + (vis&1^1)), clamped to
// count-visible.
inline int menuselClamp(const MMenuWk& w) {
    const int count = static_cast<short>(wk16(w, WK_COUNT));    // view+0x08
    int visible = static_cast<short>(wk16(w, WK_PROC));         // view+0x0c
    if (count <= visible) visible = count;
    int top = static_cast<int>(static_cast<short>(wk16(w, WK_SEL) -
              static_cast<short>(visible) / 2)) + (visible & 1 ^ 1);
    top &= ~static_cast<int>(top >> 31);
    if (count <= visible + top) top = count - visible;
    return top;
}

// ── The type-6 volume write-back (getOptionData raw offsets, ×0x333) ───────
inline void menuselVolumeWrite(const MMenuWk& w) {
    OptionData* opt = getOptionData();
    if (opt == nullptr) return;
    const uint32_t valtblPtr = wk32(w, 0x44);   // view+0x38 = desc+0x14
    if (valtblPtr == 0) return;
    const int idx = static_cast<short>(wk16(w, WK_SEL));
    const uint16_t* v = reinterpret_cast<const uint16_t*>(valtblPtr) + idx;
    const uint32_t v2 = v[2] * 0x333u;
    unsigned* o = reinterpret_cast<unsigned*>(opt);
    o[8] = v[1];
    *reinterpret_cast<uint16_t*>(o + 9) = static_cast<uint16_t>(v2);
    *reinterpret_cast<uint16_t*>(reinterpret_cast<char*>(opt) + 0x2a) =
        static_cast<uint16_t>(v[3] * 0x333u);
    *reinterpret_cast<uint16_t*>(reinterpret_cast<char*>(opt) + 0x2c) =
        static_cast<uint16_t>(v[4] * 0x333u);
    *reinterpret_cast<uint16_t*>(reinterpret_cast<char*>(opt) + 0x26) =
        static_cast<uint16_t>(v[5] * 0x333u);
    *reinterpret_cast<uint16_t*>(reinterpret_cast<char*>(opt) + 0x0b) =
        static_cast<uint16_t>(v[6] * 0x333u);
    BgmSetVolume(v2, v2);
}

// ── The host descriptor accessor ────────────────────────────────────────────
// mmenuOpen seeds mdgroup as a host void* array (one 8-byte pointer per id);
// the hub decodes the descriptor's INTERNAL 32-bit tokens separately.


// ── The hub ─────────────────────────────────────────────────────────────────
inline void mmenuselreadyImpl(MMenuWk& w) {
    MMenuState& m = mmenu();
    OptionData* opt = getOptionData();
    int* constates = static_cast<int*>(get_constates());
    const uint16_t type = wk16(w, WK_TYPE);
    const int key = m.keyinfo;
    chgmode() = 0;
    const int preClamp = menuselClamp(w);
    // 0x21921c, after the per-type ready callback (no state change here): `if (music_waitcnt != 0) --music_waitcnt` once per hub call.
    if (musicWaitcnt() != 0) --musicWaitcnt();
    const int valIdx = static_cast<short>(wk16(w, WK_SEL));
    // The raw reads the descriptor-pointer mirrors: the valtbl at
    // view+0x38 (mw+0x44 = desc+0x14), the maxtbl at view+0x34
    // (mw+0x40 = desc+0x10).
    int16_t* vals = reinterpret_cast<int16_t*>(wk32(w, 0x44));
    const int16_t* maxs = reinterpret_cast<const int16_t*>(wk32(w, 0x40));
    MenuDescHost& hd = menuDescHost(type);

    // ── L1 (bit 0x8000): the prev ring (row count < 1) / the value-1 ──────
    if ((key & 0x8000) != 0) {
        if (maxs != nullptr && maxs[valIdx] < 1) {
            // The ring: types 10-14, gated on the denkey hold bit 0x10000.
            if (4 < static_cast<uint16_t>(type - 10)) return;
            if ((denkeyFlag() << 0x10) < 0) {
                menuSe(1);
                cancelExplainMsg();
                const uint16_t sel = wk16(w, WK_SEL);
                int next = trainSenno() - 1;
                if (next < 0) {
                    trainSenno() = 4;
                    wk16(w, WK_SEL) = sel;
                    mmenuOpen(10);
                } else if (next != 4) {
                    const int d = trainSenno() * 4;
                    trainSenno() = next;
                    const int gid = next + 10;
                    {   int16_t* ring = menuDescriptor(d);
                        if (ring) *reinterpret_cast<uint16_t*>(
                            reinterpret_cast<char*>(ring) + 0x22) = sel; }
                    if (next == 3) {
                        int16_t* ring = menuDescriptor(3);
                        if (ring) *reinterpret_cast<uint16_t*>(
                            reinterpret_cast<char*>(ring) + 0x22) = sel;
                    }
                    mmenuOpen(gid);
                } else {
                    trainSenno() = next;
                    wk16(w, WK_SEL) = sel;
                    mmenuOpen(10);
                }
                m.keyinfo = 0;
                return;                       // chgmode 0 -> stay (the ring)
            }
            // denkey gate closed: fall to the value adjust? NO — the ring
            // branch is the count<1 path's whole body when gated: return.
            return;
        }
        // The value-1 adjust (idx = +0x0a; the direction sub-bit 15).
        if (vals == nullptr) return;
        // 0x21921c L1 value branch (Ghidra 0x2192d2.., Binary Ninja label_21930c): on the music row of the sound options (type 6, row 0) a press
        // that finds the latch at 0 starts the preview of the value it is about to select (value 0 wraps to the last entry: Bgm3413 = 0xd55),
        // sets music_waitcnt = 0x32 and goes on; while the latch counts down (1..0x31) the press is swallowed (keyinfo = 0, no change).
        // Every other press only sets the changed flag (view+0x1a = mw+0x26).
        const bool musicRow = (type == 6 && valIdx == 0);
        if (musicRow && musicWaitcnt() == 0) {
            const int v = static_cast<int16_t>(vals[0]);
            BgmPlay(v < 1 ? 0xd55 : musicTable()[v - 1 > 7 ? 7 : v - 1], 1);
            musicWaitcnt() = 0x32;
            wk16(w, WK_MAINFLAG) = 1;
        } else {
            wk16(w, WK_MAINFLAG) = 1;
            if (musicRow && musicWaitcnt() != 0x32) { m.keyinfo = 0; return; }
        }
        // the value click: menuSe(1) unless a Dencon controller is attached (con_states != 0 and getIsDencon() == 4)
        if (constates == nullptr || *constates == 0 || getIsDencon() != 4) menuSe(1);
        if ((key << 0x10) < 0) {
            // value - 1 (bit 15 set): the 0x15 special, the wrap, the clamp.
            if (maxs[valIdx] == 0x15) {
                vals[valIdx] = 0x14;          // the fixed-0x15 special: 0x15-1
            } else {
                const uint16_t v = vals[valIdx];
                vals[valIdx] = static_cast<uint16_t>(v - 1);
                if (static_cast<uint16_t>(v - 1) >= 0x8000u) {
                    // underflow -> the max clamp (LAB_0021963e)
                    vals[valIdx] = (maxs[valIdx] < 10)
                        ? static_cast<uint16_t>(maxs[valIdx] - 1) : 0;
                }
            }
        } else {
            // value + 1 (bit 15 clear): the 0x14 wrap + the max clamp.
            const uint16_t v = vals[valIdx];
            if (v == 0x14) vals[valIdx] = 0xffff;
            vals[valIdx] = static_cast<uint16_t>(vals[valIdx] + 1);
            if (maxs[valIdx] <= static_cast<short>(vals[valIdx])) {
                vals[valIdx] = (maxs[valIdx] < 10)
                    ? static_cast<uint16_t>(maxs[valIdx] - 1) : 0;
            }
        }
        if (type == 6) menuselVolumeWrite(w);
        else if (type == 8) {
            // _30_2_ mirror: options word [idx] -> opt+0x48 (the decompile's
            // puVar4[0x12] write on the L1/R1 tail).
            if (opt != nullptr)
                *reinterpret_cast<unsigned*>(reinterpret_cast<char*>(opt) + 0x48) =
                    vals[valIdx];
        } else if (type == 5) {
            // _40_2_..: the 6-word copy into opt+0x00..+0x14.
            if (opt != nullptr) {
                unsigned* o = reinterpret_cast<unsigned*>(opt);
                for (int k = 0; k < 6; ++k) o[k] = vals[k];
            }
        }
        m.keyinfo = 0;
        return;                               // chgmode 0 -> stay
    }
    // ── R1 (bit 0x2000): the next ring / the value+1 ──────────────────────
    if ((key & 0x2000) != 0) {
        if (maxs != nullptr && maxs[valIdx] < 1) {
            if (4 < static_cast<uint16_t>(type - 10)) return;
            if ((denkeyFlag() << 0x12) < 0) {
                menuSe(1);
                cancelExplainMsg();
                const uint16_t sel = wk16(w, WK_SEL);
                int next = trainSenno() + 1;
                if (next < 5) {
                    int gid = next + 0xc;
                    if (next == 4) gid = 10;
                    const int d = trainSenno() * 4;
                    trainSenno() = next;
                    {   int16_t* ring = menuDescriptor(d);
                        if (ring) *reinterpret_cast<uint16_t*>(
                            reinterpret_cast<char*>(ring) + 0x22) = sel; }
                    if (next == 0) {
                        int16_t* ring = menuDescriptor(0xb);
                        if (ring) *reinterpret_cast<uint16_t*>(
                            reinterpret_cast<char*>(ring) + 0x22) = sel;
                    }
                    mmenuOpen(gid);
                } else {
                    trainSenno() = 0;
                    wk16(w, WK_SEL) = sel;
                    mmenuOpen(0xb);
                }
                m.keyinfo = 0;
                return;
            }
            return;
        }
        // The value+1 adjust (idx = +0x0a; the direction sub-bit 13). The same music-row latch as L1 (Ghidra 0x2194aa.., BN label_2194ae): the
        // preview is table[value + 1] below value 6, else Bgm0023 (0x17: the wrap to value 0).
        if (vals == nullptr) return;
        const bool musicRow = (type == 6 && valIdx == 0);
        if (musicRow && musicWaitcnt() == 0) {
            const int v = static_cast<int16_t>(vals[0]);
            BgmPlay(v < 6 ? musicTable()[v + 1 < 0 ? 0 : v + 1] : 0x17, 1);
            musicWaitcnt() = 0x32;
            wk16(w, WK_MAINFLAG) = 1;
        } else {
            wk16(w, WK_MAINFLAG) = 1;
            if (musicRow && musicWaitcnt() != 0x32) { m.keyinfo = 0; return; }
        }
        if (constates == nullptr || *constates == 0 || getIsDencon() != 4) menuSe(1);
        if ((key << 0x12) < 0) {
            // value + 1 (bit 13 set): the 0x14 wrap, then past the max: a short list (max < 10) wraps to 0, a long one clamps to max-1
            // (Ghidra 0x2194aa.. `if (sVar3 < 10) vals = 0; else vals = sVar3 - 1`, BN `if (r1_18 > 9) r3_25[r0_2] = r6_6 - 1; else r3_25[r0_2] = 0`;
            // the L1 underflow is the mirror: max < 10 -> max-1, else 0).
            const uint16_t v = vals[valIdx];
            if (v == 0x14) vals[valIdx] = 0xffff;
            vals[valIdx] = static_cast<uint16_t>(vals[valIdx] + 1);
            if (maxs[valIdx] <= static_cast<short>(vals[valIdx])) {
                vals[valIdx] = (maxs[valIdx] < 10)
                    ? 0 : static_cast<uint16_t>(maxs[valIdx] - 1);
            }
        } else {
            // value - 1 (bit 13 clear).
            const uint16_t v = vals[valIdx];
            if (v == 0x15 && maxs[valIdx] == 0x15) {
                vals[valIdx] = 0x14;
            } else {
                vals[valIdx] = static_cast<uint16_t>(v - 1);
                if (static_cast<uint16_t>(v - 1) >= 0x8000u) {
                    vals[valIdx] = (maxs[valIdx] < 10)
                        ? static_cast<uint16_t>(maxs[valIdx] - 1) : 0;
                }
            }
        }
        if (type == 6) menuselVolumeWrite(w);
        else if (type == 5) {
            if (opt != nullptr) {
                unsigned* o = reinterpret_cast<unsigned*>(opt);
                for (int k = 0; k < 6; ++k) o[k] = vals[k];
            }
        }
        m.keyinfo = 0;
        return;
    }
    // ── Cursor-up (bit 0x1000): sel-1 with the 0xffff wrap ────────────────
    if ((key & 0x1000) != 0) {
        chgmode() = 4;
        wk16(w, 0x20) = wk16(w, WK_SEL);    // prev = sel (view+0x14 -> mw+0x20)
        menuSe(0);
        int sel = wk16(w, WK_SEL) - 1;
        int clamp;
        if (static_cast<uint16_t>(wk16(w, WK_SEL) - 1) == 0xffffu) {
            sel = wk16(w, WK_COUNT) - 1;
            clamp = 1;
        } else {
            clamp = 2;
        }
        wk16(w, WK_SEL) = static_cast<uint16_t>(sel);
        if (type == 5) {
            if (sel == 6) entryMenuPadPut(3);
            if (sel == 5) entryMenuPadPut(0xd);
        } else if (type == 8) {
            if (sel == 2) entryMenuPadPut(0xd);
            else if (sel == 1) entryMenuPadPut(5);
            else if (sel == 0) entryMenuPadPut(4);
        } else if (type == 10) {
            if (sel == 0) entryExplainMsg(0xd);
            else cancelExplainMsg();
        }
        m.keyinfo = 0;
        menuselTail(w, chgmode(), preClamp, clamp);
        return;
    }
    // ── Cursor-down (bit 0x4000): sel+1 with the wrap to 0 ────────────────
    // The raw gate (0x2192b6): only when min(visible, count) > 1.
    if (static_cast<int>(key << 0x11) < 0 &&
        static_cast<short>(wk16(w, WK_PROC)) > 1 &&
        static_cast<short>(wk16(w, WK_COUNT)) > 1) {
        chgmode() = 4;
        wk16(w, 0x20) = wk16(w, WK_ROW);
        menuSe(0);
        const int sel = wk16(w, WK_SEL) + 1;
        int clamp;
        if (static_cast<short>(sel) < static_cast<short>(wk16(w, WK_COUNT))) {
            wk16(w, WK_SEL) = static_cast<uint16_t>(sel);
            clamp = 2;
            if (type == 5) {
                if (sel == 6) entryMenuPadPut(3);
                else if (sel == 0) entryMenuPadPut(0xd);
            }
        } else {
            wk16(w, WK_SEL) = 0;
            clamp = 1;
            if (type == 5) entryMenuPadPut(0xd);
        }
        if (type == 8) {
            if (wk16(w, WK_SEL) == 2) entryMenuPadPut(0xd);
            else if (wk16(w, WK_SEL) == 1) entryMenuPadPut(5);
            else if (wk16(w, WK_SEL) == 0) entryMenuPadPut(4);
        }
        if (type == 10) {
            if (wk16(w, WK_SEL) == 0) entryExplainMsg(0xd);
            else cancelExplainMsg();
        }
        m.keyinfo = 0;
        menuselTail(w, chgmode(), preClamp, clamp);
        return;
    }
    // ── Confirm (bit 0x20; the <<0x1a sign test) ──────────────────────────
    if (static_cast<int>(key << 0x1a) < 0) {
        const void* cont = getGameStatusContinue();
        if (type == 10) {
            const int dia = checkReplayDiaNo();
            if (dia != -1 && wk16(w, WK_SEL) == 0) Set_Inside_Train(dia);
            if (cont != nullptr && *reinterpret_cast<const int*>(
                    reinterpret_cast<const char*>(cont) + 0x344) != -1 &&
                    wk16(w, WK_SEL) == 1)
                Set_Inside_Train(*reinterpret_cast<const int*>(
                    reinterpret_cast<const char*>(cont) + 0x33c));
        } else if (type == 0xe) {
            Set_Inside_Train(static_cast<short>(wk16(w, WK_SEL)) + 0x2b);
        }
        if (type == 7 && getIsDencon() == 4) return;
        const int sel = static_cast<short>(wk16(w, WK_SEL));
        // The item sentinel: item_ptr[sel] == -1 -> the error state.
        // item_ptr = the +0x2c word (Open's raw store: desc+0x00 -> +0x2c).
        const int16_t item = (hd.itemPtr != nullptr)
            ? hd.itemPtr[sel] : static_cast<int16_t>(-2);
        if (item == -1) {
            menuSe(4);
            menuselTail(w, 5, preClamp, 0);
            return;
        }
        // The -3 disable: the DESCRIPTOR's nextid table (desc+4 = the
        // pointer to the i16 disable flags), indexed by the row cursor.
        const int16_t* disTbl = menuDescriptor(type);
        int16_t dis = -2;
        if (disTbl != nullptr) {
            // desc+4 holds the POINTER to the i16 disable flags.
            const int16_t* flags = *reinterpret_cast<int16_t* const*>(
                reinterpret_cast<const char*>(disTbl) + 4);
            if (flags != nullptr) dis = flags[sel];
        }
        if (dis == -3) return;                // disabled: no-op
        chgmode() = 3;
        {   int16_t* cur = menuDescriptor(m.menugid);
            if (cur) *reinterpret_cast<uint16_t*>(
                reinterpret_cast<char*>(cur) + 0x22) =
                static_cast<uint16_t>(wk16(w, WK_SEL)); }
        wk16(w, WK_STATE_B) = 1;              // state_b = 1
        switch (type) {
        case 0: trainSenno() = 0; menuSe(2); return;
        case 5:
            if (sel != 6) break;
            menuSe(3);
            menuselTail(w, 0xffff, preClamp, 0);
            return;
        case 6: case 7:
            menuSe(3);
            menuselTail(w, 0xffff, preClamp, 0);
            return;
        case 8:
            if (sel == 2) { menuSe(3); menuselTail(w, 0xffff, preClamp, 0); return; }
            menuSe(2);
            return;
        default:
            menuSe(2);
            return;
        }
        menuSe(3);
        menuselTail(w, 0xffff, preClamp, 0);
        return;
    }
    // ── Cancel (bit 0x40): the parent check + __MM_menuclose ──────────────
    if ((key & 0x40) != 0) {
        menuSe(3);
        // The parent check reads view+0x10 = mw+0x1c (WK_PARENT); -1 = no
        // parent -> the stay tail.
        if (wk16(w, WK_PARENT) == 0xffff) return;
        mmenuClose(w);
        return;                               // chgmode -1 -> __MM_menuclose
    }
    // (no key: stay)
}

}  // namespace dgf
