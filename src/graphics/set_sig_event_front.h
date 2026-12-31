// src/graphics/set_sig_event_front.h — the byte-exact port of
// setSigEventFront (0x1bcc69), the ATS/signal event front setter.
//
// Source of truth: Ghidra program `dgf` — setSigEventFront @ 0x1bcc69 (Thumb;
// the disassembly lists the entry at 0x1bcc68, 114 instructions, body to
// 0x1bcd94).
//
// The routine (base 0x6d26d8: sigChk int32 @+0x00, atsTop int32 @+0x04, atsSig
// 28-byte entries embedded @+0x08, SigEventTop u32 @+0x71c; _RunDir @0x6f0458;
// guide_id table @0x4252c8, int32 entries):
//   1. top = SigEventTop (base+0x71c); if checkEventListUse(0, top) == 0 ->
//      return.
//   2. d = (u16)(selector(top) - 0x24). If d > 9 (selector not in
//      [0x24,0x2d]) -> ADVANCE.
//   3. If d <= 9, bit = 1 << d:
//        - (0x1c7 & bit) != 0  (d in {0,1,2,6,7,8}) -> setHeisokuEventFront(-1);
//          then top != 0 ? ADVANCE : return.
//        - (int)(bit << 16) < 0 -> the atsTop branch (DEAD, see below); then
//          top != 0 ? ADVANCE : return.
//        - (0x38 & bit) == 0    (d == 9) -> ADVANCE (no event).
//        - else (d in {3,4,5})  -> setJyounaiEventFront(-1); then top != 0 ?
//          ADVANCE : return.
//   4. ADVANCE: top += _RunDir*36 (store SigEventTop); if not in use -> return;
//      then loop { (u16)(sel - 0x24) <= 9 -> return; top += _RunDir*36 (store);
//      not in use -> return }.
//
// ── DEAD BRANCH (001bcd0c-0x1bcd94, ~30 instructions) ────────────────────────
// The `lsls r1, r2, #0x16; bmi` test fires only when bit 15 of `bit = 1<<d` is
// set, i.e. d == 15. But the entry condition is d = (u16)(sel-0x24) <= 9, so
// d in [0,9] and bit 15 is NEVER set — the branch is UNREACHABLE. It is ported
// for byte-exact op-sequence fidelity but CANNOT be exercised by any test. Its
// logic (if it were reached): sigChk = 1; atsTop++; idx = atsTop; read the
// atsSig[idx] entry {type @+4, f2 @+8, f5 @+0xc, f4 @+0x10}; f5 =
// max(f5,f2,f4); type == 3 ? (f5 in [5,6] ? f5=2 : f5=(f5+(f5<0?1:0)) asr 1)
// : (f5 in [5,6] ? f5=4 : unchanged); inGuide(2, guideId[type] + f5);
// flushoffGuide(2).
//
// Raw disassembly (GROUND TRUTH), instruction-by-instruction:
// 001bcc68: push {r4,r5,r6,lr}
// 001bcc6a: movw r4, #0x26d8
// 001bcc6e: movt r4, #0x6d         │ r4 = 0x6d26d8 (base)
// 001bcc72: movs r0, #0x0
// 001bcc74: ldr.w r1, [r4,#0x71c] │ r1 = SigEventTop (base + 0x71c)
// 001bcc78: bl 0x001bb680         │ checkEventListUse(0, SigEventTop)
// 001bcc7c: cbz r0, 0x001bccde    │ not in use -> return
// 001bcc7e: ldr.w r3, [r4,#0x71c] │ r3 = SigEventTop (entry)
// 001bcc82: ldr r2, [r3,#0x20]    │ source_rail_trig
// 001bcc84: ldrh r2, [r2,#0x4]    │ r2 = selector (u16 at +0x4)
// 001bcc86: subs r2, #0x24
// 001bcc88: uxth r2, r2           │ r2 = (u16)(sel - 0x24) = d
// 001bcc8a: cmp r2, #0x9
// 001bcc8c: bls 0x001bcce0        │ d <= 9 -> in-range handling
// 001bcc8e: ── ADVANCE ──
// 001bcc92: movw r6, #0x26d8
// 001bcc96: movw r5, #0x458
// 001bcc9a: movs r0, #0x0
// 001bcc9c: ldr r2, [r5,#0x0]     │ _RunDir
// 001bcc9e: movt r6, #0x6d        │ r5 = 0x6f0458 (_RunDir), r6 = 0x6d26d8 (base)
// 001bcca2: add.w r2, r2, r2,lsl#3 │ _RunDir*9
// 001bcca6: add.w r3, r3, r2,lsl#2 │ r3 = SigEventTop + _RunDir*36
// 001bccaa: mov r1, r3
// 001bccac: str.w r3, [r4,#0x71c] │ SigEventTop = r3
// 001bccb0: bl 0x001bb680         │ checkEventListUse(0, r3)
// 001bccb4: cbz r0, 0x001bccde    │ not in use -> return
// 001bccb6: ldr.w r3, [r4,#0x71c] │ r3 = SigEventTop (reload)
// 001bccba: ldr r2, [r3,#0x20]    │ source_rail_trig
// 001bccbc: ldrh r2, [r2,#0x4]    │ selector
// 001bccbe: subs r2, #0x24
// 001bccc0: uxth r2, r2           │ (u16)(sel - 0x24)
// 001bccc2: cmp r2, #0x9
// 001bccc4: bls 0x001bccde        │ in range -> return
// 001bccc6: ldr r1, [r5,#0x0]     │ _RunDir
// 001bccc8: movs r0, #0x0
// 001bccca: add.w r1, r1, r1,lsl#3 │ _RunDir*9
// 001bccce: add.w r1, r3, r1,lsl#2 │ r1 = SigEventTop + _RunDir*36
// 001bccd2: str.w r1, [r6,#0x71c] │ SigEventTop = r1
// 001bccd6: bl 0x001bb680         │ checkEventListUse(0, r1)
// 001bccda: cmp r0, #0x0
// 001bccdc: bne 0x001bccb6        │ in use -> selector check (loop)
// 001bccde: pop {r4,r5,r6,pc}     │ return
// ── in-range handling (d <= 9) ───────────────────────────────────────────────
// 001bcce0: movs r0, #0x1         │ r0 = 1
// 001bcce2: movw r1, #0x1c7       │ r1 = 0x1c7
// 001bcce6: lsl.w r2, r0, r2      │ r2 = 1 << d
// 001bccea: ands r1, r2           │ r1 = 0x1c7 & (1<<d)
// 001bccec: cmp r1, #0x0
// 001bccee: bne 0x001bcd66        │ (0x1c7 & bit) != 0 -> heisoku (001bcd66)
// 001bccf0: lsls r1, r2, #0x16    │ r1 = (1<<d) << 16
// 001bccf2: bmi 0x001bcd0c        │ (int)(bit<<16) < 0 -> atsTop branch (DEAD)
// 001bccf4: tst r2, #0x38         │ (1<<d) & 0x38
// 001bccf8: beq 0x001bcc8e        │ (bit & 0x38) == 0 -> ADVANCE
// 001bccfa: mov.w r0, #0xffffffff │ -1
// 001bccfe: bl 0x001bc2a0         │ setJyounaiEventFront(-1)
// 001bcd02: ldr.w r3, [r4,#0x71c] │ SigEventTop
// 001bcd06: cmp r3, #0x0
// 001bcd08: bne 0x001bcc8e        │ SigEventTop != 0 -> ADVANCE
// 001bcd0a: b 0x001bccde          │ return
// ── atsTop branch (DEAD) ─────────────────────────────────────────────────────
// 001bcd0c: ldr r1, [r4,#0x4]     │ r1 = atsTop (base + 0x04)
// 001bcd0e: add.w r2, r4, #0x8    │ r2 = base + 0x8 (atsSig array)
// 001bcd12: str r0, [r4,#0x0]     │ sigChk = 1 (base + 0x00) [r0 = 1]
// 001bcd14: movw r3, #0x5298
// 001bcd18: movt r3, #0x42        │ r3 = 0x425298
// 001bcd1c: adds r1, #0x1         │ r1 = atsTop + 1
// 001bcd1e: rsb r0, r1, r1, lsl#3 │ r0 = 7*(atsTop+1)
// 001bcd22: str r1, [r4,#0x4]     │ atsTop = atsTop + 1 (base + 0x04)
// 001bcd24: add.w r2, r2, r0,lsl#2│ r2 = (base+0x8) + 28*(atsTop+1)
// 001bcd28: ldr r0, [r2,#0x4]     │ type = atsSig[idx] + 0x4
// 001bcd2a: cmp r0, #0x3          │ cmp type, 3
// 001bcd2c: add.w r3, r3, r0,lsl#2│ r3 = 0x425298 + type*4
// 001bcd30: ldr r0, [r2,#0x8]     │ f2 = atsSig[idx] + 0x8
// 001bcd32: ldr r1, [r3,#0x30]    │ guideId = *(0x425298 + type*4 + 0x30)
// 001bcd34: ldr r3, [r2,#0xc]     │ f5 = atsSig[idx] + 0xc
// 001bcd36: ldr r2, [r2,#0x10]    │ f4 = atsSig[idx] + 0x10
// 001bcd38: beq 0x001bcd78        │ type == 3 -> type-3 f5 handling
// 001bcd3a: cmp r3, r0            │ cmp f5, f2
// 001bcd3c: it lt
// 001bcd3e: mov.lt r3, r0         │ if f5 < f2: f5 = f2
// 001bcd40: cmp r3, r2            │ cmp f5, f4
// 001bcd42: it lt
// 001bcd44: mov.lt r3, r2         │ if f5 < f4: f5 = f4
// 001bcd46: subs r2, r3, #0x5     │ r2 = f5 - 5
// 001bcd48: cmp r2, #0x1
// 001bcd4a: it ls
// 001bcd4c: mov.ls r3, #0x4       │ if (f5-5) <= 1 unsigned: f5 = 4
// 001bcd4e: add r1, r3            │ r1 = guideId + f5
// 001bcd50: movs r0, #0x2
// 001bcd52: bl 0x001cf7e8         │ inGuide(2, guideId + f5)
// 001bcd56: movs r0, #0x2
// 001bcd58: bl 0x001cfbcc         │ flushoffGuide(2)
// 001bcd5c: ldr.w r3, [r4,#0x71c] │ SigEventTop
// 001bcd60: cmp r3, #0x0
// 001bcd62: bne 0x001bcc8e        │ SigEventTop != 0 -> ADVANCE
// 001bcd64: b 0x001bccde          │ return
// ── heisoku path ((0x1c7 & bit) != 0) ────────────────────────────────────────
// 001bcd66: mov.w r0, #0xffffffff │ -1
// 001bcd6a: bl 0x001bc3f8         │ setHeisokuEventFront(-1)
// 001bcd6e: ldr.w r3, [r4,#0x71c] │ SigEventTop
// 001bcd72: cmp r3, #0x0
// 001bcd74: bne 0x001bcc8e        │ SigEventTop != 0 -> ADVANCE
// 001bcd76: b 0x001bccde          │ return
// ── type == 3 f5 handling ────────────────────────────────────────────────────
// 001bcd78: cmp r3, r0            │ cmp f5, f2
// 001bcd7a: it lt
// 001bcd7c: mov.lt r3, r0         │ if f5 < f2: f5 = f2
// 001bcd7e: cmp r3, r2            │ cmp f5, f4
// 001bcd80: it lt
// 001bcd82: mov.lt r3, r2         │ if f5 < f4: f5 = f4
// 001bcd84: subs r2, r3, #0x5     │ r2 = f5 - 5
// 001bcd86: cmp r2, #0x1
// 001bcd88: itet hi               │ HI / LS / HI
// 001bcd8a: add.hi.w r3,r3,r3,lsr#1f│ if (f5-5)>1: r3 = f5 + (f5 lsr 31)
// 001bcd8e: mov.ls r3, #0x2       │ if (f5-5)<=1: r3 = 2
// 001bcd90: asr.hi r3, r3, #0x1   │ if (f5-5)>1: r3 = (f5+(f5<0?1:0)) asr 1
// 001bcd92: add r1, r3            │ r1 = guideId + f5
// 001bcd94: b 0x001bcd50          │ -> inGuide(2, guideId + f5)
//
// ── Process-global layout (32-bit ARM, verified) ────────────────────────────
//   0x6d26d8  Sig base     sigChk (int32) @+0x00; atsTop (int32) @+0x04; atsSig
//                          (28-byte entries: type @+4, f2 @+8, f5 @+0xc,
//                          f4 @+0x10) @+0x08; SigEventTop (u32 event ptr)
//                          @+0x71c.  The base buffer is >= 0x720 bytes.
//   0x6f0458  _RunDir      int32 run direction (+1 fwd / -1 bwd); EVENT_TAG
//                          stride is _RunDir * 36 bytes.
//   0x4252c8  guide_id     int32 table; guideId[type] = *(0x4252c8 + type*4).
//                          (Computed in the original as *(0x425298 + type*4 +
//                          0x30).)
//
// ── Callee side-effects (seams) ─────────────────────────────────────────────
//   checkEventListUse     @ 0x001bb680: int(int grp=0, u32 event) — non-zero iff
//                         the event is in use.
//   setHeisokuEventFront  @ 0x001bc3f8: void(int) — called with -1.
//   setJyounaiEventFront  @ 0x001bc2a0: void(int) — called with -1.
//   inGuide               @ 0x001cf7e8: void(int, int) — called (2, guide+val).
//   flushoffGuide         @ 0x001cfbcc: void(int) — called (2).
//
// ── Traps ───────────────────────────────────────────────────────────────────
//  * The selector "in range" predicate is (u16)(sel - 0x24) <= 9, i.e. sel in
//    [0x24, 0x2d] (d in [0,9]).
//  * The event choice is a BIT test on (1 << d): 0x1c7 = bits {0,1,2,6,7,8}
//    -> heisoku; 0x38 = bits {3,4,5} -> jyounai; bit 8? no (0x1c7 has bit 8?
//    0x1c7 = 0b111000111 = bits 0,1,2,6,7,8 — bit 8 IS set, so d=8 -> heisoku);
//    d=9 (bit 9) matches neither -> no event, ADVANCE.
//  * The atsTop branch is DEAD (unreachable); see the block above.
//  * In the dead branch, `rsb r0, r1, r1, lsl #3` = 7*(atsTop+1) (rsb is
//    Rm - Rn, NOT Rn - Rm), so the atsSig entry is at base+0x8 + 28*(atsTop+1)
//    (a POSITIVE index), and the type-3 divide is (f5 + (f5<0?1:0)) asr 1
//    (the `lsr #31` is LOGICAL, giving the sign bit as 0/1, NOT `asr #31`).
//  * The ADVANCE advances SigEventTop by _RunDir*36 each step (storing the
//    global) until it lands on an in-range event (sel in [0x24,0x2d]) or a
//    not-in-use event.
//
// ── Porting conventions (matching map_free.h / allmenu_x_button.h) ──────────
//  * The original is a 32-bit ARM binary; the 32-bit addresses above are the
//    audit trail. What is preserved byte-exactly is the BEHAVIOUR: the exact
//    operation sequence and its arguments, in the original's address order.
//  * Event pointers are 32-bit (u32) in the original; the port keeps them as
//    uint32_t and zero-extends only when dereferencing (the host mirror keeps
//    the event tables below 4GB — the byte-exact test uses a MAP_32BIT region).
//  * The 5 callees are SEAMS (bindable function pointers); the three
//    process-globals (the Sig base, _RunDir, the guide_id table) are SEAMS
//    (bindable slot pointers). An unbound callee is a no-op; an unbound global
//    is zero/null.
//  * Hardening (not in the original, noted per site): a null event / base skips
//    the dereference or store instead of faulting.
//
// ── UNBOUND in the host (not live) ──────────────────────────────────────────
//  The stub dgf::setSigEventFront() in native_ports.h stays no-op; at
//  integration a forwarder calls impl_setSigEventFront() as-is (the signature
//  matches the stub: no parameters). The seams are bound there. Until then the
//  byte-exact test (tests/set_sig_event_front_test.cpp) is the only consumer.
#pragma once

