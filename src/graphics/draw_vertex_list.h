// src/graphics/draw_vertex_list.h — Byte-exact port of the original
// ALVertexListImpShaderIndexGLES::Draw (0x38df00) into the reimplementation.
//
// STATUS:
//
// Fully implemented and verified (normal body, execution order):
//   1.  0x30/0x11 (two variants by uvType&0xf==4)
//   2.  0x13 colour / 0x1c white (gate: +0x84 bit1)
//   3.  0x0f two-pointer (gate: +0x84 bit19; 0x38e0d6 lsls #0xc → bmi 0x38ea04)
//   4.  Fog path 0x11/0x1c/0x1b (gate: mat+0xc bit21)
//   5.  First 0x37 model-view matrix (UNCONDITIONAL; 2nd mul only if this+0x1a!=0)
//   6.  Second 0x37 / 0x38 (gate: +0x84 bit11)
//   7.  Attr block (0x38e1e8+): sp8!=0 → material vtable[0x2c/4] with the
//       F floats, then ALWAYS one of (verified 2026-08-23):
//       Main variant (this+0x1b!=0): pos 0x31 [4]=kTypeTablePos[this+0x2c&3]
//       [8]=this+0x37 [0x10]=this+0x40 + 0x02; normal (bit1; this+0x44!=0
//       → 0x31 [4]=kTypeTablePos[(this+0x2d&0xf)&3] [6]=((this+0x2d|0x2e)&0xf)!=4
//       [8]=this+0x38 [0x10]=this+0x44 + 0x02, else 0x33+0x03);
//       uv (this+0x54!=0 → 0x31 [4]=kTypeTablePos[(this+0x2f&0xf)&3]
//       [8]=this+0x3a [0x10]=this+0x54 + 0x02, else bit2 → 0x34+0x03);
//       colour (this+0x50!=0 → 0x31 [4]=kTypeTableColour[(this+0x2e&0xf)&3]
//       [6]=same flag [8]=this+0x39 [0x10]=this+0x50 + 0x02, else bit3 → 0x32).
//       Fallback variant (this+0x1b==0): pos 0x31 [4]=0x1406 [6]=sp8
//       [8]=this+0xd4 [0x10]=this+0xb0 + 0x02; normal (bit1; this+0x44!=0
//       → 0x31 [4]=0x1406 [6]=sp8 [8]=this+0xd4 [0x10]=(this+0x34&0xfc)+this+0xb0
//       + 0x02, else 0x33+0x03); uv (this+0x54!=0 → 0x31 [4]=0x1401 [6]=0
//       [8]=this+0xd4 [0x10]=(this+0x36&0xfc)+this+0xb0 + 0x02, else bit2 →
//       0x34+0x03); colour (bit3; this+0x50!=0 → 0x31 [4]=0x1401 [6]=1
//       [8]=this+0xd4 [0x10]=(this+0x35&0xfc)+this+0xb0 + 0x02, else 0x32).
//  8.  Tail 0x35/0x36 (via EmitDrawRecordTail)
//
// Alternate paths — implemented with gates + side-effects + vtable hooks:
//   - Fog-only (0x38e478): gate checks state+0x184, this+0x10,
//     *(DrawBind+0x20+0xc)==1.0f. Side-effects: state2+4=1, [sp+8]=1.
//     Vtable hooks: 0x38d7f0, DrawBind vtable[0x2c/4], vtable[0x54/4].
//     Continues to normal body (0x38df54).
//   - DrawBind (0x38e8b6): gate checks DrawBind+0x30!=0 AND
//     vtable[0xe0/4](DrawBind+0x30)!=0. Vtable hook: entry vtable[0xe8/4].
//     Continues to normal body (0x38df7e).
//   - Default-shader (0x38eac6): gate checks DrawBind+0x30==0.
//     Side-effect: r4=const@0x755e50. Vtable hook: r4 vtable[0x148/4].
//     Continues to normal body (0x38df5e).
//
// P2V pointer model: the original stores 32-bit ARM addresses.
//   - Attr records: entry+offset (0x68/0x6c/0x70/0x74)
//   - Uniform records: uniformBase+offset (0x14/0x1c/0x24)
//   - 0x11: entry+0x20
//   - 0x37/0x38: entry+0x4/0x54/0x68
// putPtr truncates to u32 (draw_packet.h:471-473).

#pragma once
#include <cstdint>
#include <cstring>
#include "resources.h"
#include "math.h"
#include "draw_tail.h"
#include "../render/draw_packet.h"

