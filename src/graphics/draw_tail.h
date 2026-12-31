// src/graphics/draw_tail.h — Tail (draw-record) emission from the original
// ALVertexListImpShaderGLES::Draw (0x38df00). This is the LAST emission in
// the Draw function: the 0x35 (DrawElements) or 0x36 (DrawArrays) record.
//
// Fully traced from local/research/dumps/disasm_Draw_full_addr.txt:
//   - Tail gate:  0x38e71a-0x38e726
//   - Switch:     0x38e72a-0x38e764
//   - 0x35 path:  0x38e768..0x38ec8c (all cases fall to 0x38e776)
//   - 0x36 path:  0x38ea46..0x38ecca (case 0 inline; 1/3/4 → 0x38eba4)
//
// This is NOT the full Draw port. The normal body (0x38dfd4..0x38e71a) — the
// 0x30/0x11/0x13/0x37/0x31/0x02/0x38/0x1c/0x1b/0x32/0x33/0x34 emission sites
// — is not implemented here. See local/research/draw_port_plan.md STATUS.

#pragma once

#include <cstdint>
#include "resources.h"
#include "../render/draw_packet.h"

namespace dgf {
namespace gfx {

// Tail gate (0x38e71a-0x38e726):
//   ldr r7,[sp,#4]        r7 = screen
//   ldr.w r3,[r7,#0x84]   r3 = *(screen+0x84)  (MV matrix ptr)
//   ldr r3,[r3,#0x70]     r3 = *(r3+0x70)      (pointer at MV+0x70)
//   ldrh r3,[r3,#0x10]    r3 = *(u16*)(r3+0x10)  (raw u16, zero-extended)
//   lsls r3,r3,#0x18      bit 7 → bit 31
//   bpl.w 0x38df2e        if (r3 >= 0) return   (bit 7 was 0)
//
// The gate continues (emits the draw record) only when bit 7 of the raw u16
// is set: (raw & 0x80) != 0.
//
// The caller resolves the pointer chain *( *(screen+0x84)+0x70 )+0x10 and
// passes the raw u16 value.
inline bool TailGatePasses(uint16_t raw) {
    return (raw & 0x80) != 0;
}

// EmitDrawRecordTail — the tail of ALVertexListImpShaderGLES::Draw.
// Emits exactly one record (0x35 or 0x36) or nothing, matching the original
// tail control flow (0x38e71a..0x38ecca) byte-for-byte.
//
// Parameters:
//   vl          — the ALVertexList (this, r6 in the original).
//   tailGateRaw — the raw u16 from *( *(screen+0x84)+0x70 )+0x10.
//   w           — the LegacyDrawPacketWriter to emit into.
//
// Returns true if a record was emitted, false if the gate blocked or the
// indexCount was not in {0,1,3,4,5}.
inline bool EmitDrawRecordTail(
    const ALVertexList& vl,
    uint16_t tailGateRaw,
    LegacyDrawPacketWriter& w)
{
    // ── Tail gate (0x38e71a-0x38e726) ──────────────────────────────────────
    if (!TailGatePasses(tailGateRaw)) return false;

    const uint32_t indexBuffer = vl.indexBuffer();   // this+0x10 (r3 at 0x38e72a)
    const uint32_t indexCount  = vl.indexCount();    // this+0x14 (r2 at 0x38e73a)

    if (indexBuffer != 0) {
        // ── 0x35 path (DrawElements), 0x38e732-0x38e792 ──────────────────
        // glType from this+0x2c high nibble (0x38e732-0x38e748):
        //   asrs r4,r4,#4; cmp r4,#2; ite ne
        //   mov.ne r4,#0x1401; mov.eq r4,#0x1403
        const uint8_t indexType = vl.indexType();    // this+0x2c
        const uint32_t glType = ((indexType >> 4) == 2)
            ? 0x1403u : 0x1401u;
        const uint32_t drawIndexCount = vl.drawIndexCount();  // this+0x5c (r6)

        // Switch on indexCount (0x38e74a-0x38e764):
        //   case 0 → 0x38ebf8 (r12=4) → 0x38e776
        //   case 1 → 0x38ec7e (r12=5) → 0x38e776
        //   case 3 → 0x38ecae (r12=1) → 0x38e776
        //   case 4 → 0x38ebc0 (r12=3) → 0x38e776
        //   case 5 → 0x38e768 (r12=0) → 0x38e776
        //   default → return
        // All fall to the shared emission at 0x38e776:
        //   [0]=0x35 [4]=r12 [8]=r3(indexBuffer) [0xc]=r4(glType) [0x10]=r6
        switch (indexCount) {
            case 0: return w.add35(4, indexBuffer, glType, drawIndexCount) != nullptr;
            case 1: return w.add35(5, indexBuffer, glType, drawIndexCount) != nullptr;
            case 3: return w.add35(1, indexBuffer, glType, drawIndexCount) != nullptr;
            case 4: return w.add35(3, indexBuffer, glType, drawIndexCount) != nullptr;
            case 5: return w.add35(0, indexBuffer, glType, drawIndexCount) != nullptr;
            default: return false;
        }
    }

    // ── 0x36 path (DrawArrays), 0x38ea46-0x38ecca ─────────────────────────
    // indexBuffer == 0. r3 = 0 throughout (set at 0x38e72a, unchanged).
    // Switch on indexCount (0x38ea46-0x38ea62):
    //   case 0 → 0x38ebd0 (inline, lr=4, b=r2=indexCount=0)
    //   case 1 → 0x38ec8e (lr=5) → 0x38eba4 (b=r3=0)
    //   case 3 → 0x38ecbe (lr=1) → 0x38eba4 (b=r3=0)
    //   case 4 → 0x38eb98 (lr=3) → 0x38eba4 (b=r3=0)
    //   case 5 → 0x38ea66 (inline, a=r3=0, b=r3=0)
    //   default → return
    // Emission: [0]=0x36 [4]=a [8]=b(=0) [0xc]=drawMode(this+0x0c)
    const uint32_t drawMode = vl.drawMode();         // this+0x0c
    switch (indexCount) {
        case 0: return w.add36(4, 0, drawMode) != nullptr;
        case 1: return w.add36(5, 0, drawMode) != nullptr;
        case 3: return w.add36(1, 0, drawMode) != nullptr;
        case 4: return w.add36(3, 0, drawMode) != nullptr;
        case 5: return w.add36(0, 0, drawMode) != nullptr;
        default: return false;
    }
}

}  // namespace gfx
}  // namespace dgf
