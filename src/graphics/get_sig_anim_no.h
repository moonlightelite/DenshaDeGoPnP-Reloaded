// src/graphics/get_sig_anim_no.h — the byte-exact port of GetSigAnimNo
// (0x213c20, 142 bytes), the signal-animation consumer (the trRilRendOki
// caller). Given a placed OKI_TAG, it finds the siganim bridge entry whose
// trigger XYZ exactly matches the OKI position, then scans the stage
// signal-animation table for that trigger's expected model_id and returns the
// entry's animation number (or -1 on any miss).
//
// Logic (disassembly-verified 0x213c20-0x213cac, Thumb; the siganim bridge
// layout confirmed against dgf.raw):
//   00213c22: mov   r4, r0              r4 = OKI_TAG* (arg)
//   00213c24: bl    0x1a1110            r0 = GetSigAnimTbl()  (the stage list)
//   00213c28: cbz   r0, 0x213c7a        if (stageList == 0) return -1
//   00213c2a: ldr   r5, [pc, #0x84]     r5 = 0x6f26b4  (the siganim bridge base)
//   00213c2c: movs  r3, #0              r3 = 0  (the loop index i)
//   loop:
//   00213c2e: ldr.w r2, [r5, r3, lsl #3]  r2 = bridge[i].trigger_ptr (0x6f26b4+i*8)
//   00213c32: movw  r1, #0x26b0   ┐
//   00213c38: movt  r1, #0x6f     ┘ r1 = 0x6f26b0
//   00213c36: lsls  r6, r3, #3     r6 = i*8
//   00213c3c: adds  r3, #1         r3++ (i+1)
//   00213c3e: cbz   r2, 0x213c76   if (trigger == 0) continue
//   00213c40: vldr  s14, [r2, #0x10]  s14 = trigger->x
//   00213c44: vldr  s15, [r4, #4]     s15 = oki->x
//   00213c48: vcmp.f32 s14, s15
//   00213c4c: vmrs  apsr_nzcv, fpscr
//   00213c50: bne   0x213c76         if (trigger->x != oki->x) continue
//   00213c52: vldr  s14, [r2, #0x14]  s14 = trigger->y
//   00213c56: vldr  s15, [r4, #8]     s15 = oki->y
//   00213c5a: vcmp.f32 s14, s15
//   00213c5e: vmrs  apsr_nzcv, fpscr
//   00213c62: bne   0x213c76         if (trigger->y != oki->y) continue
//   00213c64: vldr  s14, [r2, #0x18]  s14 = trigger->z
//   00213c68: vldr  s15, [r4, #0xc]   s15 = oki->z
//   00213c6c: vcmp.f32 s14, s15
//   00213c70: vmrs  apsr_nzcv, fpscr
//   00213c74: beq   0x213c80         if (trigger->z == oki->z) match found
//   0x213c76 (no match at this i):
//   00213c76: cmp   r3, #0x40
//   00213c78: bne   0x213c2e         if (i+1 != 0x40) loop
//   0x213c7a (return -1):
//   00213c7a: mov.w r0, #-1
//   00213c7e: pop   {r4, r5, r6, pc}
//   0x213c80 (match found):
//   00213c80: add   r1, r6            r1 = 0x6f26b0 + i*8
//   00213c82: ldr   r1, [r1, #8]      r1 = *(0x6f26b0+i*8+8) = bridge[i].animNo
//   00213c84: cmp   r1, #0
//   00213c86: beq   0x213c7a          if (animNo == 0) return -1
//   00213c88: ldrsh.w r3, [r0]        r3 = (int16)stageList[0].modelId
//   00213c8c: adds  r5, r3, #1
//   00213c8e: beq   0x213ca6          if (modelId == -1) return -1
//   00213c90: ldr   r2, [r2, #0xc]    r2 = trigger->modelId (the expected)
//   00213c92: cmp   r3, r2
//   00213c94: bne   0x213c9c          if (modelId != expected) next record
//   00213c96: b     0x213caa          if (modelId == expected) return animNo
//   0x213c9c (next record):
//   00213c9c: ldrsh.w r3, [r0, #0xc]  r3 = (int16)stageList[i+1].modelId
//   00213ca0: adds  r0, #0xc           r0 += 0xc (next record)
//   00213ca2: adds  r4, r3, #1
//   00213ca4: bne   0x213c98          if (modelId != -1) loop
//   0x213ca6 (return -1):
//   00213ca6: mov   r0, r3
//   00213ca8: pop   {r4, r5, r6, pc}
//   0x213caa (return animNo):
//   00213caa: mov   r0, r1
//   00213cac: pop   {r4, r5, r6, pc}
//
// The siganim bridge (0x6f26b4, 64 entries of 8 bytes):
//   entry[i].trigger_ptr @ 0x6f26b4 + i*8   (the trigger pointer, or null)
//   entry[i].animNo      @ 0x6f26b4 + i*8+4 (the animation number; 0 = none)
// Note: 0x213c82's `ldr [0x6f26b0 + i*8, #8]` aliases entry[i].animNo
// (0x6f26b0 + 8 == 0x6f26b4 + 4; the movw/movt base is 4 bytes earlier).
//
// The trigger pointer (stored by SetSigAnimData on an XYZ match):
//   +0x0c  modelId  int32  (the expected model id)
//   +0x10  x        float  (the trigger x)
//   +0x14  y        float  (the trigger y)
//   +0x18  z        float  (the trigger z)
//
// The OKI_TAG (assets/map_data.h OkiTableEntry, 24 bytes): +0x04 x, +0x08 y,
// +0x0c z (floats). The stage record list (GetSigAnimTbl, 12-byte records):
// +0x00 model_id (int16; -1 terminates).
//
// The two dependencies are bindable seams: the test binds fixtures;
// production binds the native_ports.h GetSigAnimTbl (native_ports.h:1847) +
// the bound siganim bridge. The native_ports.h:6124 forwarder calls
// impl_GetSigAnimNo at integration.
#pragma once