namespace dgf {
namespace gfx {

// ── DrawInputs ────────────────────────────────────────────────────────────
struct DrawInputs {
    // ── Entry gate (0x38df18-0x38df34) ──────────────────────────────────
    uint32_t materialPlus0x10 = 0;  // *(material+0x10) — 0 skips vtable calls
    uint32_t materialVtable0xa0Result = 0;  // vtable[0xa0/4] return (0 = early return)
    uint32_t thisPlus0xd9 = 0;
    uint32_t thisPlus0x1a = 0;
    uint32_t thisPlus0x1b = 0;
    uint32_t thisPlus0x5a = 0;    // VESTIGIAL: not loaded by Draw (no [r6,#0x5a] in
                                  // the disasm); the 0x0f gate is +0x84 bit19, not
                                  // this+0x5a. Kept for API stability; has no effect.
    uint32_t thisPlus0x2f = 0;
    uint16_t thisPlus0xd4 = 0;      // this+0xd4 (fallback 0x31 stride)
    uint32_t thisPlus0xb0 = 0;      // this+0xb0 (fallback 0x31 data)
    // ── Normal attr (0x38e2cc) ───────────────────────────────────────────
    uint8_t  thisPlus0x2c = 0;      // this+0x2c (pos GL-type table index)
    uint8_t  thisPlus0x2d = 0;      // this+0x2d (normal GL-type table index)
    uint8_t  thisPlus0x38 = 0;      // this+0x38 (normal [rec+8] uvType)
    uint32_t thisPlus0x40 = 0;      // this+0x40 (pos [rec+0x10] data ptr;
                                    // base for normal/uv/colour)
    uint32_t thisPlus0x44 = 0;      // this+0x44 (normal [rec+0x10] data ptr;
                                    // 0 → 0x33 fallback)
    // ── UV attr (0x38e358) ──────────────────────────────────────────────
    uint8_t  thisPlus0x3a = 0;      // this+0x3a (uv uvType)
    uint32_t thisPlus0x54 = 0;      // this+0x54 (uv [rec+0x10] data ptr;
                                    // 0 → 0x34 fallback)
    // ── Colour attr (0x38e3e8) ───────────────────────────────────────────
    uint8_t  thisPlus0x2e = 0;      // this+0x2e (colour table index)
    uint8_t  thisPlus0x39 = 0;      // this+0x39 (colour uvType)
    uint32_t thisPlus0x50 = 0;      // this+0x50 (colour [rec+0x10] data ptr)
    // ── Fallback variant (this+0x1b==0) attr data offsets ───────────────
    uint8_t  thisPlus0x34 = 0;      // this+0x34 (fallback normal data offset)
    uint8_t  thisPlus0x35 = 0;      // this+0x35 (fallback colour data offset)
    uint8_t  thisPlus0x36 = 0;      // this+0x36 (fallback UV data offset)

    // ── Data pointers ────────────────────────────────────────────────────
    uint32_t fogColourData = 0;
    uint32_t drawMode = 0;
    uint32_t indexBuffer = 0;

    // ── UV type ─────────────────────────────────────────────────────────
    uint32_t uvType = 0;            // this+0x37 (pos [rec+8])

    // ── Matrices ─────────────────────────────────────────────────────────
    ALMatrix44 mvMatrix{};
    ALMatrix modelMatrix{};
    ALMatrix thisPlus0x64{};

    // ── Flag words ───────────────────────────────────────────────────────
    uint32_t swFlag0x88 = 0;
    uint32_t matFlag0xc = 0;

    // ── P2V bases ────────────────────────────────────────────────────────
    uint32_t entryBase = 0;
    uint32_t uniformBase = 0;
    uint32_t matBase = 0;

    // ── Fog colour and values ────────────────────────────────────────────
    float fogColour[4] = {};
    float fogSavedFloats[4] = {};   // fog F floats (s16-s19): material+0x30
                                    // or global 0x7311f0 (bit2 of
                                    // material+0x1c selects); caller fills.
    float fogValueLocal = 0;
    float alphaValue = 0;

    // ── Eye pos ──────────────────────────────────────────────────────────
    uint32_t eyePosPtr = 0;

    // ── Tail ─────────────────────────────────────────────────────────────
    uint16_t tailGateRaw = 0;

    // ── DrawBind ─────────────────────────────────────────────────────────
    uint32_t drawBind = 0;
    uint32_t drawBindPlus0x8 = 0;
    uint32_t drawBindPlus0x30 = 0;
    uint32_t drawBindPlus0x20 = 0;
    uint32_t drawBindPlus0x2c = 0;
    uint32_t entryPlus0x8c = 0;
    uint32_t entryPlus0x90 = 0;
    uint32_t drawBindVtableReturn = 0;  // vtable[0xe0/4] return (DrawBind gate)

