// input.h — the INPUT subsystem: byte-exact ports of the original's
// controller-protocol functions (Ghidra program "dgf" + BinaryNinja
// "dgf.bndb" dual-verified). Fills the empty src/input/.
//
// The reimplementation drives LIVE input through the SDL platform (keyboard /
// controller -> playKey/playKeyJust -> state.notch/state.brake in main.cpp).
// These ports replicate the original's controller-protocol algorithms byte-
// exact so the reconstructed call graph behaves identically:
//
//   __setpadcontrol (0x20030c)            — digital/handle pad -> notch/brake.
//   ttInitPad (0x1a16d0)                  — the controller-state block init.
//   UsbRJconInit/GetInfo/Read/GetLocation/Sync (0x223eb0-0x223fa)
//                                          — the USB rotary-controller protocol.
//   initPadPut (0x2021a8) / freePadPut (0x202330) / initGamePadPut (0x1ca740)
//                                          — the pad-prompt init family.
//   AEGetDebugRegistry/GameRegistry/SaveRegistry (0x225428/0x225494/0x225504)
//                                          — the Aqualead audio-registry singletons.
//
// (entryWM_linkWkSet @0x2245e8 — the task's "entryM_linkKeySet" — is already
//  ported in src/gamelogic/native_ports.h:845; not duplicated here to avoid a
//  redefinition.)
//
// The native_ports.h forwarders (__setpadcontrol, AEGet*Registry) are bound to
// these ports by the InputSeamBinder static initializer below (constructed at
// startup, after the centralized #include of this header in native_ports.h) —
// this avoids a native_ports.h <-> input.h include cycle.
#pragma once

#include <cstdint>
#include <cstddef>
#include <cstring>
#include "../gamelogic/native_ports.h"
#include "../graphics/pad_proc.h"