#include <cstddef>
#include <cstdint>
#include "ptr_width.h"

namespace dgf {
namespace gsn {

// ── The siganim bridge entry (8 bytes; 64 entries at 0x6f26b4) ────────────
struct SiganimEntry {
    void* triggerPtr;  // +0x00 (the trigger pointer, or nullptr)
    int32_t animNo;    // +0x04 (the animation number; 0 = no anim)
};
static_assert(sizeof(SiganimEntry) == kPtr + 4 + (kPtr > 4 ? 4 : 0),
              "siganim entry = kPtr triggerPtr + 4B animNo (+4B tail pad on 64-bit only)");
// Host mirror stride is 16B (not the original's 8B): triggerPtr holds HOST
// pointers (allocated by the ported SetSigAnimData), never the original's
// raw 32-bit PS2 addresses, so the wider stride is correct for a host array.

// ── The trigger pointer layout (stored by SetSigAnimData) ─────────────────
struct SigAnimTrigger {
    uint32_t pad00[3];  // +0x00..+0x0b
    int32_t modelId;    // +0x0c (the expected model id)
    float x;            // +0x10 (the trigger x)
    float y;            // +0x14 (the trigger y)
    float z;            // +0x18 (the trigger z)
};
static_assert(offsetof(SigAnimTrigger, modelId) == 0x0c, "modelId @ +0x0c");
static_assert(offsetof(SigAnimTrigger, x) == 0x10, "x @ +0x10");
static_assert(offsetof(SigAnimTrigger, z) == 0x18, "z @ +0x18");

// ── The stage record (12 bytes; the GetSigAnimTbl list) ───────────────────
struct SigAnimRec {
    int16_t modelId;  // +0x00 (-1 = terminator)
    uint8_t pad[10];  // +0x02..+0x0b
};
static_assert(sizeof(SigAnimRec) == 12, "sig anim record stride is 0x0c");

// ── The OKI_TAG view (the argument; the port reads +0x04/+0x08/+0x0c) ─────
struct OkiTag {
    uint32_t flags;  // +0x00
    float x;         // +0x04
    float y;         // +0x08
    float z;         // +0x0c
};
static_assert(offsetof(OkiTag, x) == 0x04, "oki x @ +0x04");
static_assert(offsetof(OkiTag, z) == 0x0c, "oki z @ +0x0c");

// ── Callee / data seams ───────────────────────────────────────────────────
// GetSigAnimTbl() @ 0x1a1110 — the stage record list head (or nullptr).
using GetSigAnimTblFn = const SigAnimRec* (*)();
inline GetSigAnimTblFn s_getSigAnimTbl = nullptr;
inline void bindGetSigAnimTbl(GetSigAnimTblFn f) { s_getSigAnimTbl = f; }

// 0x6f26b4: the siganim bridge base (64 entries of 8 bytes).
inline SiganimEntry* p_siganimBridge = nullptr;
inline void bindSiganimBridge(SiganimEntry* p) { p_siganimBridge = p; }
inline void unbindSiganimBridge() { p_siganimBridge = nullptr; }

// ── GetSigAnimNo (0x213c20) — the byte-exact port ─────────────────────────
// Parameter: the OKI_TAG* (the original's r0; the port reads +0x04/+0x08/
// +0x0c by the same offsets). Returns the animation number on a match, or -1
// when no bridge entry's trigger XYZ matches the OKI position (or the stage
// list lacks the expected model_id, or the entry's animNo is 0).
inline int impl_GetSigAnimNo(const void* oki) {
    if (!oki) return -1;  // hardening (the original would fault)
    auto* stageList = s_getSigAnimTbl ? s_getSigAnimTbl() : nullptr;
    if (!stageList) return -1;  // 0x213c28: cbz r0
    auto* bridge = p_siganimBridge;
    if (!bridge) return -1;  // hardening (the original would fault)
    const auto* okiTag = static_cast<const OkiTag*>(oki);
    for (int i = 0; i < 0x40; ++i) {  // 0x213c2c: the 64-slot loop
        auto* trig = static_cast<SigAnimTrigger*>(bridge[i].triggerPtr);
        if (!trig) continue;  // 0x213c3e: cbz r2
        // 0x213c40-74: the XYZ exact-float comparison (vcmp.f32 / bne).
        if (trig->x != okiTag->x) continue;
        if (trig->y != okiTag->y) continue;
        if (trig->z != okiTag->z) continue;
        // 0x213c80-86: the animation number (0 = no anim -> -1).
        const int animNo = bridge[i].animNo;
        if (animNo == 0) return -1;
        // 0x213c88-aa: the model-id scan (12-byte records).
        const int expected = trig->modelId;  // 0x213c90: trigger->modelId
        const SigAnimRec* rec = stageList;
        int16_t modelId = rec->modelId;  // 0x213c88: stageList[0].modelId
        if (modelId == -1) return -1;  // 0x213c8e: beq
        while (true) {
            if (modelId == expected) return animNo;  // 0x213c92/98: beq
            rec = reinterpret_cast<const SigAnimRec*>(
                reinterpret_cast<const uint8_t*>(rec) + 0xc);  // 0x213ca0: +0xc
            modelId = rec->modelId;  // 0x213c9c: next record
            if (modelId == -1) return -1;  // 0x213ca4: the terminator
        }
    }
    return -1;  // 0x213c7a: no match across all 64 slots
}

}  // namespace gsn
}  // namespace dgf