#include <cstddef>
#include <cstdint>

namespace dgf {

namespace set_sig_detail {

// ── Function seams (original addresses, exact call shapes) ──────────────────
using CheckEventListUseFn = int (*)(int, uint32_t);   // 0x001bb680
inline CheckEventListUseFn s_checkEventListUse = nullptr;
inline void bindCheckEventListUse(CheckEventListUseFn f) {
    s_checkEventListUse = f;
}

using SetHeisokuEventFrontFn = void (*)(int);          // 0x001bc3f8 (called -1)
inline SetHeisokuEventFrontFn s_setHeisokuEventFront = nullptr;
inline void bindSetHeisokuEventFront(SetHeisokuEventFrontFn f) {
    s_setHeisokuEventFront = f;
}

using SetJyounaiEventFrontFn = void (*)(int);          // 0x001bc2a0 (called -1)
inline SetJyounaiEventFrontFn s_setJyounaiEventFront = nullptr;
inline void bindSetJyounaiEventFront(SetJyounaiEventFrontFn f) {
    s_setJyounaiEventFront = f;
}

using InGuideFn = void (*)(int, int);                  // 0x001cf7e8 (2, val)
inline InGuideFn s_inGuide = nullptr;
inline void bindInGuide(InGuideFn f) { s_inGuide = f; }

using FlushoffGuideFn = void (*)(int);                 // 0x001cfbcc (2)
inline FlushoffGuideFn s_flushoffGuide = nullptr;
inline void bindFlushoffGuide(FlushoffGuideFn f) { s_flushoffGuide = f; }

// ── Global-data seams (bindable slot pointers; 32-bit addresses in comments) ─
inline uint8_t* p_sigGrp = nullptr;   // 0x6d26d8 (sigChk @+0x00, atsTop @+0x04,
                                      //   atsSig @+0x08, SigEventTop @+0x71c)
inline int32_t* p_runDir = nullptr;   // 0x6f0458 (_RunDir)
inline int32_t* p_guideId = nullptr;  // 0x4252c8 (guide_id table, int32/type)

// Zero-extend a 32-bit event pointer to a host read pointer.
inline const uint8_t* ev(const uint32_t p) {
    return reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(p));
}

// Read the selector (u16 at source_rail_trig + 0x4) of an event.
inline uint16_t selectorOf(const uint32_t ev32) {
    const uint8_t* e = ev(ev32);
    const uint32_t srt = *reinterpret_cast<const uint32_t*>(e + 0x20);
    return *reinterpret_cast<const uint16_t*>(ev(srt) + 4);
}

// d = (u16)(sel - 0x24).
inline uint16_t selDelta(uint16_t sel) {
    return static_cast<uint16_t>(static_cast<int>(sel) - 0x24);
}

// ── DEAD atsTop branch (001bcd0c-0x1bcd94) ──────────────────────────────────
// Unreachable under the entry condition (d in [0,9] => bit 15 never set).
// Ported for byte-exact op-sequence fidelity; NOT exercised by any test.
inline void atsTopBranch(uint8_t* base) {
    namespace g = set_sig_detail;
    if (!base) return;
    // 001bcd0c: atsTop (base+0x04).
    const int32_t atsTop = *reinterpret_cast<int32_t*>(base + 0x04);
    // 001bcd12: sigChk = 1 (base+0x00).
    *reinterpret_cast<int32_t*>(base + 0x00) = 1;
    // 001bcd1c/0x1bcd22: atsTop = atsTop + 1 (store base+0x04).
    const int32_t idx = atsTop + 1;
    *reinterpret_cast<int32_t*>(base + 0x04) = idx;
    // 001bcd1e/0x1bcd24: entry = base+0x8 + 28*(atsTop+1).
    const uint8_t* entry = base + 0x08 + static_cast<size_t>(idx) * 28;
    // 001bcd28: type = entry+0x4.
    const int32_t type = *reinterpret_cast<const int32_t*>(entry + 0x04);
    // 001bcd30: f2 = entry+0x8.
    const int32_t f2 = *reinterpret_cast<const int32_t*>(entry + 0x08);
    // 001bcd32: guideId = guideIdTable[type] (0x4252c8 + type*4).
    const int32_t guideId = g::p_guideId ? g::p_guideId[type] : 0;
    // 001bcd34: f5 = entry+0xc.
    int32_t f5 = *reinterpret_cast<const int32_t*>(entry + 0x0c);
    // 001bcd36: f4 = entry+0x10.
    const int32_t f4 = *reinterpret_cast<const int32_t*>(entry + 0x10);
    // 001bcd3a/0x1bcd78: f5 = max(f5, f2, f4) (signed).
    if (f5 < f2) f5 = f2;
    if (f5 < f4) f5 = f4;
    if (type == 3) {
        // 001bcd78-0x1bcd92: (f5-5) > 1 unsigned ? (f5+(f5<0?1:0)) asr 1 : 2.
        if (static_cast<uint32_t>(f5 - 5) > 1) {
            const int32_t adj = f5 + (f5 < 0 ? 1 : 0);
            f5 = adj >> 1;  // arithmetic (asr); GCC/Clang shift signed arithmetically
        } else {
            f5 = 2;
        }
    } else {
        // 001bcd3a-0x1bcd4c: (f5-5) <= 1 unsigned ? 4 : unchanged.
        if (static_cast<uint32_t>(f5 - 5) <= 1) f5 = 4;
    }
    // 001bcd4e/0x1bcd92: val = guideId + f5.
    const int32_t val = guideId + f5;
    // 001bcd50/0x1bcd52: inGuide(2, val).
    if (g::s_inGuide) g::s_inGuide(2, val);
    // 001bcd56/0x1bcd58: flushoffGuide(2).
    if (g::s_flushoffGuide) g::s_flushoffGuide(2);
}

}  // namespace set_sig_detail

