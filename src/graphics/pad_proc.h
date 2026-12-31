// pad_proc.h — procPadPut (0x202360): the two pad state machines + the
// entry/cancel flows, byte-exact from the Ghidra decompile.
//
// The globals (the 0x6e185c family):
//   pad1 block = 0x6e1860 (0x450 bytes), pad2 block = 0x6e1cb0 (0x450),
//   padentry template (0x450), the states 0x6e1c68 (+0x40c) /
//   0x6e20b8 (+0x85c), the word 0x6e20c4 (+0x868), entryflg (+0xcf4),
//   cancelflg (+0xcf8).
// Per frame:
//   1. state1 != 0 -> procF[state1](pad1, padexman) — the per-state proc
//      (the 0x43740 table; the resolved targets need the dynamic trace —
//      the injected seam).
//   2. state2 != 0 -> procF[state2](pad2, padexman).
//   3. entryflg == 1 (and not the state1==1/state2==3 gate): if state1 == 2
//      -> pad2 = pad1 (0x450 copy), state2 = 3, +0x868 = 0; then
//      pad1 = padentry (the template copy); entryflg = 0.
//   4. cancelflg == 1: if state1 == 2 -> the same backup copy + the reset;
//      then memset(pad1, 0, 0x450); cancelflg = 0; return.
#pragma once

#include <cstdint>
#include <cstddef>
#include <cstring>

namespace dgf {
namespace gfx {

// The block size: 0x450 EXACT — the symbol spacing (pad1 = 0x6e1860,
// pad2 = 0x6e1cb0 = pad1+0x450). The handlers' grow counters span
// +0x41c..+0x450 (the 0x34-byte memset region = 13 words = the slots
// 0..12); the last two walk slots have no counters.
inline constexpr uint32_t kPadBlockSize = 0x450;

struct PadPutState {
    uint8_t  pad1[kPadBlockSize] = {};   // 0x6e1860
    uint8_t  pad2[kPadBlockSize] = {};   // 0x6e1cb0
    uint8_t  padEntry[kPadBlockSize] = {};  // the padentry template
    uint32_t state1 = 0;                 // 0x6e1c68
    uint32_t state2 = 0;                 // 0x6e20b8
    uint32_t word868 = 0;                // 0x6e20c4
    uint32_t entryFlg = 0;               // +0xcf4
    uint32_t cancelFlg = 0;              // +0xcf8
};
inline PadPutState& padPutState() {
    static PadPutState s;
    return s;
}

// The per-state pad proc (the 0x43740 procF dispatch; the resolved targets
// need the dynamic trace — the host injects the menu-pad state machine).
inline void (*s_padStateProc)(uint8_t* padBlock, uint32_t state) = nullptr;
// padexman (the pad-extension manager argument to procF): the host token.
inline void* g_padexman = nullptr;

inline void procPadPut() {
    PadPutState& st = padPutState();
    // The head dispatches (the first pad through pad1, the second through
    // pad2). The decompile's `procF + state*4` — the seam receives the
    // state; the 0x43740 table resolution stays the dynamic trace.
    if (st.state1 != 0) {
        if (s_padStateProc) s_padStateProc(st.pad1, st.state1);
    }
    if (st.state2 != 0) {
        if (s_padStateProc) s_padStateProc(st.pad2, st.state2);
    }
    // The entry/cancel gate: NOT (state1 == 1 && state2 == 3).
    if (!(st.state1 == 1 && st.state2 == 3)) {
        if (st.entryFlg == 1) {
            if (st.state1 == 2) {
                std::memcpy(st.pad2, st.pad1, kPadBlockSize);
                st.state2 = 3;
                st.word868 = 0;
            }
            std::memcpy(st.pad1, st.padEntry, kPadBlockSize);
            st.entryFlg = 0;
        }
        if (st.cancelFlg == 1) {
            if (st.state1 == 2) {
                std::memcpy(st.pad2, st.pad1, kPadBlockSize);
                st.word868 = 0;
                st.state2 = 3;
                std::memset(st.pad1, 0, kPadBlockSize);
            }
            st.cancelFlg = 0;
            return;
        }
    }
}

// 0x20224c entryPadPut(_padentry* src, int x, int y) — the staging copy +
// the arm: padentry <- src (0x408), the +0x40c/+0x410 = x/y, the state
// (+0x408) = 1 (the fadein), the entry flag, the counters 0.
inline void entryPadPut(const uint8_t* src, int x, int y) {
    PadPutState& st = padPutState();
    std::memcpy(st.padEntry, src, 0x408);
    std::memcpy(st.padEntry + 0x40c, &x, 4);
    std::memcpy(st.padEntry + 0x410, &y, 4);
    constexpr uint32_t one = 1;
    std::memcpy(st.padEntry + 0x408, &one, 4);   // the state = 1 (the fadein)
    st.entryFlg = 1;
    std::memset(st.padEntry + 0x414, 0, 8);      // the counters 0
}

// 0x2021b4 setPadTexturePointer(_padentry*) — the texture ID -> head
// resolution over the template's slot groups (the ids +1-offset into the
// com_mem package). The resolved heads registered in the sidecar (the raw
// slots hold the 32-bit handles).
// The walk 1: the groups +0x18..+0x84 (the 0x24 stride, 4 groups), the
// 3-slot inner (the -0xc base, the 4 step); the tex id at the inner+4 ->
// the head at the inner+0x10; the second column at the group+0x64 ->
// +0x70. The walk 2: the groups +0xd8..+0x258 (the 0x20 stride), the
// shifted inner; the tex id at inner+4 -> inner+0x10; the +0x1a4 ->
// +0x1b0.
inline void setPadTexturePointer(uint8_t* tmpl) {
    auto* s = nativeGameSession();
    if (!s) return;
    // The walk 1: 4 groups x 3 slots.
    for (uint32_t g = 0; g < 4; ++g) {
        const uint32_t group = 0x18 + g * 0x24;
        for (uint32_t k = 0; k < 3; ++k) {
            const uint32_t inner = group - 0xc + k * 4;
            int32_t id = 0;
            std::memcpy(&id, tmpl + inner + 4, 4);
            if (id > 0) {
                void* head = getTxmDatHead(s->comMem, id - 1);
                uint32_t h = spRegisterHandle(head);
                std::memcpy(tmpl + inner + 0x10, &h, 4);
            }
            int32_t id2 = 0;
            std::memcpy(&id2, tmpl + group + 0x64, 4);
            if (id2 > 0) {
                void* head = getTxmDatHead(s->comMem, id2 - 1);
                uint32_t h = spRegisterHandle(head);
                std::memcpy(tmpl + group + 0x70, &h, 4);
            }
        }
    }
    // The walk 2: the 0x20-stride groups +0xd8..+0x258.
    for (uint32_t group = 0xd8; group < 0x278; group += 0x20) {
        const uint32_t inner = group - 0xc + 4;
        int32_t id = 0;
        std::memcpy(&id, tmpl + inner, 4);
        if (id > 0) {
            void* head = getTxmDatHead(s->comMem, id - 1);
            uint32_t h = spRegisterHandle(head);
            std::memcpy(tmpl + inner - 4 + 0x10, &h, 4);
        }
        int32_t id2 = 0;
        std::memcpy(&id2, tmpl + group - 0xc + 0x1a4, 4);
        if (id2 > 0) {
            void* head = getTxmDatHead(s->comMem, id2 - 1);
            uint32_t h = spRegisterHandle(head);
            std::memcpy(tmpl + group - 0xc + 0x1b0, &h, 4);
        }
    }
}

}  // namespace gfx
}  // namespace dgf