    // ── Model table (r10 index, model flag) ─────────────────────────────
    uint32_t modelIndex = 0;        // r10: vtable[0xe0/4] return (model index)
    uint32_t modelFlag0x84 = 0;     // *(model+0x84) flag word
    uint32_t modelPlus0x1c = 0;     // model+0x1c pointer (0x30 record)
    uint32_t modelPlus0x4 = 0;      // model+4 pointer (0x37 rec+0x44)
    uint32_t modelPlus0x20 = 0;     // model+0x20 pointer (0x11 record)
    uint32_t modelPlus0x64 = 0;     // model+0x64 pointer (second 0x37 rec+0x44)
    uint32_t modelPlus0x50 = 0;     // model+0x50 pointer (0x0f rec+0x8, bit19 path)
    uint32_t state2Plus0x3c = 0;    // state2+0x3c pointer (0x0f rec+0x4, bit19 path)
    uint32_t uv4FogEnableValue = 0; // *(0x7337f0) for uv==4 path 0x30 rec+0xc
    uint32_t modelPlus0x30 = 0;     // model+0x30 pointer (0x38 rec+0x28, bit11 path)
    // ── 0x38e940 path (matFlag0xc bit21) ─────────────────────────────────
    uint32_t screenPlus0xc8 = 0;    // screen+0xc8 (0x11 rec+0x4)
    uint32_t screenPlus0xcc = 0;    // screen+0xcc (0x11 rec+0x8)
    uint32_t screenPlus0xb8 = 0;    // screen+0xb8 (0x1c rec+0x8)
    uint32_t modelPlus0x54 = 0;     // model+0x54 (0x11 rec+0xc)
    uint32_t modelPlus0x58 = 0;     // model+0x58 (0x1c rec+0x4)
    uint32_t modelPlus0x60 = 0;     // model+0x60 (0x1b rec+0x4)
    uint32_t vtable0x94Return = 0;  // vtable[0x94/4] return (0x1b rec+0x8)

    // ── Fog-only gate ────────────────────────────────────────────────────
    uint8_t  statePlus0x184 = 0;
    float    drawBind20Plus0xc = 0;

    // ── State2 ───────────────────────────────────────────────────────────
    uint8_t* state2Plus0x4 = nullptr;

    // ── Vertex list ──────────────────────────────────────────────────────
    const ALVertexList* vl = nullptr;