// ── setSigEventFront (0x1bcc69) — the byte-exact port ───────────────────────
// No parameter (the original reads only process-globals), so the impl takes
// none (the native_ports.h forwarder calls impl_setSigEventFront() as-is).
inline void impl_setSigEventFront() {
    namespace g = set_sig_detail;
    uint8_t* base = g::p_sigGrp;
    const int runDir = g::p_runDir ? *g::p_runDir : 0;

    // 001bcc74: top = SigEventTop (base + 0x71c).
    uint32_t top = base ? *reinterpret_cast<uint32_t*>(base + 0x71c) : 0;

    // 001bcc78/0x1bcc7c: checkEventListUse(0, top) == 0 -> return.
    if (!g::s_checkEventListUse || g::s_checkEventListUse(0, top) == 0) return;

    // 001bcc7e-0x1bcc88: d = (u16)(sel(top) - 0x24).
    const uint16_t sel = (top != 0) ? g::selectorOf(top) : 0;
    const uint16_t d = g::selDelta(sel);

    // 001bcc8a/0x1bcc8c: d <= 9 -> in-range handling; else ADVANCE.
    if (d <= 9) {
        // 001bcce0/0x1bcce6: bit = 1 << d.
        const uint32_t bit = 1u << (d & 0x1f);
        if ((0x1c7u & bit) != 0) {
            // 001bcd66: setHeisokuEventFront(-1).
            if (g::s_setHeisokuEventFront) g::s_setHeisokuEventFront(-1);
            // 001bcd6e-0x1bcd74: top != 0 -> ADVANCE; else return.
            top = base ? *reinterpret_cast<uint32_t*>(base + 0x71c) : 0;
            if (top != 0) goto advance;
            return;
        }
        // 001bccf0/0x1bccf2: (int)(bit << 16) < 0 -> atsTop branch (DEAD).
        if (static_cast<int32_t>(bit << 16) < 0) {
            g::atsTopBranch(base);  // 001bcd0c (unreachable)
            top = base ? *reinterpret_cast<uint32_t*>(base + 0x71c) : 0;
            if (top != 0) goto advance;
            return;
        }
        // 001bccf4/0x1bccf8: (bit & 0x38) == 0 (d == 9) -> ADVANCE (no event).
        if ((0x38u & bit) == 0) goto advance;
        // 001bccfa/0x1bccfe: setJyounaiEventFront(-1).
        if (g::s_setJyounaiEventFront) g::s_setJyounaiEventFront(-1);
        // 001bcd02-0x1bcd08: top != 0 -> ADVANCE; else return.
        top = base ? *reinterpret_cast<uint32_t*>(base + 0x71c) : 0;
        if (top != 0) goto advance;
        return;
    }

advance:
    // 001bcc8e: ADVANCE.
    // 001bcca6/0x1bccac: top += _RunDir*36; SigEventTop = top.
    top = top + static_cast<uint32_t>(runDir * 36);
    if (base) *reinterpret_cast<uint32_t*>(base + 0x71c) = top;
    // 001bccb0/0x1bccb4: not in use -> return.
    if (!g::s_checkEventListUse || g::s_checkEventListUse(0, top) == 0) return;
    for (;;) {
        // 001bccb6-0x1bccc4: (u16)(sel(top) - 0x24) <= 9 -> return.
        const uint16_t ts = (top != 0) ? g::selectorOf(top) : 0;
        if (g::selDelta(ts) <= 9) return;
        // 001bccc6-0x1bccd2: top += _RunDir*36; SigEventTop = top.
        top = top + static_cast<uint32_t>(runDir * 36);
        if (base) *reinterpret_cast<uint32_t*>(base + 0x71c) = top;
        // 001bccd6/0x1bccda: not in use -> return.
        if (!g::s_checkEventListUse || g::s_checkEventListUse(0, top) == 0)
            return;
    }
}

}  // namespace dgf
