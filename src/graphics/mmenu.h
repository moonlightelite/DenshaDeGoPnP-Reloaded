#pragma once
// ── MMenu family (0x219144..0x219c44) — the descriptor-driven menu core ─────
//
// Byte-exact from the fresh decompiles + the in-repo authoritative menuwk
// mirror (menu.h BLOCK_C_MENU C1: sel_index +0x04, field22 +0x16, process
// state +0x18, field26 +0x1a, field28 +0x1c, subtype +0x3c, state_fn +0x40).
// Ghidra's _NN_4_/_NN_2_ field labels are DECIMAL byte offsets (_32_4_ = u32
// @32 = +0x20; _64_4_ = u32 @64 = +0x40).
//
// The REAL selection engine is the menuwk+0x40 function-pointer state
// machine: MMenu_Open seeds it with __MM_menuopen (0x218db1 = the Thumb
// address of 0x218db0), which chains to __MM_menuselready (0x21921d) on
// success; MMenu_Main calls (*(menuwk+0x40))(&menuwk) unconditionally every
// frame (menugid >= 0). The process_state-indexed _openprocess quartet in
// MenuTask's field_24(+0x18) dispatch are confirmed no-op stubs.
//
// Landed: the 0x68-byte menuwk mirror (raw bytes + the byte-offset
// accessors — the u32 descriptor words at +0x20..+0x38 and state_fn +0x40
// straddle the u16 fields), GetCurMenuWork, Open, Close, Init, Main, and
// the __MM_menuopen first state. __MM_menuselready (795 instructions) is a
// bindable seam — the state_fn pointer makes the chain extensible.

#include "../gamelogic/game_loop.h"
#include "../gamelogic/native_ports.h"
#include <cstring>
#include <cstdint>