    void* entryVtable0x7c = nullptr;  // vtable[0x7c/4] (entry setup)
    void* fogOnly = nullptr;
    void* fogSetup0x388cb0Hook = nullptr; // 0x38e4ec: bl 0x388cb0
    void* materialVtable0x2cHook = nullptr; // material vtable[0x2c/4]
    void* materialVtable0x54Hook = nullptr; // material vtable[0x54/4]
    void* drawBindHook = nullptr;
    void* defaultShaderHook = nullptr;
    void* drawBind8Hook = nullptr;    // 0x38ead4: DrawBind+8==0 path
    void* modelFlag11Hook = nullptr;  // 0x38e8d4: modelFlag0x84 bit11 set
};
// ── Vtable hook types ─────────────────────────────────────────────────────
// The original makes vtable calls that are separate subsystems. The L2 port
// models these as hooks: the caller provides the implementation.
 using EntryVtable0x7cHook = void (*)(const DrawInputs&);
 using FogOnlyHook = void (*)(const DrawInputs&, uint32_t uniformBase);
 using FogSetup0x388cb0Hook = void (*)(const DrawInputs&, float out4[4]);
 using MaterialVtable0x2cHook = void (*)(const DrawInputs&, const float f4[4]);
 using MaterialVtable0x54Hook = void (*)(const DrawInputs&);
 using DrawBindHook = void (*)(const DrawInputs&, uint32_t r1);
 using DefaultShaderHook = void (*)(const DrawInputs&, uint32_t shaderPtr);
 using ModelFlag11Hook = void (*)(const DrawInputs&, uint8_t* rec);
 using DrawBind8Hook = void (*)(const DrawInputs&, uint32_t entry, uint32_t screen);

// ── Helpers ───────────────────────────────────────────────────────────────
inline const uint32_t* rawU32ToPtr(uint32_t addr) {
    return reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(addr));
}
inline const void* rawU32ToVoidPtr(uint32_t addr) {
    return reinterpret_cast<const void*>(static_cast<uintptr_t>(addr));
}
inline bool bitSet(uint32_t word, int bit) {
    return (word >> bit) & 1u;
}

// ── The Draw producer ─────────────────────────────────────────────────────
void Draw(const DrawInputs& in, LegacyDrawPacketWriter& w) {
    // Local sp8: mirrors the original's [sp+8] stack slot.
    // 0x38df4e: the normal path writes [sp+8]=0. The fog path writes 1.
    uint32_t sp8 = 0;

    // ── Entry gate (0x38df18-0x38df34) ──────────────────────────────────
    // r8 = material (3rd arg). 0x38df18: r0 = *(material+0x10)
    // 0x38df1c: if r0 == 0, goto main setup (0x38df38)
    // 0x38df1e-0x38df2a: vtable[0x7c/4](r0) + vtable[0xa0/4](r0)
    // 0x38df2c: if vtable[0xa0] result != 0, goto main setup
    // 0x38df2e: cleanup return
    if (in.materialPlus0x10 != 0) {
        if (in.entryVtable0x7c)
            (*(EntryVtable0x7cHook)in.entryVtable0x7c)(in);
        if (in.materialVtable0xa0Result == 0) return;  // early return
    }
    // Continue to main setup (0x38df38).
    // ── Fog-only gate (0x38df38-0x38df3e → 0x38e478) ─────────────────────
    bool fogPath = false;
    if (in.thisPlus0xd9 == 0) {
        bool fogGate = (in.statePlus0x184 != 0) && (in.indexBuffer != 0)
                       && (in.drawBind20Plus0xc == 1.0f);
        if (fogGate) {
            // 0x38e48c: full fog-only path.
            // 0x38e4ac: call 0x38d7f0 FIRST (r0=this, r1=screen, r2=material).
            if (in.fogOnly)
                (*(FogOnlyHook)in.fogOnly)(in, in.uniformBase);
            // 0x38e4b0-0x38e4b6: check state2+4 after 0x38d7f0.
            // If non-zero, return (cleanup at 0x38df42).
            if (in.state2Plus0x4 && *in.state2Plus0x4 != 0) return;
            // 0x38e4ba-0x38e4c8: side-effects (stores after the check).
            if (in.state2Plus0x4) *in.state2Plus0x4 = 1;
            sp8 = 1;  // [sp+8] = 1 (0x38e4c8)
            // 0x38e4c4-0x38e4e8: s16-s19 = F floats (caller-supplied in
            // fogSavedFloats; bit2 of material+0x1c selects material+0x30 vs
            // global 0x7311f0). s19=[+0], s18=[+4], s17=[+8], s16=[+0xc].
            // 0x38e4ec: bl 0x388cb0 (r0=screen) → r0 = float* (G floats).
            // 0x38e4f0-0x38e50c: s0-s3 = G; material vtable[0x2c/4](material).
            if (in.fogSetup0x388cb0Hook) {
                float g4[4] = {};
                (*(FogSetup0x388cb0Hook)in.fogSetup0x388cb0Hook)(in, g4);
                if (in.materialVtable0x2cHook)
                    (*(MaterialVtable0x2cHook)in.materialVtable0x2cHook)(in, g4);
            }
            // 0x38e50e-0x38e516: material vtable[0x54/4](material).
            if (in.materialVtable0x54Hook)
                (*(MaterialVtable0x54Hook)in.materialVtable0x54Hook)(in);
            fogPath = true;
            // 0x38e518: b 0x38df54 — continue to normal body, bypassing
            // 0x38df42-0x38df4e (the sp8=0 / state2+4=0 setup block).
        }
        // Gate not passed: fall through to normal setup.
    }

    // ── Normal path setup (0x38df48-0x38df4e) ───────────────────────────
    // Only on the non-fog fallback; the fog path bypasses this block.
    if (!fogPath) {
        // 0x38df48: strb.w r3, [r9, #0x4] → state2+4 = 0
        if (in.state2Plus0x4) *in.state2Plus0x4 = 0;
        // 0x38df4a: strb r3, [sp, #8] → [sp+8] = 0 (already initialized)
        // 0x38df4e: strb r3, [sp, #0x38] → [sp+0x38] = 0 (caller-managed)
    }

    // ── Model-table lookup + vtable calls (0x38df5e-0x38df7e) ────────────
    // The original:
    //   0x38df54: r4 = DrawBind+0x30
    //   0x38df58: if r4 == 0, goto default-shader (0x38eac6)
    //   0x38df5e: call r4 vtable[0x148/4](r4, DrawBind, this)
    //   0x38df6c: call r4 vtable[0xe0/4](r4)
    //   0x38df78: if r0 != 0, goto DrawBind path (0x38e8b6)
    //   0x38df7e: model-table lookup
    if (in.drawBindPlus0x30 == 0) {
        // Default-shader path (0x38eac6): r4 = const@0x755e50
        const uint32_t kDefaultShader = 0x755e50;
        if (in.defaultShaderHook)
            (*(DefaultShaderHook)in.defaultShaderHook)(in, kDefaultShader);
    } else {
        // Normal: call r4 vtable[0x148/4] and vtable[0xe0/4].
        // The vtable[0xe0/4] return value determines the DrawBind path.
        // L2: the caller models this via the drawBindHook.
    }

    // ── DrawBind path (0x38e8b6-0x38e8d0) ────────────────────────────────
    // Gate: vtable[0xe0/4](DrawBind+0x30) return != 0 (0x38df78-0x38df7a).
    // The original computes r1 = (DrawBind+0x2c - entry+0x8c) >> entry+0x90
    // and calls entry vtable[0xe8/4](entry, r1).
    // L2: the caller provides the drawBindHook with the computed r1.
    if (in.drawBindVtableReturn != 0) {
        uint32_t diff = in.drawBindPlus0x2c - in.entryPlus0x8c;
        uint32_t shift = in.entryPlus0x90;
        uint32_t r1 = (shift < 32) ? (diff >> shift) : 0;
        if (in.drawBindHook)
            (*(DrawBindHook)in.drawBindHook)(in, r1);
    }

    // ── DrawBind+8==0 path (0x38ead4-0x38eae2) ───────────────────────────
    // Gate: DrawBind+8 == 0 (0x38df90-0x38df94).
    // Calls DrawBind vtable[0x130/4](DrawBind, entry, screen).
    // Then jumps to 0x38dfbe (normal flow continues).
    if (in.drawBindPlus0x8 == 0) {
        if (in.drawBind8Hook)
            (*(DrawBind8Hook)in.drawBind8Hook)(in, in.modelIndex, 0);
    }

    // ── Normal body (0x38df7e+) ──────────────────────────────────────────
    const uint32_t entry = in.entryBase;

    // ── 1. 0x30 fog-enable + 0x11 u-fog (gate: modelFlag0x84 bit7) ──────
    // 0x38dfd0: lsls r7, r3, #0x18 → bit7 of *(model+0x84)
    // 0x38dfd2: bpl 0x38e068 → if bit7 NOT set, skip 0x30+0x11
    if (bitSet(in.modelFlag0x84, 7)) {
        if ((in.thisPlus0x2f & 0xf) == 4) {
            // uv==4 path (0x38eb04): special 0x30 with [rec+0xc]=*(0x7337f0)
            w.addFogEnable(rawU32ToPtr(in.modelPlus0x1c), in.uv4FogEnableValue);
            // 0x11 record: [0]=0x11, [4]=0, [8]=0, [0xc]=model+0x20
            w.addUFog(0, 0, rawU32ToPtr(in.modelPlus0x20));
        } else {
            // Main path (0x38eae6 helper): [rec+0xc]=0x755e28 (always)
            w.addFogEnable(rawU32ToPtr(in.modelPlus0x1c), 0x755e28);
            // 0x11 record: [0]=0x11, [4]=0, [8]=0, [0xc]=model+0x20
            w.addUFog(0, 0, rawU32ToPtr(in.modelPlus0x20));
        }
    }

    // ── 2. 0x13 colour / 0x1c white (gate: modelFlag0x84 bit1) ───────────
    // 0x38e068: lsls r2, r3, #0x1e → bit1 of *(model+0x84)
    // 0x38e06a: bpl 0x38e0d6 → if bit1 NOT set, skip 0x13/0x1c
    if (bitSet(in.modelFlag0x84, 1)) {
        // 0x38e08c-0x38e094: vcmpe.f32 s15, s11 → fogColour[0] == 1.0f?
        if (in.fogColour[0] != 1.0f) {
            // 0x13 record (0x38e098-0x38e0c0): colour custom
            uint8_t rgba[16];
            std::memcpy(rgba, in.fogColour, 16);
            w.addColourCustom(rgba, rawU32ToPtr(in.uniformBase + 0x14));
        } else if (in.fogColour[1] == 1.0f && in.fogColour[2] == 1.0f &&
                   in.fogColour[3] == 1.0f) {
            // 0x1c record: all-white fog colour
            w.add1c(rawU32ToPtr(in.uniformBase + 0x1c),
                    rawU32ToVoidPtr(in.fogColourData));
        }
    }

    // ── 3. 0x0f two-pointer record (bit19 path: 0x38ea04) ───────────────
    // Emitted only when modelFlag0x84 bit19 is set.
    // [0]=0x0f, [4]=state2+0x3c, [8]=model+0x50. Size=0xc.
    // After emission, flow continues to material+0xc bit5 check (0x38e0dc).
    if (bitSet(in.modelFlag0x84, 19)) {
        w.add0fPtr(rawU32ToPtr(in.state2Plus0x3c),
                   rawU32ToPtr(in.modelPlus0x50));
    }

    // ── 4. 0x38e940 path (gate: matFlag0xc bit21 set) ────────────────────
    // Emits three records: 0x11, 0x1c, 0x1b. Then jumps to 0x38e0e6.
    if (bitSet(in.matFlag0xc, 21)) {
        // 0x11: [4]=screen+0xc8, [8]=screen+0xcc, [0xc]=model+0x54
        w.addUFog(in.screenPlus0xc8,
                  in.screenPlus0xcc,
                  rawU32ToPtr(in.modelPlus0x54));
        // 0x1c: [2]=1, [4]=model+0x58, [8]=screen+0xb8
        w.add1c(rawU32ToPtr(in.modelPlus0x58),
                rawU32ToVoidPtr(in.screenPlus0xb8));
        // 0x1b: [2]=1, [4]=model+0x60, [8]=vtable0x94Return
        w.addUEyePos(rawU32ToPtr(in.modelPlus0x60),
                     rawU32ToVoidPtr(in.vtable0x94Return));
    }

    // ── 5. First 0x37 model-view matrix ──────────────────────────────────
    // UNCONDITIONAL (verified: 0x38e0e2→0x38e940 emits the fog records then b
    // 0x38e0e6, and 0x38ea00→0x38e0e6 rejoins the same first-matrix path; at
    // 0x38e0f4 this+0x1a==0 branches to 0x38e796, which does Mul44_34(MV,M)
    // then b 0x38e11a — the shared transpose/emit path). So the 0x37 is
    // emitted for both matFlag0xc bit21 values and both this+0x1a values;
    // only the SECOND multiply (result * this+0x64) is conditional on
    // this+0x1a != 0, and only the preceding fog records (section 4) depend
    // on bit21.
    {
        ALMatrix44 result;
        mulMatrix44_34(result, in.mvMatrix, in.modelMatrix);  // Mul44_34 (MV*M)
        if (in.thisPlus0x1a != 0) {
            mulMatrix44_34(result, result, in.thisPlus0x64);  // Mul44_34 (*this+0x64)
        }
        transposeMatrix44(result, result);
        w.addUniformMatrix4fv(result.m[0], rawU32ToPtr(in.modelPlus0x4));
    }

    // ── 6. Second 0x37 (gate: modelFlag0x84 bit11 clear AND bit24 set) ───
    // 0x38e172: lsls r1, r3, #0x14 → bit11 of modelFlag0x84
    // 0x38e174: bmi 0x38e8d4 → if bit11 set, alternate path
    // 0x38e178: lsls r2, r3, #0x7 → bit24 of modelFlag0x84
    // 0x38e17a: bpl 0x38e1de → if bit24 NOT set, skip second 0x37
    if (bitSet(in.modelFlag0x84, 11)) {
        // 0x38e8d4 path: modelFlag0x84 bit11 set
        // 1. Reserve 0x38 record (0x2c bytes)
        uint8_t* rec38 = w.reserve(0x2c);
        if (rec38) {
            // 2. Hook fills [0x4..0x27] (0x24 bytes, original blx r3 at 0x38e922)
            if (in.modelFlag11Hook)
                (*(ModelFlag11Hook)in.modelFlag11Hook)(in, rec38);
            // 3. Write opcode and [rec+0x28] = model+0x30
            w.writeOpcodeOnly(rec38, 0x38);
            w.putPtr(rec38 + 0x28, rawU32ToPtr(in.modelPlus0x30));
        }
    } else if (bitSet(in.modelFlag0x84, 24)) {
        // Texture-matrix path (0x38e1de): NO view matrix. this+0x1a==0 →
        // Assign34(model → 4x4) [0x2896ec]; else Mul34_34(model, this+0x64)
        // [0x28951c]; then Transpose. (The first 0x37 uses the view matrix
        // model+0x12c; this one does not.)
        ALMatrix44 result;
        if (in.thisPlus0x1a == 0) {
            assignMatrix44_34(result, in.modelMatrix);
        } else {
            mulMatrix34_34(result, in.modelMatrix, in.thisPlus0x64);
        }
        transposeMatrix44(result, result);
        w.addUniformMatrix4fv(result.m[0], rawU32ToPtr(in.modelPlus0x64));
    }

    // ── 7. Attribute record block (0x38e1e8+) ────────────────────────────
    // 0x38e1e8-0x38e1ec: sp8 != 0 → 0x38ea26: material vtable[0x2c/4]
    // (material, s0-s3 = F floats s19-s16), then b 0x38e1f0 (this+0x1b
    // check). The pos attr is ALWAYS emitted (main or fallback variant);
    // the sp8 hook is an additional call preceding it (verified 2026-08-23).
    if (sp8 != 0 && in.materialVtable0x2cHook)
        (*(MaterialVtable0x2cHook)in.materialVtable0x2cHook)(in, in.fogSavedFloats);

    // GL type tables for main-variant [rec+4] (original loads them from
    // globals 0x4856b0/0x485720 at 0x38e20e-0x38e23c into sp+0x10/sp+0x68;
    // the sp+0x10 copy is [0x1406,0x8d61,0x1402,0x140c] after the second
    // ldm overwrites, the sp+0x68 copy is [0x1406,0x1401,0x1402,0x1404]).
    // Index = (this+0x2c/0x2d/0x2f/0x2e & 0xf); indices 4..15 read adjacent
    // stack in the original (undefined) — the fields are 2-bit in practice.
    static const uint16_t kTypeTablePos[4] = {0x1406, 0x8d61, 0x1402, 0x140c};
    static const uint16_t kTypeTableColour[4] = {0x1406, 0x1401, 0x1402, 0x1404};

    if (in.thisPlus0x1b != 0) {
        // ═══ Main variant (this+0x1b != 0) ═══════════════════════════════
        // 7a. pos main (0x38e1f8+): [2]=3 [4]=type [6]=0 [8]=this+0x37
        //     [0xc]=model+0x68 [0x10]=this+0x40
        w.addVertexAttribPointerStride(3,
            kTypeTablePos[(in.thisPlus0x2c & 0xf) & 3], in.uvType, 0,
            rawU32ToPtr(entry + 0x68), rawU32ToVoidPtr(in.thisPlus0x40));
        w.addEnableVertexAttribArray(rawU32ToPtr(entry + 0x68));
        // 7b. normal (gate: swFlag0x88 bit1, 0x38e2c8)
        if (bitSet(in.swFlag0x88, 1)) {
            if (in.thisPlus0x44 != 0) {
                // Main (0x38e2d8+): [2]=2 [4]=type [6]=(0x2d&0xf)!=4
                // [8]=this+0x38 [0xc]=model+0x6c [0x10]=this+0x44
                uint16_t normalFlag = (in.thisPlus0x2d & 0xf) != 4 ? 1 : 0;
                w.addVertexAttribPointerStride(2,
                    kTypeTablePos[(in.thisPlus0x2d & 0xf) & 3],
                    in.thisPlus0x38, normalFlag,
                    rawU32ToPtr(entry + 0x6c),
                    rawU32ToVoidPtr(in.thisPlus0x44));
                w.addEnableVertexAttribArray(rawU32ToPtr(entry + 0x6c));
            } else {
                // 0x33 + 0x03 (0x38ec08): [0x10]/[4]=model+0x6c
                w.add33(rawU32ToVoidPtr(entry + 0x6c));
                w.add03(rawU32ToVoidPtr(entry + 0x6c));
            }
        }
        // 7c. uv (gate: this+0x54, 0x38e358)
        if (in.thisPlus0x54 != 0) {
            // Main (0x38e360+): [2]=2 [4]=type [6]=0 [8]=this+0x3a
            // [0xc]=model+0x70 [0x10]=this+0x54
            w.addVertexAttribPointerStride(2,
                kTypeTablePos[(in.thisPlus0x2f & 0xf) & 3],
                in.thisPlus0x3a, 0,
                rawU32ToPtr(entry + 0x70),
                rawU32ToVoidPtr(in.thisPlus0x54));
            w.addEnableVertexAttribArray(rawU32ToPtr(entry + 0x70));
        } else if (bitSet(in.swFlag0x88, 2)) {
            // 0x34 + 0x03 (0x38e81e): [0xc]/[4]=model+0x70
            w.add34(rawU32ToVoidPtr(entry + 0x70));
            w.add03(rawU32ToVoidPtr(entry + 0x70));
        }
        // 7d. colour (gate: this+0x50, 0x38e3e8)
        if (in.thisPlus0x50 != 0) {
            // Main (0x38e3f4+): [2]=4 [4]=type [6]=(0x2e&0xf)!=4
            // [8]=this+0x39 [0xc]=model+0x74 [0x10]=this+0x50
            uint16_t colourFlag = (in.thisPlus0x2e & 0xf) != 4 ? 1 : 0;
            w.addVertexAttribPointerStride(4,
                kTypeTableColour[(in.thisPlus0x2e & 0xf) & 3],
                in.thisPlus0x39, colourFlag,
                rawU32ToPtr(entry + 0x74),
                rawU32ToVoidPtr(in.thisPlus0x50));
            w.addEnableVertexAttribArray(rawU32ToPtr(entry + 0x74));
        } else if (bitSet(in.swFlag0x88, 3)) {
            // 0x32 (0x38ea88): [0x14]=model+0x74
            w.add32(rawU32ToVoidPtr(entry + 0x74));
        }
    } else {
        // ═══ Fallback variant (this+0x1b == 0) ═══════════════════════════
        // 8a. pos fallback (0x38e520): [2]=3 [4]=0x1406 [6]=sp8
        //     [8]=this+0xd4 [0xc]=model+0x68 [0x10]=this+0xb0
        w.addVertexAttribPointerFallback(3, 0x1406,
            static_cast<uint16_t>(sp8 & 1), in.thisPlus0xd4,
            rawU32ToPtr(entry + 0x68), rawU32ToVoidPtr(in.thisPlus0xb0));
        w.addEnableVertexAttribArray(rawU32ToPtr(entry + 0x68));
        // 8b. normal fallback (gate: swFlag0x88 bit1, 0x38e5b6)
        if (bitSet(in.swFlag0x88, 1)) {
            if (in.thisPlus0x44 != 0) {
                // Main (0x38e5ca+): [2]=3 [4]=0x1406 [6]=sp8 [8]=this+0xd4
                // [0xc]=model+0x6c [0x10]=(this+0x34&0xfc)+this+0xb0
                w.addVertexAttribPointerFallback(3, 0x1406,
                    static_cast<uint16_t>(sp8 & 1), in.thisPlus0xd4,
                    rawU32ToPtr(entry + 0x6c),
                    rawU32ToVoidPtr(
                        in.thisPlus0xb0 + (in.thisPlus0x34 & 0xfc)));
                w.addEnableVertexAttribArray(rawU32ToPtr(entry + 0x6c));
            } else {
                // 0x33 + 0x02 (0x38ec4a→0x38e612): 0x33 [0x10]=model+0x6c;
                // 0x02 (enable-attr) [4]=model+0x6c. Fallback emits 0x02, NOT 0x03
                // (the 0x33+0x03 site 0x38ec08 is the main-variant branch only).
                w.add33(rawU32ToVoidPtr(entry + 0x6c));
                w.addEnableVertexAttribArray(rawU32ToPtr(entry + 0x6c));
            }
        }
        // 8c. uv fallback (gate: this+0x54, 0x38e62c)
        if (in.thisPlus0x54 != 0) {
            // Main (0x38e634+): [2]=2 [4]=0x1406 [6]=0 [8]=this+0xd4
            // [0xc]=model+0x70 [0x10]=(this+0x36&0xfc)+this+0xb0
            w.addVertexAttribPointerFallback(2, 0x1406, 0, in.thisPlus0xd4,
                rawU32ToPtr(entry + 0x70),
                rawU32ToVoidPtr(
                    in.thisPlus0xb0 + (in.thisPlus0x36 & 0xfc)));
            w.addEnableVertexAttribArray(rawU32ToPtr(entry + 0x70));
        } else if (bitSet(in.swFlag0x88, 2)) {
            // 0x34 + 0x03 (0x38e86a): [0xc]/[4]=model+0x70
            w.add34(rawU32ToVoidPtr(entry + 0x70));
            w.add03(rawU32ToVoidPtr(entry + 0x70));
        }
        // 8d. colour fallback (gate: swFlag0x88 bit3, 0x38e6b4)
        if (bitSet(in.swFlag0x88, 3)) {
            if (in.thisPlus0x50 != 0) {
                // Main (0x38e6c4+): [2]=4 [4]=0x1401 [6]=1 [8]=this+0xd4
                // [0xc]=model+0x74 [0x10]=(this+0x35&0xfc)+this+0xb0
                w.addVertexAttribPointerFallback(4, 0x1401, 1,
                    in.thisPlus0xd4,
                    rawU32ToPtr(entry + 0x74),
                    rawU32ToVoidPtr(
                        in.thisPlus0xb0 + (in.thisPlus0x35 & 0xfc)));
                w.addEnableVertexAttribArray(rawU32ToPtr(entry + 0x74));
            } else {
                // 0x32 (0x38ec9c): [0x14]=model+0x74
                w.add32(rawU32ToVoidPtr(entry + 0x74));
            }
        }
    }

    // ── 12. Tail 0x35/0x36 ───────────────────────────────────────────────
    if (in.vl) {
        EmitDrawRecordTail(*in.vl, in.tailGateRaw, w);
    }
}

} // namespace gfx
} // namespace dgf