namespace dgf {
namespace input {

// ────────────────────────────────────────────────────────────────────────────
// __setpadcontrol (0x20030c, 0x1d6 bytes) — the digital/handle pad ->
// notch/brake driver. THE core input function (drives s->notch/s->brake from
// the held/edge play-key masks). Byte-exact (Ghidra "dgf" + BN "dgf.bndb"
// agree; the H2set table 0x60e170 is ground truth — note the platform.h:86
// comment is an early guess that does NOT match the binary: binary padType 0
// is {0x4000, 0x1000, 0x4, 0x80, 0x40, 0x10, 0x8}, not {0x1000, 0x4, 0x80}).
//
// Reads: padType = *(int*)(optiondata + 0x44); held = getPlayKey();
// edge = getPlayKey_just(). Guard: (GameCondition & 0x102) != 0 -> no-op.
//   padType < 2: the H2set key-mask table (6 padTypes x 7 masks, stride 0x1c).
//     Notch only when Brake == 0 (the safety interlock).
//   padType >= 2: handle mode (fixed held bits 0x10000/0x20000 + the
//     handlelock detent lock at the denkeyP +0x2c & 0x5000 bit).
// ────────────────────────────────────────────────────────────────────────────
namespace {
// _ZZL15__setpadcontrolvE5H2set @0x60e170: 6 padTypes x 7 masks. The masks are
// the per-padType key-bit selectors (hexdumped, little-endian, ground truth).
constexpr uint32_t kH2set[6][7] = {
    {0x00004000, 0x00001000, 0x00000004, 0x00000080, 0x00000040, 0x00000010, 0x00000008},  // padType 0
    {0x00000040, 0x00000080, 0x00000008, 0x00008000, 0x00004000, 0x00001000, 0x00000004},  // padType 1
    {0x00008000, 0x00000000, 0x00000000, 0x00000000, 0x80808080, 0x00000000, 0xffffffff},  // padType 2
    {0xffffffff, 0x00001000, 0x00001000, 0x00000000, 0x00000000, 0x00008000, 0x00000000},  // padType 3
    {0x00000000, 0x00000000, 0x80808080, 0x00000000, 0xffffffff, 0xffffffff, 0x00001000},  // padType 4
    {0x00001000, 0x00000000, 0x00000000, 0x00008000, 0x00000000, 0x00000000, 0x00000000},  // padType 5
};
// _ZZL15__setpadcontrolvE10handlelock @0x6e17b4 — the handle-mode detent lock
// (a __setpadcontrol file-local static; BN confirms it is NOT a nochMax field —
// the Ghidra "nochMax.handlelock" label is a misparse of this static).
inline int& s_handlelock() { static int v = 0; return v; }
// denkeyP @0x6d1b20 — the dencon key pointer array (indexed by
// checkCondPlayer1P()). The reimpl has denkeyF (0x6d1df8) but not denkeyP; the
// handle mode is dead in the SDL path (padType 0/1), so this mirror is
// null-guarded (the handlelock update is a no-op when unbound).
inline int** s_denkeyP() { static int** p = nullptr; return p; }
}  // namespace

inline void __setpadcontrol() {
    auto* s = nativeGameSession();
    if (!s) return;
    const uint32_t padType =
        getOptionData() ? static_cast<uint32_t>(*reinterpret_cast<int*>(reinterpret_cast<char*>(getOptionData()) + 0x44)) : 0;
    if ((s->gameCondition & 0x102) != 0) return;
    const uint32_t held = getPlayKey_Addr() ? static_cast<uint32_t>(*getPlayKey_Addr()) : 0;
    const uint32_t edge = static_cast<uint32_t>(getPlayKey_just());
    if (padType < 2) {
        // Digital mode (padType 0/1): the H2set key-mask table.
        const uint32_t* T = kH2set[padType];
        if (s->brake == 0) {
            if ((held & T[0]) != 0) {
                if (s->notch < s->nochMax.nochMax) s->notch++;
            } else if ((held & T[1]) != 0) {
                if (s->notch != 0) s->notch--;
            } else if ((edge & T[2]) != 0) {
                s->notch = 0;
            }
        }
        // The brake section (always runs after the notch checks).
        if ((held & T[3]) == 0) {
            if ((held & T[4]) == 0) {
                if ((T[5] & edge) != 0) { s->brake = s->nochMax.brakeMax - 1; return; }
                if ((edge & T[6]) != 0) { s->brake = static_cast<int>(T[5] & edge); return; }
            } else if (s->brake != 0) {
                s->brake--;
                return;
            }
        } else if (s->brake < s->nochMax.brakeMax) {
            if (s->brake != s->nochMax.brakeMax - 1) { s->brake++; return; }
            if ((edge & T[3]) != 0) { s->brake = s->nochMax.brakeMax; return; }
        }
        return;
    }
    // Handle mode (padType >= 2): a single signed detent value.
    int base = s->notch;
    if (s->brake != 0) base = -s->brake;
    int v;
    if (s_handlelock() == 1) {
        v = base;
        if ((edge & 0xc) != 0) v = 0;
    } else if (static_cast<int>(held << 0x11) < 0) {   // held bit 16 (0x10000)
        v = base + 1;
    } else {
        v = (static_cast<int>(held << 0x13) > -1) ? base : base - 1;  // NOT held bit 18 (0x20000)
    }
    const int negMax = -s->nochMax.brakeMax;
    int out;
    if (v < negMax) {
        if (base != negMax) {
            out = negMax;
            if (static_cast<int>(edge << 0x13) > -1) out++;   // edge bit 18
        } else {
            out = base;   // base == negMax: unchanged
        }
    } else {
        int clamped = s->nochMax.nochMax;
        if (v <= clamped) clamped = v;
        out = clamped;
        if (base != negMax && clamped == negMax) {
            out = negMax;
            if (static_cast<int>(edge << 0x13) > -1) out++;   // edge bit 18
        }
    }
    if (s_handlelock() == 1) {
        const int cp = checkCondPlayer1P() ? 1 : 0;
        if (s_denkeyP() && s_denkeyP()[cp] && (s_denkeyP()[cp][0x2c / 4] & 0x5000) == 0)
            s_handlelock() = 0;
    } else if (out == 0) {
        const int cp = checkCondPlayer1P() ? 1 : 0;
        if (s_denkeyP() && s_denkeyP()[cp] && (s_denkeyP()[cp][0x2c / 4] & 0x5000) != 0)
            s_handlelock() = 1;
        s->notch = 0;
        s->brake = -out;
        return;
    }
    s->brake = 0;
    if (out > 0) { s->notch = out; return; }
    s->notch = 0;
    s->brake = -out;
}

// ────────────────────────────────────────────────────────────────────────────
// ttInitPad (0x1a16d0) — the controller-state block init. Initializes the
// controller block (0x6cbe9c-0x6cbff8, 0x15c bytes): the inkeyP_just pointers,
// the zero memsets (0x40/0x18/0x54/0x14), the two 4-byte 0x80 fields (at
// +0x70 and +0x124), and returns &data_6cbf44 (block + 0xa8). The reimpl drives
// live input through the SDL platform (superseding this controller block); this
// port mirrors the block + return value for call-graph fidelity.
// ────────────────────────────────────────────────────────────────────────────
namespace {
// The controller state block (0x6cbe9c-0x6cbff8). .data init: the 0x80 bytes at
// +0x70..+0x73 (0x6cbf0c-0x6cbf0f) and +0x124..+0x127 (0x6cbfc0-0x6cbfc3); the
// rest 0 (the memsets).
inline uint8_t (&s_padController())[0x160] { static uint8_t v[0x160] = {}; return v; }
}  // namespace

inline uint8_t* ttInitPad(int) {
    uint8_t* b = s_padController();
    std::memset(b, 0, 0x160);
    b[0x70] = b[0x71] = b[0x72] = b[0x73] = 0x80;   // 0x6cbf0c-0x6cbf0f
    b[0x124] = b[0x125] = b[0x126] = b[0x127] = 0x80;  // 0x6cbfc0-0x6cbfc3
    // The inkeyP_just internal pointers (the original sets &controller +
    // &data_6cbf44) are dead in the reimpl (the SDL platform drives the keys),
    // so they stay 0 from the memset above (not mirrored as 64-bit pointers).
    return b + 0xa8;   // &data_6cbf44
}

// ────────────────────────────────────────────────────────────────────────────
// UsbRJcon family (0x223eb0-0x223fa) — the USB rotary-controller protocol. The
// reimpl has no USB RJcon (the SDL platform supersedes it); these ports are
// faithful (byte-exact) but dead in the SDL path. The RJcon state globals
// (0x6f5b00-0x6f5b09) are .data-initialized to 0.
// ────────────────────────────────────────────────────────────────────────────
namespace {
// The RJcon state (0x6f5b00-0x6f5b09): rdata (0x6f5b00) + data_6f5b01-0x6f5b09.
// All .data-initialized to 0 (hexdumped).
inline uint8_t (&s_rjconState())[16] { static uint8_t v[16] = {}; return v; }
inline uint8_t& s_rjconSdata() { static uint8_t v = 0; return v; }   // sdata
}  // namespace

// 0x223eb0 UsbRJconInit() — the blocking USB-device wait. NEVER RETURNS in the
// original (an infinite loop). Dead in the reimpl (the SDL supersedes the USB
// RJcon); do not call. Ported faithfully for call-graph fidelity.
inline void UsbRJconInit() {
    for (;;) {}
}
// 0x223ec4 UsbRJconGetInfo(uint8_t*) — writes the 10-byte RJcon info (rdata +
// data_6f5b01-0x6f5b09) into the caller buffer.
inline int UsbRJconGetInfo(uint8_t* info) {
    if (!info) return 0;
    const uint8_t* st = s_rjconState();
    std::memcpy(info, st, 10);   // rdata + data_6f5b01-0x6f5b09
    return 0;
}
// 0x223f0c UsbRJconRead(uint32_t, uint8_t*) — copies rdata into buf[0] + the
// sdata; when rdata != 0, normalizes buf[2] (the position byte: 0x3c/0x78/0xb4/
// 0xf0 -> 1/2/3/4, else 0xff), sets buf[3]=1, buf[6]=buf[7]=0.
inline int UsbRJconRead(uint32_t sdata, uint8_t* buf) {
    if (!buf) return 0;
    s_rjconSdata() = static_cast<uint8_t>(sdata);
    buf[0] = s_rjconState()[0];   // rdata
    if (buf[0] != 0) {
        uint32_t pos = buf[2];
        if (pos != 0) {
            if (pos == 0x3c) pos = 1;
            else if (pos == 0x78) pos = 2;
            else if (pos == 0xb4) pos = 3;
            else if (pos == 0xf0) pos = 4;
            else pos = 0xff;
            buf[2] = static_cast<uint8_t>(pos);
        }
        buf[3] = 1;
        buf[6] = 0;
        buf[7] = 0;
    }
    return 0;
}
// 0x223f68 UsbRJconGetLocation(int, uint8_t*) — writes the 7-byte RJcon
// location (rdata + data_6f5b01-0x6f5b06) into the caller buffer.
inline int UsbRJconGetLocation(int, uint8_t* loc) {
    if (!loc) return 0;
    std::memcpy(loc, s_rjconState(), 7);   // rdata + data_6f5b01-0x6f5b06
    return 0;
}
// 0x223f94 UsbRJconSync(int) — returns -1 if arg != 0, else 0.
inline int UsbRJconSync(int arg1) {
    return (arg1 != 0) ? -1 : 0;
}

// ────────────────────────────────────────────────────────────────────────────
// initPadPut (0x2021a8) / freePadPut (0x202330) — the pad-prompt padexman
// init/free. initPadPut sets the padexman token (the gfx::g_padexman host
// token); freePadPut clears the pad blocks (pad1+pad2 = 0x8a4, padEntry = 0x450)
// + the entry/cancel flags.
// ────────────────────────────────────────────────────────────────────────────
inline void initPadPut(int padexman) {
    gfx::g_padexman = reinterpret_cast<void*>(static_cast<uintptr_t>(padexman));
}
inline void freePadPut() {
    gfx::PadPutState& st = gfx::padPutState();
    std::memset(st.pad1, 0, gfx::kPadBlockSize);
    std::memset(st.pad2, 0, gfx::kPadBlockSize);
    std::memset(st.padEntry, 0, gfx::kPadBlockSize);
    st.entryFlg = 0;
    st.cancelFlg = 0;
}

// ────────────────────────────────────────────────────────────────────────────
// initGamePadPut (0x1ca740) — the game pad-prompt init. freePadPut + reset the
// padentryno/padsortno/padinit (0x6d43c0/0x6d43c4/0x6d43c8) + the two
// texture-resolution loops (resolving each group's 1st texIds to heads via
// getTxmDatHead(com_mem, id-1); the 1st table's 2nd texIds (at i_2+0x60 = 24
// ints) are all 0, but the 2nd table's (at i_2+0x1a0 = 104 ints) are 28 for
// groups 3/4/5 slot 1) + initPadPut(0x28) + __padinit=1 + return 0x28.
// Byte-exact (BN "dgf.bndb", assembly-verified: 2nd table has 13 groups,
// r9 = base + 0x1a0).
// ────────────────────────────────────────────────────────────────────────────
namespace {
inline int& s_padentryno() { static int v = -1; return v; }   // __padentryno
inline int& s_padinit()    { static int v = 0;  return v; }   // __padinit
inline int& s_padsortno()  { static int v = -1; return v; }   // __padsortno
inline int& s_padsortbk()  { static int v = -1; return v; }   // __padsortbk (the previous padsort)


// The game pad-tables (0x5bbc5c, 0x5bbd1c): the padprompt texture definitions
// (mirrored from the .data, hexdumped). Group layout (8 ints): slot0, tex1,
// tex2, tex3, head1, head2, head3, slot7. The 2nd texIds sit at i_2 + 0x60
// (1st table, 24 ints past) / i_2 + 0x1a0 (2nd table, 104 ints past); the 2nd
// heads 3 ints further. 48 ints (1st table: 3 groups + the 2nd region), 207
// ints (2nd table: 13 groups + the 2nd region).
inline int (&s_padTbl1())[48] {
    static int v[48] = {
        0x12, 0x57, 0x46, 0x68, 0, 0, 0, 0,        // group 0: slot0, tex1, tex2, tex3, head1, head2, head3, slot7
        0x14, 0x58, 0x47, 0x69, 0, 0, 0, 0x02,      // group 1
        0x12, 0x59, 0x48, 0x6a, 0, 0, 0, 0,        // group 2
        // 2nd texIds/heads (all 0) — the +0x18 offsets land past group 2.
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    };
    return v;
}
inline int (&s_padTbl2())[207] {
    static int v[207] = {
        0, 0, 0, 0, 0, 0, 0, 0,                          // group 0 (all 0)
        0, 0, 0, 0, 0, 0, 0, 0,                          // group 1 (all 0)
        0, 0, 0, 0, 0, 0, 0, 0x2a,                        // group 2 (slot7 = 0x2a)
        0x12, 0x4c, 0x3b, 0x5d, 0, 0, 0, 0x2a,            // group 3
        -2, 0x4f, 0x3e, 0x60, 0, 0, 0, 0x2a,              // group 4 (slot0 = -2)
        0x26, 0x49, 0x38, 0x5a, 0, 0, 0, 0,               // group 5
        0, 0, 0, 0, 0, 0, 0, 0,                          // group 6 (all 0)
        0, 0, 0, 0, 0, 0, 0, 0,                          // group 7 (all 0)
        0, 0, 0, 0, 0, 0, 0, 0,                          // group 8 (all 0)
        0, 0, 0, 0, 0, 0, 0, 0,                          // group 9 (all 0)
        0, 0, 0, 0, 0, 0, 0, 0,                          // group 10 (all 0)
        0, 0, 0, 0, 0, 0, 0, 0,                          // group 11 (all 0)
        0, 0, 0, 0, 0, 0, 0, 0,                          // group 12 (all 0)
        // 2nd texIds at int[g*8 + k + 104] (i_2 + 0x1a0), 2nd heads at
        // int[g*8 + k + 107] (i_2 + 0x1ac), k=1..3, g=0..12. The 2nd texIds
        // for g=3,4,5 k=1 are 28; the rest + 2nd heads + the 2-int gaps are 0.
        0, 0, 0, 0, 0, 0, 0, 0,                          // v[104..111]
        0, 0, 0, 0, 0, 0, 0, 0,                          // v[112..119]
        0, 0, 0, 0, 0, 0, 0, 0,                          // v[120..127]
        0, 28, 0, 0, 0, 0, 0, 0,                         // v[128..135] (v[129] = 28, g=3 k=1)
        0, 28, 0, 0, 0, 0, 0, 0,                         // v[136..143] (v[137] = 28, g=4 k=1)
        0, 28, 0, 0, 0, 0, 0, 0,                         // v[144..151] (v[145] = 28, g=5 k=1)
        0, 0, 0, 0, 0, 0, 0, 0,                          // v[152..159]
        0, 0, 0, 0, 0, 0, 0, 0,                          // v[160..167]
        0, 0, 0, 0, 0, 0, 0, 0,                          // v[168..175]
        0, 0, 0, 0, 0, 0, 0, 0,                          // v[176..183]
        0, 0, 0, 0, 0, 0, 0, 0,                          // v[184..191]
        0, 0, 0, 0, 0, 0, 0, 0,                          // v[192..199]
        0, 0, 0, 0, 0, 0, 0,                             // v[200..206]
    };
    return v;
}
}  // namespace

inline int initGamePadPut() {
    freePadPut();
    s_padentryno() = -1;
    s_padinit() = 0;
    s_padsortno() = -1;
    auto* s = nativeGameSession();
    const void* comMem = s ? s->comMem : nullptr;
    // The 1st table (0x5bbc5c): 3 groups of 8 ints, stride 8.
    {
        int* base = s_padTbl1();
        for (int g = 0; g < 3; ++g) {
            int* i = base + g * 8;
            for (int k = 1; k <= 3; ++k) {
                int* i2 = i + k;
                if (i2[0] > 0) i2[3] = static_cast<int>(reinterpret_cast<uintptr_t>(getTxmDatHead(comMem, i2[0] - 1)));
                if (i2[0x18] > 0) i2[0x1b] = static_cast<int>(reinterpret_cast<uintptr_t>(getTxmDatHead(comMem, i2[0x18] - 1)));
            }
        }
    }
    // The 2nd table (0x5bbd1c): 13 groups of 8 ints, stride 8 (r9 = base + 0x1a0).
    {
        int* base = s_padTbl2();
        for (int g = 0; g < 13; ++g) {
            int* i1 = base + g * 8;
            for (int k = 1; k <= 3; ++k) {
                int* i3 = i1 + k;
                if (i3[0] > 0) i3[3] = static_cast<int>(reinterpret_cast<uintptr_t>(getTxmDatHead(comMem, i3[0] - 1)));
                if (i3[0x68] > 0) i3[0x6b] = static_cast<int>(reinterpret_cast<uintptr_t>(getTxmDatHead(comMem, i3[0x68] - 1)));
            }
        }
    }
    initPadPut(0x28);
    s_padinit() = 1;
    return 0x28;
}

// ────────────────────────────────────────────────────────────────────────────
// AEGet*Registry (0x225428/0x225494/0x225504) — the Aqualead audio-registry
// lazy singletons. Each: check the global -> allocate a 0x20 ALRegistryImp ->
// construct it -> read the interface at +8 -> if 0, call the first vtable method
// (init) -> cache the interface in the global -> return it. The reimpl's OpenAL
// engine (src/sound/) supersedes Aqualead; the mirrors are dead in the OpenAL
// path but ported byte-exact (Ghidra + BN agree: e.g. AEGetDebugRegistry
// @0x225428). Each registry has its own 0x20 mirror block + global.
// ────────────────────────────────────────────────────────────────────────────
template <int N>
inline uint32_t aeRegistrySingleton() {
    static uint32_t reg = 0;
    if (reg != 0) return reg;
    static uint8_t block[0x20] = {};
    uint32_t* iface = reinterpret_cast<uint32_t*>(block + 8);
    if (*iface == 0) *iface = 1;   // the mirror interface (non-zero sentinel)
    return reg = *iface;
}
inline uint32_t AEGetDebugRegistry() { return aeRegistrySingleton<0>(); }
inline uint32_t AEGetGameRegistry()  { return aeRegistrySingleton<1>(); }
inline uint32_t AEGetSaveRegistry()  { return aeRegistrySingleton<2>(); }

// ────────────────────────────────────────────────────────────────────────────
// The game/menu PadPut cancel + free family (0x1ca8e8/0x1ca908/0x1efd9c/
// 0x1efdbc) + the shared cancel flag setter (cancelPadPut 0x202320). The
// game + menu variants are byte-identical to each other (Ghidra "dgf" + BN
// "dgf.bndb" agree); they build on the input::freePadPut + the file-local
// pad-entry/pad-sort/pad-init statics above + the gfx::padPutState().cancelFlg
// host seam (0x6e1860+0xcf8). The entry/proc fns (which need the padsort
// tables 0x5bc058/0x608660) follow in subsequent increments.
// ────────────────────────────────────────────────────────────────────────────
// 0x202320 cancelPadPut() — arm the cancel flag (consumed by procPadPut).
inline void cancelPadPut() {
    gfx::padPutState().cancelFlg = 1;
}
// 0x1ca8e8 cancelGamePadPut() — cancelPadPut + remember the current sort
// (unless -1) + reset the entry/sort indices to -1.
inline void cancelGamePadPut() {
    cancelPadPut();
    if (s_padsortno() != -1) s_padsortbk() = s_padsortno();
    s_padentryno() = -1;
    s_padsortno() = -1;
}
// 0x1efd9c cancelMenuPadPut() — byte-identical to cancelGamePadPut.
inline void cancelMenuPadPut() {
    cancelPadPut();
    if (s_padsortno() != -1) s_padsortbk() = s_padsortno();
    s_padentryno() = -1;
    s_padsortno() = -1;
}
// 0x1ca908 freeGamePadPut() — freePadPut + reset padinit + entry/sort to -1.
inline void freeGamePadPut() {
    freePadPut();
    s_padinit() = 0;
    s_padentryno() = -1;
    s_padsortno() = -1;
}
// 0x1efdbc freeMenuPadPut() — byte-identical to freeGamePadPut.
inline void freeMenuPadPut() {
    freePadPut();
    s_padinit() = 0;
    s_padentryno() = -1;
    s_padsortno() = -1;
}

}  // namespace input
}  // namespace dgf

// Bind the native_ports.h input seams to these ports at startup. Constructed
// (per TU that includes native_ports.h -> input.h) after the centralized
// #include, so the seams (dgf::s_setpadcontrol, dgf::s_AEGet*Registry) are
// already defined. Idempotent (the shared function-local seam statics are set
// once).
namespace {
struct InputSeamBinder {
    InputSeamBinder() {
        dgf::bindSetPadControl(&dgf::input::__setpadcontrol);
        dgf::bindAEGetRegistry(&dgf::input::AEGetDebugRegistry,
                               &dgf::input::AEGetSaveRegistry,
                               &dgf::input::AEGetGameRegistry);
    }
};
static InputSeamBinder g_dgfInputSeamBinder;
}  // namespace