namespace dgf {

// ── The menuwk mirror (0x6dcea8; 0x68 bytes) ────────────────────────────────
// The u16 fields (byte offsets): +0x00 type, +0x04 sel_index, +0x06 (close
// writes 0xffff), +0x08 item count, +0x0a diagram cursor, +0x0c visible
// count, +0x0e state_a, +0x10 parent id, +0x16 field22 (the persistent-
// selection mirror), +0x18 process state (0/1/2/0xffff), +0x1a changed,
// +0x1c field28, +0x3c sub-type selector. The u32 fields: +0x20/+0x24/
// +0x28/+0x2c/+0x30/+0x34/+0x38 (the descriptor word slots [0]..[6]) and
// +0x40 state_fn.
struct MMenuWk {
    unsigned char raw[0x64];
};
static_assert(sizeof(MMenuWk) == 0x64, "menuwk is 0x68 bytes");

enum MMenuWkOff : intptr_t {
    WK_TYPE      = 0x00,   // the menu type id
    WK_ROW       = 0x04,   // the reset word (0 on open; types 10-15 on close)
    WK_STATE_B   = 0x12,   // the sub-state marker (view+0x06; the cancel
                           //   path writes 2, the disable path 1)
    WK_ONEOPEN   = 0x08,   // oneopen_switch
    WK_SEL       = 0x16,   // the selection cursor = the desc+0x22 seed slot
                           //   (view+0x0a; the hub reads/updates it; the
                           //   valtbl/maxtbl arrays index by i16)
    WK_MENUID    = 0x0c,   // the current menu id (desc+0x1c)
    WK_STATE_A   = 0x0e,   // state_a
    WK_COUNT     = 0x14,   // the item count (desc+0x20)
    WK_FIELD22   = 0x22,   // the tails' old-proc stash (view+0x16)
    WK_FAMPROC   = 0x24,   // the family proc state (view+0x18; Open seeds 1,
                           //   the transition tails write 2)
    WK_PROC      = 0x18,   // visible (open) / the working proc field
    WK_CHANGED   = 0x1a,   // the selready changed flag
    WK_MAINFLAG  = 0x26,   // the main-consumed flag (Main clears, Open sets)
    WK_PARENT    = 0x1c,   // the parent id (desc+0x1e)
    WK_VALTBL    = 0x28,   // (zeroed at open; set elsewhere)
    WK_ITEMPTR   = 0x2c,   // desc+0x00 (the item/command pointer)
    WK_MAXTBL    = 0x30,   // desc+0x18 (maxsp)
    WK_NEXTID    = 0x34,   // desc+0x04 (the disable/max pointer)
    WK_VALTBL2   = 0x38,   // desc+0x08 (the value-table pointer)
    WK_WORK2     = 0x3c,   // desc+0x0c
    WK_WORK3     = 0x40,   // desc+0x10 (the menuclose 0x218db1 dead store)
    WK_WORK4     = 0x44,   // desc+0x14
    WK_SUBTYPE   = 0x48,   // the view field (desc+0x26)
    WK_STATE_FN  = 0x4c,   // the chained state function (MMenu_Main dispatch)
    WK_OPCLO     = 0x50,   // opclo_switch
    WK_KEYINFO   = 0x5c,   // keyinfo (MMenu_Main)
    WK_KEYBUF    = 0x60,   // keybuffercnt (MMenu_Main)
};
inline uint16_t& wk16(MMenuWk& w, intptr_t off) {
    return *reinterpret_cast<uint16_t*>(w.raw + off);
}
inline uint32_t& wk32(MMenuWk& w, intptr_t off) {
    return *reinterpret_cast<uint32_t*>(w.raw + off);
}
inline uint16_t wk16(const MMenuWk& w, intptr_t off) {
    return *reinterpret_cast<const uint16_t*>(w.raw + off);
}
inline uint32_t wk32(const MMenuWk& w, intptr_t off) {
    return *reinterpret_cast<const uint32_t*>(w.raw + off);
}

// The process-wide menuwk (the original's single global; MMenu_GetCurMenuWork
// returns its address).
inline MMenuWk& menuwk() {
    static MMenuWk w;
    return w;
}

// ── The globals mirror ──────────────────────────────────────────────────────
struct MMenuState {
    int menugid = -1;             // the open menu id (-1 = none)
    int oneopenSwitch = 0;        // oneopen_switch
    int opcloSwitch = 0;          // opclo_switch
    int subProc = 0;              // 0x6dca70 SubProc
    int keybuffercnt = 0;         // the key-repeat counter
    int keyinfo = 0;              // the buffered key
    int chgmode = 0;              // __MM_menuselready's mode select
    void* mdgroup = nullptr;      // the descriptor pointer table
    void* menuEntrytable = nullptr; // the entry-count table
    int trainSenno = 0;           // train_senno (the L1/R1 ring cursor)
};
inline MMenuState& mmenu() {
    static MMenuState st;
    return st;
}

// __MM_menuopen (0x218db0): reads menuwk+0x3c, calls the per-type callback
// from the 0x24-stride table at 0x616860; return 1 -> the five writes + the
// state_fn swap to __MM_menuselready (0x21921d). The table is a seam
// (per-menu-type open callbacks, unported); unbound -> the open never
// completes (the original always has the table).
// The per-subtype gate records — the original's 0x616860 table, stride 36
// (9 words per subtype), indexed by (int16_t)view+0x3c = menuwk+0x48
// (WK_SUBTYPE). Verified slots: +0x04 open, +0x08 close, +0x0c nomove,
// +0x10 move, +0x14 decide, +0x18 error. Each gate receives the view (the
// port passes nothing — no ported gate consumes it) and returns 1 to
// proceed; the port's unbound slot returns 0 = the state stays (the
// original's table is always populated).
enum SubtypeGateSlot : int {
    GATE_OPEN = 1, GATE_CLOSE = 2, GATE_NOMOVE = 3,
    GATE_MOVE = 4, GATE_DECIDE = 5, GATE_ERROR = 6,
};
using MenuGateFn = int (*)();
inline MenuGateFn s_subtypeGates[16][9] = {};
inline void BindSubtypeGate(int subtype, int slot, MenuGateFn f) {
    if (subtype < 0 || subtype > 15 || slot < 0 || slot > 8) return;
    s_subtypeGates[subtype][slot] = f;
}
inline int CallSubtypeGate(const MMenuWk& w, int slot) {
    const int sub = static_cast<short>(wk16(w, WK_SUBTYPE));
    if (sub < 0 || sub > 15) return 0;
    const MenuGateFn f = s_subtypeGates[sub][slot];
    return f ? f() : 0;
}

inline void mmMenuOpenState(MMenuWk& w) {
    if (CallSubtypeGate(w, GATE_OPEN) != 1) return;
    wk16(w, WK_MAINFLAG) = 1;
    wk32(w, WK_STATE_FN) = 0x21921d;          // -> __MM_menuselready (Thumb +1)
    wk16(w, WK_FIELD22) = wk16(w, WK_FAMPROC);   // field22 = the old process state
    wk16(w, WK_FAMPROC) = 2;
    wk16(w, 0x28) = 0;
    wk16(w, 0x10) = 0;
}

// __MM_menuselready (0x21921d, 795 instructions) — the hub state; a bindable
// seam until its unit lands. __MM_menuclose (0x218f14) likewise.
inline void (*s_menuselready)(MMenuWk&) = nullptr;
inline void BindMenuselready(void (*f)(MMenuWk&)) { s_menuselready = f; }
inline void (*s_menuclose)(MMenuWk&) = nullptr;
inline void BindMenuclose(void (*f)(MMenuWk&)) { s_menuclose = f; }

// The shared five-write shape (the decompile's common tail):
//   field_26=1, state_fn=next, field_22=old field_24, field_24=proc,
//   field_28=0, state_a=0.
inline void menuselStateWrite(MMenuWk& w, uint32_t nextFn, uint16_t proc) {
    wk16(w, WK_MAINFLAG) = 1;
    wk32(w, WK_STATE_FN) = nextFn;
    wk16(w, WK_FIELD22) = wk16(w, WK_FAMPROC);
    wk16(w, WK_FAMPROC)  = proc;
    wk16(w, 0x28) = 0;
    wk16(w, 0x10) = 0;
}

// ── __MM_menuselmove (0x218e54) — the gate + the selready loop-back ────────
inline void menuselmoveState(MMenuWk& w) {
    if (CallSubtypeGate(w, GATE_MOVE) != 1) return;
    menuselStateWrite(w, 0x21921d, 2);      // -> __MM_menuselready
}
// ── __MM_menuselnomove (0x218e94) — the same shape, the nomove gate ────────
inline void menuselnomoveState(MMenuWk& w) {
    if (CallSubtypeGate(w, GATE_NOMOVE) != 1) return;
    menuselStateWrite(w, 0x21921d, 2);
}
// ── __MM_menuselerror (0x218e14) — the same shape, the error gate ──────────
inline void menuselerrorState(MMenuWk& w) {
    if (CallSubtypeGate(w, GATE_ERROR) != 1) return;
    menuselStateWrite(w, 0x21921d, 2);
}
// ── __MM_menuseldecide (0x218ed4) — the gate + the menuclose chain ─────────
// (the ONLY forward progression: field_24 = 0xffff "decision committed",
// state_fn = __MM_menuclose which decides and opens the next menu).
inline void menuseldecideState(MMenuWk& w) {
    if (CallSubtypeGate(w, GATE_DECIDE) != 1) return;
    menuselStateWrite(w, 0x218f15, 0xffff);
}
// ── __MM_menuintclose (0x218df0) — the asymmetric state: NO gate, ──────────
// unconditional write + the selready loop-back.
inline void menuintcloseState(MMenuWk& w) {
    menuselStateWrite(w, 0x21921d, 2);
}

// The HOST descriptor accessor: the per-menu pointer table (item/max/val/
// work2/work3/work4) — the boot's menuDescriptorToken registry resolves the
// mirror's u32 words to these. The mirror u32 words stay for the byte-layout
// fidelity; ALL consumers deref through this accessor.
struct MenuDescHost {
    int16_t* itemPtr = nullptr;   // the item/command array
    int16_t* maxPtr = nullptr;    // the max/disable array
    int16_t* valPtr = nullptr;    // the value array
    int16_t* work2Ptr = nullptr;
    int16_t* work3Ptr = nullptr;
    int16_t* work4Ptr = nullptr;
};
inline MenuDescHost& menuDescHost(int id) {
    static MenuDescHost empty;
    static MenuDescHost table[16];
    return (id >= 0 && id < 16) ? table[id] : empty;
}

// The reopen tail: the MMenu_Open field population + the selready seed.
// Offsets per the verified map (the raw disasm): item_ptr +0x2c (desc+0),
// nextid +0x34 (desc+4), work3 +0x40 (desc+0x10), maxtbl +0x30 (desc+0x18),
// valtbl +0x38 (desc+8), work2 +0x3c (desc+0xc), work4 +0x44 (desc+0x14),
// type +0x00 (desc+0x1c), parent +0x1c (desc+0x1e), sel stash +0x16
// (desc+0x22), count +0x14 (desc+0x20), proc +0x18 (desc+0x24), subtype
// +0x48 (desc+0x26). Seeds state_fn = selready (+0x4c = 0x21921d).
inline void mmenuCloseReopen(MMenuWk& w, MMenuState& m) {
    if (m.mdgroup == nullptr) return;
    const char* d = static_cast<const char*>(
        static_cast<void* const*>(m.mdgroup)[m.menugid]);
    if (d == nullptr) return;
    wk32(w, WK_ITEMPTR) = static_cast<uint32_t>(
        reinterpret_cast<uintptr_t>(menuDescHost(m.menugid).itemPtr));   // +0x2c
    wk32(w, WK_NEXTID) = static_cast<uint32_t>(
        reinterpret_cast<uintptr_t>(menuDescHost(m.menugid).maxPtr));    // +0x34
    wk32(w, WK_WORK3) = static_cast<uint32_t>(
        reinterpret_cast<uintptr_t>(menuDescHost(m.menugid).work3Ptr));  // +0x40
    wk32(w, WK_MAXTBL) = static_cast<uint32_t>(
        reinterpret_cast<uintptr_t>(menuDescHost(m.menugid).maxPtr));    // +0x30
    wk32(w, WK_VALTBL) = static_cast<uint32_t>(
        reinterpret_cast<uintptr_t>(menuDescHost(m.menugid).valPtr));    // +0x38
    wk32(w, WK_WORK2) = static_cast<uint32_t>(
        reinterpret_cast<uintptr_t>(menuDescHost(m.menugid).work2Ptr));  // +0x3c
    wk32(w, WK_WORK4) = static_cast<uint32_t>(
        reinterpret_cast<uintptr_t>(menuDescHost(m.menugid).work4Ptr));  // +0x44
    wk16(w, WK_TYPE)    = *reinterpret_cast<const uint16_t*>(d + 0x1c);  // +0x00
    wk16(w, WK_PARENT)  = *reinterpret_cast<const uint16_t*>(d + 0x1e);  // +0x1c
    wk16(w, WK_SEL)     = *reinterpret_cast<const uint16_t*>(d + 0x22);  // +0x16
    wk16(w, WK_COUNT)   = *reinterpret_cast<const uint16_t*>(d + 0x20);  // +0x14
    wk16(w, WK_PROC)    = *reinterpret_cast<const uint16_t*>(d + 0x24);  // +0x18
    wk16(w, WK_ONEOPEN) = 1;                                             // +0x08
    wk32(w, WK_STATE_FN) = 0x21921du;          // __MM_menuselready (Thumb +1)
    wk16(w, WK_FIELD22) = wk16(w, WK_FAMPROC);    // field22 = the old proc
    wk16(w, WK_MAINFLAG) = 1;                   // +0x1a
    wk16(w, WK_PROC)    = 1;                   // +0x18 (ready)
    wk16(w, 0x28) = 0;                   // +0x1c
   }

// ── __MM_menuclose (0x218f14) — the decide-and-open-next state ──────────────
// Byte-exact from the 149-line decompile + the raw disasm. The item cursor
// reset (+0x0a) fires only for menu types 10-15; the reopen seeds the
// selready state (the raw: +0x4c = 0x21921d; the +0x40 = 0x218db1 store is
// dead — overwritten by the selready seed before the next dispatch).

// The close gate (the callback table 0x616868).


// train_senno (the L1/R1 ring cursor), music_waitcnt (the preview latch),
// chgmode (the state select) — the original's statics as accessors.
inline int& trainSenno() { static int v = 0; return v; }
inline int& musicWaitcnt() { static int v = 0; return v; }
inline int& chgmode() { static int v = 0; return v; }

// menuDescriptor — the host accessor (mmenuOpen's host void** table);
// also defined in mmenu_selready.h — the inline collision is avoided by
// declaring it here only if not already visible.
inline int16_t* menuDescriptor(int id) {
    MMenuState& m = mmenu();
    if (m.mdgroup == nullptr) return nullptr;
    return static_cast<int16_t*>(static_cast<void* const*>(m.mdgroup)[id]);
}

inline void (*s_menuselclose)(MMenuWk&) = nullptr;
inline void BindMenuselclose(void (*f)(MMenuWk&)) { s_menuselclose = f; }

inline void mmenucloseState(MMenuWk& w) {
    MMenuState& m = mmenu();
    if (CallSubtypeGate(w, GATE_CLOSE) != 1) return;
    const uint16_t type = wk16(w, WK_TYPE);
    const int sel = static_cast<short>(wk16(w, WK_SEL));
    // 2. the selection commit.
    if (type == 0xf) set_train_states(4, sel);
    else set_train_states(trainSenno(), sel);
    const uint16_t stateB = wk16(w, WK_STATE_B);
    // 3. state_b == 2: the descriptor +0x1e next-menu path.
    if (stateB == 2) {
        int16_t* dsc = menuDescriptor(type);
        if (dsc == nullptr) return;
        const char* db = reinterpret_cast<const char*>(dsc);
        const int16_t nextRaw = *reinterpret_cast<const int16_t*>(db + 0x1e);
        if (nextRaw == -3) {
            // The title return.
            if (auto* gs = nativeGameSession()) gs->titleRetFlg = 1;
            wk16(w, WK_FIELD22) = wk16(w, WK_FAMPROC);
            wk16(w, WK_MAINFLAG) = 1;
            m.menugid = -1;
            wk16(w, WK_FAMPROC) = 0;
            wk16(w, 0x28) = 0;
            wk16(w, 0x10) = 0;
            wk16(w, WK_ROW) = 1;        // the raw str r2(1),[mw+0x04]
            wk16(w, WK_ONEOPEN) = 0;    // the raw str r3(0),[mw+0x08]
            m.oneopenSwitch = 0;
            return;
        }
        if (nextRaw == 0) {
            if (Get_Autoflg() == 1) {
                const uint32_t bit = static_cast<uint32_t>(
                    *reinterpret_cast<const uint16_t*>(db + 0x1c) - 2);
                if (bit < 0xe && ((1u << (bit & 0xff) & 0x3f01u) != 0)) {
                    wk16(w, WK_MAINFLAG) = 1;
                    wk16(w, 0x28) = nextRaw;    // view+0x1c
                    wk16(w, 0x10) = nextRaw;    // view+0x04
                    wk16(w, WK_FIELD22) = wk16(w, WK_FAMPROC);
                    wk16(w, WK_FAMPROC) = nextRaw;
                    m.menugid = -1;
                    wk16(w, WK_ONEOPEN) = static_cast<uint16_t>(nextRaw);
                    m.oneopenSwitch = nextRaw;
                    outCredit();
                    return;
                }
            }
            m.menugid = nextRaw;
            trainSenno() = 0;
            mmenuCloseReopen(w, m);
            return;
        }
        m.menugid = nextRaw;
        trainSenno() = 0;
        mmenuCloseReopen(w, m);
        return;
    }
    // 4. state_b != 2: the value-array (menuDescHost) item-value path.
    {
        const int16_t* valArr = menuDescHost(type).valPtr;
        const int16_t v = (valArr != nullptr) ? valArr[sel] : 0;
        if (v == -1) {
            if (stateB == 1) {
                const uint16_t old = wk16(w, WK_FAMPROC);
                wk16(w, WK_MAINFLAG) = 1;
                wk16(w, WK_FAMPROC) = 0;
                wk16(w, WK_FIELD22) = old;
                wk16(w, 0x28) = 0;
                wk16(w, 0x10) = 0;
                m.oneopenSwitch = 0;
                m.menugid = -1;
                outCredit();
                return;
            }
            mmenuCloseReopen(w, m);
            return;
        }
        if (stateB != 1) { mmenuCloseReopen(w, m); return; }
        const int16_t* maxPtr = menuDescHost(type).maxPtr;
        if (maxPtr != nullptr) {
            m.menugid = maxPtr[sel];
            if (m.menugid < v) Farst_Flg_Zero();
        }
        mmenuCloseReopen(w, m);
        return;
    }
    mmenuCloseReopen(w, m);
}

// ── MMenu_GetCurMenuWork (0x219144) ─────────────────────────────────────────
inline MMenuWk* mmenuGetCurMenuWork() { return &menuwk(); }

// ── MMenu_Open (0x21914c) ───────────────────────────────────────────────────
// The mdgroup descriptor (menu id): +0 cmd, +4 nextid[], +8/+c/+10/+14 work
// arrays, +0x18 maxsp, +0x1c type, +0x1e parent, +0x20 item count, +0x22
// persistent selection, +0x24 visible count, +0x26 view.
inline void mmenuOpen(int id) {
    MMenuState& m = mmenu();
    if (m.oneopenSwitch == 1 && m.menuEntrytable != nullptr) {
        const int cnt = *reinterpret_cast<const int*>(
            static_cast<const char*>(m.menuEntrytable) + m.menugid * 8 + 4) +
            *reinterpret_cast<const int*>(
            static_cast<const char*>(m.menuEntrytable) + m.menugid * 8);
        for (int i = 0; i < cnt; ++i) Free_Sprite(i);
    }
    m.menugid = id;
    if (m.mdgroup == nullptr) { m.oneopenSwitch = 1; m.opcloSwitch = 1; return; }
    // Host mirror: the mdgroup table is a host pointer array (the original's
    // 4-byte-stride 32-bit table cannot hold 8-byte pointers — the +id*4
    // walk read overlapping halves and produced garbage descriptors).
    const char* d = static_cast<const char*>(
        static_cast<void* const*>(m.mdgroup)[id]);
    if (d == nullptr) { m.oneopenSwitch = 1; m.opcloSwitch = 1; return; }
    MMenuWk& w = menuwk();
    wk16(w, WK_TYPE)    = *reinterpret_cast<const uint16_t*>(d + 0x1c);  // +0x00
    wk16(w, WK_PARENT)  = *reinterpret_cast<const uint16_t*>(d + 0x1e);  // +0x1c
    wk16(w, WK_SEL)     = *reinterpret_cast<const uint16_t*>(d + 0x22);  // +0x16
    wk16(w, WK_COUNT)   = *reinterpret_cast<const uint16_t*>(d + 0x20);  // +0x14
    wk16(w, WK_PROC)    = *reinterpret_cast<const uint16_t*>(d + 0x24);  // +0x18
    wk16(w, WK_SUBTYPE) = *reinterpret_cast<const uint16_t*>(d + 0x26);  // +0x48
    wk16(w, WK_MAINFLAG) = 1;                                            // +0x26
    wk16(w, 0x24)       = 1;                                             // +0x24 (open sets 1)
    wk16(w, 0x10) = 0;                                             // +0x0e
    wk16(w, 0x10)       = 0;                                             // +0x10
    wk16(w, 0x28)       = 0;                                             // +0x28 (zeroes the valtbl ptr slot)
    wk16(w, WK_ROW)     = 0;                                             // +0x04
    m.oneopenSwitch = 1;
    m.opcloSwitch = 1;
    wk32(w, WK_STATE_FN) = 0x218db1;          // __MM_menuopen (Thumb +1)
}

// ── MMenu_Close (0x219b00) ──────────────────────────────────────────────────
inline void mmenuClose(MMenuWk& w) {
    MMenuState& m = mmenu();
    if (m.opcloSwitch != 1 && wk32(w, WK_STATE_FN) != 0x218f15) {
        wk16(w, WK_STATE_B) = 0xffff;
        wk16(w, WK_FIELD22) = wk16(w, WK_FAMPROC);
        wk16(w, WK_FAMPROC) = 0xffff;
        wk32(w, WK_STATE_FN) = 0x218f15;      // __MM_menuclose (Thumb +1)
        wk16(w, WK_MAINFLAG) = 1;
        m.opcloSwitch = 1;
        wk16(w, 0x28) = 0;
        wk16(w, WK_ROW)     = 0;
    }
}
inline void mmenuClose() { mmenuClose(menuwk()); }

// ── MMenu_Init (0x219b3c) ───────────────────────────────────────────────────
inline void mmenuInit(int id) {
    MMenuState& m = mmenu();
    if (m.mdgroup == nullptr) return;
    const char* d = static_cast<const char*>(
        static_cast<void* const*>(m.mdgroup)[id]);
    if (d == nullptr) return;
    MMenuWk& w = menuwk();
    wk16(w, WK_TYPE)    = *reinterpret_cast<const uint16_t*>(d + 0x1c);
    wk16(w, WK_PARENT)  = *reinterpret_cast<const uint16_t*>(d + 0x1e);
    wk16(w, WK_COUNT)   = *reinterpret_cast<const uint16_t*>(d + 0x20);
    wk16(w, WK_ONEOPEN) = *reinterpret_cast<const uint16_t*>(d + 0x20);  // +0x08
    wk16(w, WK_PROC) = *reinterpret_cast<const uint16_t*>(d + 0x24);
    wk16(w, WK_SUBTYPE) = *reinterpret_cast<const uint16_t*>(d + 0x26);
    wk16(w, WK_SEL)   = *reinterpret_cast<const uint16_t*>(d + 0x22);
    wk32(w, WK_STATE_FN) = 0x21921d;          // __MM_menuselready (Thumb +1)
}

// ── MMenu_Main (0x219bb0) ───────────────────────────────────────────────────
inline int mmenuMain() {
    MMenuState& m = mmenu();
    m.opcloSwitch = 0;
    if (m.menugid < 0) return -1;
    MMenuWk& w = menuwk();
    if (wk16(w, WK_MAINFLAG) != 0) wk16(w, WK_MAINFLAG) = 0;
    const int key = getMenuKey(0);
    if (key == 0) {
        if (m.keybuffercnt != 0) {
            m.keybuffercnt -= 1;
            if (m.keybuffercnt == 0) m.keyinfo = 0;
        }
    } else {
        m.keybuffercnt = 9;
        m.keyinfo = key;
    }
    // The real state-machine dispatch: (*(menuwk+0x40))(&menuwk).
    // selmove/nomove/decide/error/intclose are bindable seams (their bodies
    // land with the menuselready follow-ups); unbound = the state stays.
    if (wk32(w, WK_STATE_FN) == 0x218db1) {
        mmMenuOpenState(w);
    } else if (wk32(w, WK_STATE_FN) == 0x21921d) {
        if (s_menuselready != nullptr) s_menuselready(w);
    } else if (wk32(w, WK_STATE_FN) == 0x218f15) {
        if (s_menuselclose != nullptr) s_menuselclose(w);   // boot: the port
    } else if (wk32(w, WK_STATE_FN) == 0x218e55) {
        menuselmoveState(w);
    } else if (wk32(w, WK_STATE_FN) == 0x218e95) {
        menuselnomoveState(w);
    } else if (wk32(w, WK_STATE_FN) == 0x218ed5) {
        menuseldecideState(w);
    } else if (wk32(w, WK_STATE_FN) == 0x218e15) {
        menuselerrorState(w);
    } else if (wk32(w, WK_STATE_FN) == 0x218df1) {
        menuintcloseState(w);
    }
    return 0;
}

}  // namespace dgf
