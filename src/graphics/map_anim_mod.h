// src/graphics/map_anim_mod.h — the byte-exact port of MapAnimMod (0x1ef050),
// the per-record stage map-animation advance driver.
//
// MapAnimMod is reached from MapAnimModAll (0x1ef094), which walks the
// negative-model_id-terminated 16-byte MAP_OKI_ANIM_TAG list (the active
// stage/time-mode +0x20 list, _MapAnimModDatTag 0x6f0510) and advances each
// record here before the MotAnimAll / GetStageAnimFunc callbacks. Each record
// indexes an 8-byte sequence table; the only sequence words the original
// touches are the current record's +0x04 frame_limit_or_duration and the
// FOLLOWING record's +0x04 (the negative wrap sentinel). Sequence +0x00
// (authored payload) is never read.
//
// Source of truth: Ghidra program `dgf` — MapAnimMod @ 0x1ef050
// (52 bytes, 24 Thumb instructions, body to 0x1ef084),
// signature `void MapAnimMod(MAP_OKI_ANIM_TAG * param_1)`. Raw disassembly
// (GROUND TRUTH), with the port's per-line mapping:
//   0x1ef050 ldr r3,[r0,#4]     sequence_table          -> tag->sequenceTable
//   0x1ef052 cbz r3,end         null table -> no-op     -> early return
//   0x1ef054 ldr r2,[r0,#0xc]   frame_index
//   0x1ef056 cmp r2,#0          signed
//   0x1ef058 blt end            frame_index < 0 -> no-op
//   0x1ef05a ldr r1,[r0,#8]     sequence_index (read once, BEFORE any write)
//   0x1ef05c adds r2,#1         frame_index + 1 (32-bit wrap on overflow)
//   0x1ef060 str r2,[r0,#0xc]   write the incremented frame back FIRST
//   0x1ef062 add.w r3,r3,r1,lsl#3  record base + sequence_index*8
//   0x1ef066 ldr r4,[r3,#4]     current record +0x04 frame_limit_or_duration
//   0x1ef068 cmp r2,r4          signed
//   0x1ef06a bgt advance        newFrame > limit (STRICT) -> advance
//   0x1ef06c pop {r4}
//   0x1ef070 bx lr
//   0x1ef072 ldr r2,[r3,#0xc]   NEXT record's +0x04 (base + idx*8 + 12)
//   0x1ef074 movs r3,#0
//   0x1ef076 adds r1,#1         sequence_index + 1
//   0x1ef078 str r3,[r0,#0xc]   frame_index = 0
//   0x1ef07a str r1,[r0,#8]     sequence_index = sequence_index + 1
//   0x1ef07c cmp r2,r3          signed
//   0x1ef07e it lt
//   0x1ef080 str.lt r3,[r0,#8]  next limit < 0 -> sequence_index = 0 (WRAP)
//   0x1ef082 b 0x1ef06c
//
// The decompiled C (22 lines) matches this operation order exactly: read
// frame_index, increment and write it back, THEN compare with the current
// record's +0x04; on advance read the following record's +0x04 and perform
// the three writes in original order (frame=0, sequence+1, conditional
// sequence=0).
//
// ── Seams ─────────────────────────────────────────────────────────────────
// MapAnimMod has no process-global data and no static callees — its only
// state is the 16-byte MAP_OKI_ANIM_TAG record, which is the argument. The
// host binds real tag records (the stage map-animation list); the byte-exact
// test (tests/map_anim_mod_test.cpp) binds fixtures. The native_ports.h
// `MapAnimMod(void*)` no-op is replaced by a forwarder that casts to
// MAP_OKI_ANIM_TAG* and calls impl_MapAnimMod below.
//
// ── Porting conventions (matching object_exec.h / entry_sprites) ──────────
//  * The original is a 32-bit ARM binary. The 16-byte record below is
//    re-implemented 64-bit (the +0x04 sequence-table word is a 32-bit pointer
//    in the original, a real pointer here); the 32-bit field offsets are kept
//    in comments so the mapping is auditable. The port accesses fields via
//    struct MEMBERS (never raw 32-bit offsets).
//  * The 8-byte sequence record reuses dgf::MapOkiAnimSequence
//    (assets/map_data.h): {authoredPayload00 +0x00, frameLimitOrDuration +0x04}.

#pragma once

#include <cstdint>

#include "../assets/map_data.h"   // MapOkiAnimSequence (the 8-byte sequence record)

namespace dgf {

// ── The 16-byte MAP_OKI_ANIM_TAG record (32-bit original layout) ──────────
//   +0x00 int32 model_id        — negative terminates the list; not read here
//   +0x04 int32 sequence_table  — pointer to 8-byte sequence records (32-bit word)
//   +0x08 int32 sequence_index  — index into the sequence table
//   +0x0c int32 frame_index     — frame counter for the current sequence
struct MAP_OKI_ANIM_TAG {
    int32_t             modelId;       // +0x00 — list terminator; not read by MapAnimMod
    MapOkiAnimSequence* sequenceTable; // +0x04 — 32-bit pointer word in the original
    int32_t             sequenceIndex; // +0x08
    int32_t             frameIndex;    // +0x0c
};

// ── MapAnimMod (0x1ef050) — the byte-exact port ───────────────────────────
// The state machine is in the original's instruction order: every read
// happens before its dependent write; the incremented frame is written back
// before the limit read; the advance path writes frame=0, sequence=+1, then
// conditionally sequence=0 (the negative next-limit wrap).
inline void impl_MapAnimMod(MAP_OKI_ANIM_TAG* tag) {
    MapOkiAnimSequence* seq = tag->sequenceTable;  // 0x1ef050 ldr r3,[r0,#4]
    if (seq == nullptr) return;                    // 0x1ef052 cbz r3
    if (tag->frameIndex < 0) return;               // 0x1ef056-0x1ef058 cmp #0; blt (signed)
    const int32_t seqIdx = tag->sequenceIndex;     // 0x1ef05a ldr r1,[r0,#8]
    // 0x1ef05c adds r2,#1: 32-bit wrap on overflow. The original is 32-bit,
    // so the increment wraps; computing in uint32_t keeps the port defined
    // while preserving exactly that behaviour (the following compare is the
    // signed cmp r2,r4).
    const int32_t newFrame =
        static_cast<int32_t>(static_cast<uint32_t>(tag->frameIndex) + 1u);
    tag->frameIndex = newFrame;                    // 0x1ef060 str r2,[r0,#0xc]
    if (newFrame > seq[seqIdx].frameLimitOrDuration) {  // 0x1ef066-0x1ef06a ldr r4,[r3,#4]; cmp r2,r4; bgt (signed, strict)
        const int32_t nextLimit =
            seq[seqIdx + 1].frameLimitOrDuration;  // 0x1ef072 ldr r2,[r3,#0xc] (next record's +0x04)
        tag->frameIndex = 0;                       // 0x1ef074+0x1ef078 str #0,[r0,#0xc]
        tag->sequenceIndex = seqIdx + 1;           // 0x1ef076+0x1ef07a str r1,[r0,#8]
        if (nextLimit < 0)                         // 0x1ef07c-0x1ef07e cmp r2,#0; it lt (signed)
            tag->sequenceIndex = 0;                // 0x1ef080 str.lt r3,[r0,#8] (wrap)
    }
    // 0x1ef06c / 0x1ef082: pop {r4}; bx lr
}

}  // namespace dgf
