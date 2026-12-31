#pragma once
// ── procModelMenu (0x1fa964) — 3D train-model turntable inspector ───────────
//
// Byte-exact port of the Train Gallery/Encyclopedia hub's "Model" tab viewer
// (Thumb-2, 417 instructions / 283 decompile lines; sibling of procPhotoMenu
// and procIntroMenu in the gallery-hub family). Decompiled from Ghidra
// program "dgf" 2026-08-30; the decompile is ground truth.
//
// Sole caller: MenuTask @ 0x1ef81c (call site 0x1ef8b8). The 3D train model
// itself never passes through here — it lives in the two train slots
// (checkTrainReady(0/1), freed via freeTrainModel) and is driven per frame
// by procLibTrainModel() (0x1f77cd, the turntable frame driver: a
// changeBriTrain1Frm loop over getTrainSys(1) slots — landed [REVISIT] (reviewed 2026-09-12) stub
// in native_ports.h; the rotation math belongs to that port, not this one).
//
// Flow (decompile-verified):
//   state 0 -> return immediately (BEFORE the controller check).
//   con_check_no pad swap: when getIsDencon() differs from the cached value,
//     re-issue entryMenuPadPut(0x12) for dencon 0/1, (0x13) for 2/3/4.
//   procLibTrainModel() every frame.
//   state 1: Position_Set(at[0], at[1]); state = 2 (the fade-in opener; the
//     command-2 cycle tail jumps INTO this block — decompile label
//     switchD_001fa9b4_caseD_1 — so a "next" cycle re-runs the fade-in while
//     a "prev" cycle stays in state 3; verified in both decompile and brief).
//   state 2: selection-highlight pulse (only when latch != 1 && count > 0;
//     alpha = proc_time*0x6000000) THEN the black backdrop via entryFastBox1
//     (alpha = (0x14-proc_time)*0x6000000), then the shared tail:
//     proc_time++; if (0x14 < proc_time) { state = 3; proc_time = 0; }.
//   state 3: gate — checkTrainReady(0) != 1 || checkTrainReady(1) != 1
//     returns with NO state change (two-slot asset gate). Then
//     Model_Keyproc[getIsDencon()]() and dispatch:
//       1: menuSe(2); sparse BACKWARD scan of _T_train_model (wrap at -1 to
//          0x2b, break on wrap); freeTrainModel(0)+(1); set_init_uflg(idx+1);
//          Free_Attach(model_attach, at[4]); Entry_ModelMenuSprite(0);
//          Position_Set(at[0], at[1]); stays in state 3.
//       2: same forward (wrap at 0x2b to 0), then jumps into the state-1
//          block → Position_Set(at[0], at[1]); state = 2.
//       5: close-up toggle. latch != 0 (release): latch = 0; if sub == 1
//          { sub = 0; state = 9; } initMenuPadPut(); re-issue the pad prompt
//          per dencon; return. latch == 0 (press): latch = 1; if sub == 0
//          { sub = 1; state = 10; } cancelMenuPadPut().
//       7: menuSe(3); set_introphoto_init(idx); Position_Set(at[2], at[3]);
//          exitReason = 1; state = 6; cancelMenuPadPut().
//       8: menuSe(2); same but exitReason = 2.
//   state 6: exit fade — backdrop alpha = proc_time*0x6000000 (grows), THEN
//     the pulse (guarded, alpha = (0x14-proc_time)*0x6000000, shrinks), then
//     proc_time++; if (0x13 < proc_time) { proc_time = 0; state = 8;
//     freeTrainModel(0); freeTrainModel(1); }.
//   state 9: return fade — pulse only (alpha = proc_time*0x6000000, NO
//     backdrop); if (proc_time + 1 < 0x14) { proc_time++; return; } else
//     state = 3; proc_time = 0 (transition at proc_time >= 0x13 — the brief
//     said >= 0x14; the decompile's `proc_time + 1 < 0x14` is ground truth).
//   state 10: open fade — pulse only (alpha = (0x14-proc_time)*0x6000000,
//     NO backdrop), then the shared tail (same as state 2).
//
// Brief-vs-decompile discrepancies (decompile followed):
//   * _regpoly offsets: the brief lists "+0x14 alpha / +0x1c 0xf0 /
//     +0x28,+0x3c 0x1b8 / +0x24,+0x38 600". The decompile's memset+stores
//     (base = &local_6c, 0x4c bytes) put them at +0x00 0x1000, +0x04 0xf0,
//     +0x10/+0x1c/+0x28/+0x34 alpha (FOUR copies), +0x14/+0x2c 600,
//     +0x24/+0x30 0x1b8.
//   * state 9 transition threshold (see above).
//
// Seams (ps2-sdk / unported callees — bindable function pointers, the
// train_seams.h pattern; production binds them where the pad-prompt and
// polygon primitives land):
//   entryMenuPadPut / initMenuPadPut / cancelMenuPadPut — zero defs in src/.
//   entryFastBox1 — PS2 prim; no direct port (hideScreen 0x1e83a9 documents
//     the no-op sibling); the sink receives the raw 0x4c-byte _regpoly.
//   Model_Keyproc[dencon] — the per-controller key-dispatch fn-ptr table.
// Landed callees are called directly: menuSe (sound.h), getIsDencon,
// checkTrainReady, freeTrainModel, set_init_uflg, set_introphoto_init,
// Position_Set, Paint_Color, Free_Attach, procLibTrainModel [REVISIT (reviewed 2026-09-12: procLibTrainModel 0x1f77cd confirmed) stub],
// Entry_ModelMenuSprite [REVISIT (reviewed 2026-09-12: Entry_ModelMenuSprite 0x1fa6dd confirmed) stub] (all native_ports.h).

#include <cstdint>
#include <cstddef>
#include <cstring>

namespace dgf {

// Landed callees (native_ports.h — included before this header per contract).
inline void procLibTrainModel();          // 0x1f77cd [REVISIT] (reviewed 2026-09-12) turntable frames
inline int  Entry_ModelMenuSprite(int);   // 0x1fa6dd [REVISIT] (reviewed 2026-09-12) stub, returns 0

// ── Bindable seams ──────────────────────────────────────────────────────────
using MenuPadPutFn    = void (*)(int);
using MenuPadPut0Fn   = void (*)();
using EntryFastBox1Fn = void (*)(void* win, const void* regpoly);
using ModelKeyprocFn  = int (*)();

inline MenuPadPutFn    s_entryMenuPadPut   = nullptr;  // 0x12/0x13 skin
inline MenuPadPut0Fn   s_initMenuPadPut    = nullptr;
inline MenuPadPut0Fn   s_modelPadCancel  = nullptr;
inline EntryFastBox1Fn s_entryFastBox1     = nullptr;
inline ModelKeyprocFn  s_Model_Keyproc[5]  = {};       // indexed by dencon

inline void BindEntryMenuPadPut(MenuPadPutFn f)    { s_entryMenuPadPut = f; }
inline void BindInitMenuPadPut(MenuPadPut0Fn f)    { s_initMenuPadPut = f; }
inline void BindModelPadCancel(MenuPadPut0Fn f)  { s_modelPadCancel = f; }
inline void BindEntryFastBox1(EntryFastBox1Fn f)   { s_entryFastBox1 = f; }
inline void BindModelKeyproc(int slot, ModelKeyprocFn f) { s_Model_Keyproc[slot] = f; }

// The 0x4c-byte _regpoly record entryFastBox1 consumes (a stack block in the
// original). Word map per the decompile memset+stores (RegPoly w[i] = +i*4):
//   w[0]=0x1000 flag; w[1]=0xf0; w[4]/w[7]/w[10]/w[13]=fade alpha copies;
//   w[5]/w[11]=600; w[9]/w[12]=0x1b8; everything else 0.
struct RegPoly { uint32_t w[19]; };
static_assert(sizeof(RegPoly) == 0x4c, "regpoly must be 0x4c bytes");

// ── State mirrors ───────────────────────────────────────────────────────────
// model_states @ 0x6df304 (5-word block) + the two function-local statics
// (proc_time @ 0x6df31c, con_check_no @ 0x6df318 — both .bss, init 0) + the
// raw environment globals the body reads. GameState fold candidates (for a
// later pass): all of the below — none exist in GameState today.
struct ModelMenuState {
    // model_states @ 0x6df304
    int state = 0;        // +0x00: 0 off, 1 layout, 2 fade-in, 3 active nav,
                          //        6 exit fade, 8 post-fade, 9 return fade,
                          //        10 close-up open fade
    int sub = 0;          // +0x04: close-up substate (0 full, 1 turntable)
    int latch = 0;        // +0x08: command-5 latch
    int exitReason = 0;   // +0x0c: 1 = cancel menuSe(3), 2 = decide menuSe(2)
    int index = 0;        // +0x10: current model index 0..0x2b (44)
    // function-local statics
    int procTime = 0;     // procModelMenu()::proc_time @ 0x6df31c
    int conCheckNo = 0;   // con_check_no @ 0x6df318 (last-seen controller type)
    // environment globals (raw pointers in the original)
    void* model_attach = nullptr;          // _commandattach (Position_Set/Free_Attach)
    const int* TP_model_at = nullptr;      // 0x6df2fc layout table (>= 5 ints)
    const uint8_t* TP_model_sp = nullptr;  // 0x6df300 sprite table, 0x18 stride, +0x14 type
    const int* T_train_model = nullptr;    // int[44] "has 3D model" flags (sparse)
    const uint8_t* T_color_modelsel = nullptr; // per-type RGB ramp (+0/+4/+8 of type*0x10)
    void** spriteHandles = nullptr;        // DAT_006df274 (+4 stride; loop reads [i+1])
    int spriteCount = 0;                   // DAT_006df2f8
};

// The selection-highlight pulse shared by states 2/6/9/10 (identical loop in
// the decompile, differing only in the OR'd alpha). Paints handle[i+1]'s
// sortsprite (+0x18) with the per-type ramp colour | alpha.
inline void modelMenuPaintPulse(const ModelMenuState& st, uint32_t alpha) {
    for (int i = 0; i < st.spriteCount; ++i) {
        const int t = *reinterpret_cast<const int*>(st.TP_model_sp + i * 0x18 + 0x14) * 0x10;
        const uint32_t col =
            (static_cast<uint32_t>(*reinterpret_cast<const int*>(st.T_color_modelsel + t + 8)) << 0x10) |
            (static_cast<uint32_t>(*reinterpret_cast<const int*>(st.T_color_modelsel + t + 4)) << 8) |
            (*reinterpret_cast<const uint32_t*>(st.T_color_modelsel + t)) | alpha;
        Paint_Color(static_cast<unsigned char*>(st.spriteHandles[i + 1]) + 0x18, col);
    }
}

// Builds the 0x4c-byte entryFastBox1 record (decompile store order preserved).
inline void modelMenuFillRegPoly(RegPoly& r, uint32_t alpha) {
    std::memset(&r, 0, sizeof(r));
    r.w[0] = 0x1000;
    r.w[4] = alpha;
    r.w[1] = 0xf0;
    r.w[9] = 0x1b8;
    r.w[12] = 0x1b8;
    r.w[5] = 600;
    r.w[11] = 600;
    r.w[7] = alpha;
    r.w[10] = alpha;
    r.w[13] = alpha;
}

// ── procModelMenu (0x1fa964) ────────────────────────────────────────────────
inline int procModelMenu(GameState& s, ModelMenuState& st) {
    (void)s;  // GameState-bound callees resolve nativeGameSession() themselves
    if (st.state == 0) {
        return 0;
    }
    const int dencon = getIsDencon();
    if (dencon != st.conCheckNo) {
        st.conCheckNo = dencon;
        switch (dencon) {
        case 0:
        case 1:
            if (s_entryMenuPadPut) s_entryMenuPadPut(0x12);
            break;
        case 2:
        case 3:
        case 4:
            if (s_entryMenuPadPut) s_entryMenuPadPut(0x13);
            break;
        }
    }
    procLibTrainModel();

    switch (st.state) {
    case 1:
        // switchD_001fa9b4_caseD_1 — the command-2 cycle tail jumps here too.
        Position_Set(st.model_attach, st.TP_model_at[0], st.TP_model_at[1]);
        st.state = 2;
        break;
    case 2: {
        if (st.latch != 1 && 0 < st.spriteCount) {
            const uint32_t alpha = static_cast<uint32_t>(st.procTime) * 0x6000000u;
            modelMenuPaintPulse(st, alpha);
        }
        RegPoly rec;
        modelMenuFillRegPoly(rec, static_cast<uint32_t>(0x14 - st.procTime) * 0x6000000u);
        if (s_entryFastBox1) s_entryFastBox1(nullptr, &rec);
        // joined_r0x001fabec (shared tail with state 10)
        st.procTime = st.procTime + 1;
        if (0x14 < st.procTime) {
            st.state = 3;
            st.procTime = 0;
        }
        break;
    }
    case 3: {
        if (checkTrainReady(0) != 1) {
            return 0;
        }
        if (checkTrainReady(1) != 1) {
            return 0;
        }
        const int den = getIsDencon();
        ModelKeyprocFn kp = (den >= 0 && den < 5) ? s_Model_Keyproc[den] : nullptr;
        const int cmd = kp ? kp() : 0;  // unbound table = no command (UB in the original)
        switch (cmd) {
        case 1: {
            menuSe(2);
            do {
                st.index = st.index - 1;
                if (st.index < 0) {
                    st.index = 0x2b;
                    break;
                }
            } while (st.T_train_model[st.index] == 0);
            freeTrainModel(0);
            freeTrainModel(1);
            set_init_uflg(st.index + 1);
            Free_Attach(st.model_attach, st.TP_model_at[4]);
            Entry_ModelMenuSprite(0);
            Position_Set(st.model_attach, st.TP_model_at[0], st.TP_model_at[1]);
            break;
        }
        case 2: {
            menuSe(2);
            do {
                st.index = st.index + 1;
                if (0x2b < st.index) {
                    st.index = 0;
                    break;
                }
            } while (st.T_train_model[st.index] == 0);
            freeTrainModel(0);
            freeTrainModel(1);
            set_init_uflg(st.index + 1);
            Free_Attach(st.model_attach, st.TP_model_at[4]);
            Entry_ModelMenuSprite(0);
            // goto switchD_001fa9b4_caseD_1: the state-1 block.
            Position_Set(st.model_attach, st.TP_model_at[0], st.TP_model_at[1]);
            st.state = 2;
            break;
        }
        case 5: {
            if (st.latch != 0) {
                int nextState = st.sub;
                if (st.sub == 1) {
                    nextState = 9;
                }
                st.latch = 0;
                if (st.sub == 1) {
                    st.sub = 0;
                    st.state = nextState;
                }
                if (s_initMenuPadPut) s_initMenuPadPut();
                const int d = getIsDencon();
                switch (d) {
                case 0:
                case 1:
                    if (s_entryMenuPadPut) s_entryMenuPadPut(0x12);
                    return 0;
                case 2:
                case 3:
                case 4:
                    if (s_entryMenuPadPut) s_entryMenuPadPut(0x13);
                    return 0;
                default:
                    return 0;
                }
            }
            st.latch = 1;
            if (st.sub == 0) {
                st.sub = 1;
                st.state = 10;
            }
            // LAB_001fadfe (shared with case 7's tail)
            if (s_modelPadCancel) s_modelPadCancel();
            break;
        }
        case 7:
            menuSe(3);
            set_introphoto_init(st.index);
            Position_Set(st.model_attach, st.TP_model_at[2], st.TP_model_at[3]);
            st.exitReason = 1;
            st.state = 6;
            // falls into LAB_001fadfe in the original
            if (s_modelPadCancel) s_modelPadCancel();
            break;
        case 8:
            menuSe(2);
            set_introphoto_init(st.index);
            Position_Set(st.model_attach, st.TP_model_at[2], st.TP_model_at[3]);
            st.exitReason = 2;
            st.state = 6;
            if (s_modelPadCancel) s_modelPadCancel();
            break;
        default:
            break;
        }
        break;
    }
    case 6: {
        RegPoly rec;
        modelMenuFillRegPoly(rec, static_cast<uint32_t>(st.procTime) * 0x6000000u);
        if (s_entryFastBox1) s_entryFastBox1(nullptr, &rec);
        if (st.latch != 1 && 0 < st.spriteCount) {
            const uint32_t alpha = static_cast<uint32_t>(0x14 - st.procTime) * 0x6000000u;
            modelMenuPaintPulse(st, alpha);
        }
        st.procTime = st.procTime + 1;
        if (0x13 < st.procTime) {
            st.procTime = 0;
            st.state = 8;
            freeTrainModel(0);
            freeTrainModel(1);
        }
        break;
    }
    case 9: {
        if (0 < st.spriteCount) {
            const uint32_t alpha = static_cast<uint32_t>(st.procTime) * 0x6000000u;
            modelMenuPaintPulse(st, alpha);
        }
        if (st.procTime + 1 < 0x14) {
            st.procTime = st.procTime + 1;
            return 0;
        }
        // LAB_001fab5e
        st.state = 3;
        st.procTime = 0;
        break;
    }
    case 10: {
        if (0 < st.spriteCount) {
            const uint32_t alpha = static_cast<uint32_t>(0x14 - st.procTime) * 0x6000000u;
            modelMenuPaintPulse(st, alpha);
        }
        // joined_r0x001fabec (shared tail with state 2)
        st.procTime = st.procTime + 1;
        if (0x14 < st.procTime) {
            st.state = 3;
            st.procTime = 0;
        }
        break;
    }
    default:
        break;
    }
    return 0;
}

}  // namespace dgf
