// src/graphics/set_atc_event_point_top.h — the byte-exact port of
// setAtcEventPointTop (0x1baf29), the ATC event front-point setter. It:
//   1. reads event group 0 (getEventGrpPointAddr(0)) and stores it into
//      atcEventTop (base 0x6d2494, +0x210); a null group jumps straight to
//      the b_Frm = 0 tail.
//   2. sets frontChk (+0x208) = 1 and reverse-scans from (group - _RunDir*36)
//      stepping by -_RunDir*36: the FIRST event that is in use (checkEventListUse)
//      whose (u16)(selector - 0x4f) <= 6 (selector in [0x4f,0x55]) is passed to
//      setAtcEvent; the scan stops early if it reaches a not-in-use event.
//   3. sets frontChk = 0, then advances atcEventTop FORWARD by _RunDir*36 (storing
//      the global each step) while the event is in use, until it lands on an
//      in-range event (selector in [0x4f,0x55]) or a not-in-use event; a null
//      atcEventTop jumps to the tail.
//   4. from that landing event, fills atcSigBuf (base +0x0, 64 entries of
//      {u32 event ptr @ +0, int32 value @ +4}, 8-byte stride) with every
//      in-range event (value 7), up to 64 entries. selector == 0x15 is counted
//      (NOT stored); on the third 0x15 a null is stored at the current slot and
//      the function returns. The fill stops at a not-in-use event or when the
//      64th entry is written.
//   5. every path ends at the tail, which sets b_Frm (+0x20c) = 0.
//
// Source of truth: Ghidra program `dgf` — setAtcEventPointTop @ 0x1baf29
// (Thumb; the disassembly lists the entry at 0x1baf28, 90 instructions, body
// to 0x1bb01c). Raw disassembly (GROUND TRUTH) verified
// instruction-by-instruction:
//
// 001baf28: push {r3,r4,r5,r6,r7,r8,r9,lr}
// 001baf2c: movw r6, #0x2494
// 001baf30: movs r0, #0x0
// 001baf32: movt r6, #0x6d         │ r6 = 0x6d2494 (the ATC global base)
// 001baf36: bl 0x001c1644          │ grp = getEventGrpPointAddr(0)
// 001baf3a: str.w r0, [r6,#0x210]  │ atcEventTop = grp   (base + 0x210)
// 001baf3e: cmp r0, #0x0
// 001baf40: beq 0x001bb00c         │ grp null -> tail (b_Frm = 0)
// 001baf42: movw r7, #0x458
// 001baf46: movs r3, #0x1
// 001baf48: movt r7, #0x6f         │ r7 = 0x6f0458 (_RunDir)
// 001baf4c: str.w r3, [r6,#0x208]  │ frontChk = 1        (base + 0x208)
// 001baf50: ldr r5, [r7,#0x0]      │ r5 = _RunDir
// 001baf52: rsbs r5, r5            │ r5 = -_RunDir
// 001baf54: add.w r5, r5, r5,lsl#3 │ r5 = -_RunDir * 9
// 001baf58: lsls r5, r5, #2        │ r5 = -_RunDir * 36
// 001baf5a: adds r4, r0, r5        │ r4 = grp - _RunDir*36
// 001baf5c: b 0x001baf6c           │ -> check
// ── first loop (reverse scan) ───────────────────────────────────────────────
// 001baf5e: ldr r3, [r4,#0x20]    │ source_rail_trig (+0x20)
// 001baf60: ldrh r3, [r3,#0x4]    │ selector (u16 at +0x4)
// 001baf62: subs r3, #0x4f
// 001baf64: uxth r3, r3           │ (u16)(sel - 0x4f)
// 001baf66: cmp r3, #0x6
// 001baf68: bls 0x001bb016        │ in range [0x4f,0x55] -> setAtcEvent
// 001baf6a: add r4, r5            │ r4 += -_RunDir*36
// 001baf6c: movs r0, #0x0
// 001baf6e: mov r1, r4
// 001baf70: bl 0x001bb680         │ checkEventListUse(0, r4)
// 001baf74: cmp r0, #0x0
// 001baf76: bne 0x001baf5e        │ in use -> selector check
// 001baf78: ldr.w r1, [r6,#0x210] │ r1 = atcEventTop (= grp, unchanged)
// 001baf7c: movs r3, #0x0
// 001baf7e: str.w r3, [r6,#0x208] │ frontChk = 0
// 001baf82: cmp r1, #0x0
// 001baf84: beq 0x001bb00c        │ atcEventTop null -> tail
// 001baf86: movw r5, #0x2494
// 001baf8a: movt r5, #0x6d        │ r5 = 0x6d2494 (base)
// 001baf8e: b 0x001bafac          │ -> check
// ── second loop (advance atcEventTop forward) ───────────────────────────────
// 001baf90: ldr r3, [r4,#0x20]    │ selector (r4 = atcEventTop)
// 001baf92: ldrh r3, [r3,#0x4]
// 001baf94: subs r3, #0x4f
// 001baf96: uxth r3, r3
// 001baf98: cmp r3, #0x6
// 001baf9a: bls 0x001bafbc        │ in range -> buffer fill
// 001baf9c: ldr r3, [r7,#0x0]     │ _RunDir
// 001baf9e: add.w r3, r3, r3,lsl#3 │ _RunDir*9
// 001bafa2: add.w r4, r4, r3,lsl#2 │ r4 += _RunDir*36
// 001bafa6: mov r1, r4
// 001bafa8: str.w r4, [r5,#0x210] │ atcEventTop = r4 (store)
// 001bafac: movs r0, #0x0
// 001bafae: bl 0x001bb680         │ checkEventListUse(0, r4)
// 001bafb2: ldr.w r4, [r6,#0x210] │ r4 = atcEventTop (reload)
// 001bafb6: cmp r0, #0x0
// 001bafb8: bne 0x001baf90        │ in use -> selector check
// 001bafba: cbz r4, 0x001bb00c    │ atcEventTop null -> tail
// 001bafbc: ── buffer fill ──
// 001bafbc: movs r5, #0x0         │ idx = 0
// 001bafbe: mov.w r8, #0x7        │ value = 7
// 001bafc2: mov r9, r5            │ c15 = 0
// 001bafc4: b 0x001bafde          │ -> loop head
// ── buffer write (in range) ─────────────────────────────────────────────────
// 001bafc6: str.w r4, [r6,r5,lsl#3]│ atcSigBuf[idx].ptr = r4 (base + idx*8)
// 001bafca: adds r5, #1           │ idx++
// 001bafcc: cmp r5, #0x40
// 001bafce: str.w r8, [r1,#4]     │ atcSigBuf[idx-1].val = 7 (r1 = base+idx-1*8,+4)
// 001bafd2: beq 0x001bb00c        │ idx == 64 -> tail
// 001bafd4: ldr r3, [r7,#0x0]     │ _RunDir
// 001bafd6: add.w r3, r3, r3,lsl#3 │ *9
// 001bafda: add.w r4, r4, r3,lsl#2 │ r4 += _RunDir*36
// ── buffer loop head ────────────────────────────────────────────────────────
// 001bafde: mov r1, r4
// 001bafe0: movs r0, #0x0
// 001bafe2: bl 0x001bb680         │ checkEventListUse(0, r4)
// 001bafe6: add.w r1, r6, r5,lsl#3│ r1 = base + idx*8
// 001bafea: cbz r0, 0x001bb00c    │ not in use -> tail
// 001bafec: ldr r3, [r4,#0x20]    │ selector
// 001bafee: ldrh r3, [r3,#0x4]
// 001baff0: sub.w r2, r3, #0x4f   │ (32-bit) sel - 0x4f
// 001baff4: cmp r2, #0x6
// 001baff6: bls 0x001bafc6        │ (uint)(sel-0x4f) <= 6 -> buffer write
// 001baff8: cmp r3, #0x15         │ sel == 0x15?
// 001baffa: bne 0x001bafd4        │ no -> advance
// 001baffc: add.w r9, r9, #1      │ c15++
// 001bb000: cmp.w r9, #3
// 001bb004: bne 0x001bafd4        │ c15 != 3 -> advance
// 001bb006: movs r3, #0
// 001bb008: str.w r3, [r6,r5,lsl#3]│ atcSigBuf[idx].ptr = 0
// ── tail (shared by every return) ───────────────────────────────────────────
// 001bb00c: movs r3, #0
// 001bb00e: str.w r3, [r6,#0x20c] │ b_Frm = 0   (base + 0x20c)
// 001bb012: pop.w {...,pc}        │ return
// ── setAtcEvent path (first loop in-range hit) ──────────────────────────────
// 001bb016: mov r0, r4
// 001bb018: bl 0x001bae70         │ setAtcEvent(r4)
// 001bb01c: b 0x001baf78          │ -> frontChk = 0, second loop
//
// ── Process-global layout (32-bit ARM, verified) ────────────────────────────
//   0x6d2494  ATC base     atcSigBuf[0..63] (8-byte {u32 ptr, int32 val}
//                             entries) at +0x00..+0x1ff; frontChk (int32) at
//                             +0x208; b_Frm (int32) at +0x20c; atcEventTop
//                             (u32 event ptr) at +0x210.
//   0x6f0458  _RunDir      int32 run direction (+1 fwd / -1 bwd); the EVENT_TAG
//                          stride is _RunDir * 36 bytes.
//
// ── Callee side-effects (seams) ─────────────────────────────────────────────
//   getEventGrpPointAddr @ 0x001c1644: u32(int grp=0) — the event-group ptr.
//   checkEventListUse    @ 0x001bb680: int(int grp=0, u32 event) — non-zero iff
//                          the event is in use.
//   setAtcEvent          @ 0x001bae70: void(u32 event).
//
// ── Traps ───────────────────────────────────────────────────────────────────
//  * The "in range" predicate is (u16)(selector - 0x4f) <= 6, i.e. selector in
//    [0x4f, 0x55] — the SAME range all three sites test (first loop uxth form,
//    second loop uxth form, buffer fill 32-bit `sub.w`/`bls` form — equivalent
//    for a u16 selector). NOT (sel-0x4f) < 7 on a signed value (that would
//    admit sel < 0x4f).
//  * The first loop's reverse step is -_RunDir*36 (rsbs then *9*4); the second
//    loop and buffer fill advance by +_RunDir*36. The EVENT_TAG stride is 36.
//  * The buffer fill's value store `str r8, [r1, #4]` uses r1 = base + (idx-1)*8
//    (computed at the loop head, BEFORE idx++), so the entry {ptr, val} written
//    for a hit is at base + idx*8 {ptr @ +0, val @ +4}.
//  * selector == 0x15 is counted in c15 but never stored; on c15 == 3 a NULL is
//    stored at the CURRENT (not yet written) slot idx and the function returns.
//  * b_Frm (+0x20c) is set to 0 at the SHARED tail, so every return path clears
//    it.
//
// ── Porting conventions (matching map_free.h / allmenu_x_button.h) ──────────
//  * The original is a 32-bit ARM binary; the 32-bit addresses above are the
//    audit trail. What is preserved byte-exactly is the BEHAVIOUR: the exact
//    operation sequence and its arguments, in the original's address order.
//  * Event pointers are 32-bit (u32) in the original; the port keeps them as
//    uint32_t and zero-extends only when dereferencing (the host mirror keeps
//    the event tables below 4GB — the byte-exact test uses a MAP_32BIT region,
//    the same convention as cursor2_move_test).
//  * The 3 callees are SEAMS (bindable function pointers); the two
//    process-globals (the ATC base, _RunDir) are SEAMS (bindable slot pointers).
//    An unbound callee is a no-op / zero return; an unbound global is the
//    zero/null value.
//  * Hardening (not in the original, noted per site): a null group / event /
//    base skips the dereference or store instead of faulting.
//
// ── UNBOUND in the host (not live) ──────────────────────────────────────────
//  The stub dgf::setAtcEventPointTop() in native_ports.h stays no-op; at
//  integration a forwarder calls impl_setAtcEventPointTop() as-is (the
//  signature matches the stub: no parameters). The seams are bound there.
//  Until then the byte-exact test (tests/set_atc_event_point_top_test.cpp)
//  is the only consumer; it supplies the fixtures.
#pragma once

#include <cstddef>
#include <cstdint>

namespace dgf {

namespace set_atc_detail {

// ── Function seams (original addresses, exact call shapes) ──────────────────
using GetEventGrpPointAddrFn = uint32_t (*)(int);    // 0x001c1644
inline GetEventGrpPointAddrFn s_getEventGrpPointAddr = nullptr;
inline void bindGetEventGrpPointAddr(GetEventGrpPointAddrFn f) {
    s_getEventGrpPointAddr = f;
}

using CheckEventListUseFn = int (*)(int, uint32_t);  // 0x001bb680
inline CheckEventListUseFn s_checkEventListUse = nullptr;
inline void bindCheckEventListUse(CheckEventListUseFn f) {
    s_checkEventListUse = f;
}

using SetAtcEventFn = void (*)(uint32_t);            // 0x001bae70
inline SetAtcEventFn s_setAtcEvent = nullptr;
inline void bindSetAtcEvent(SetAtcEventFn f) { s_setAtcEvent = f; }

// ── Global-data seams (bindable slot pointers; 32-bit addresses in comments) ─
inline uint8_t* p_atcGrp = nullptr;  // 0x6d2494 (atcSigBuf @+0x0, frontChk
                                     //   @+0x208, b_Frm @+0x20c, atcEventTop
                                     //   @+0x210)
inline int32_t* p_runDir = nullptr;  // 0x6f0458 (_RunDir)

// Zero-extend a 32-bit event pointer to a host read pointer.
inline const uint8_t* ev(const uint32_t p) {
    return reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(p));
}

// The in-range predicate: (u16)(selector - 0x4f) <= 6  <=>  selector in
// [0x4f, 0x55]. (All three original sites test this exact range.)
inline bool inAtcRange(uint16_t sel) {
    return static_cast<uint16_t>(static_cast<int>(sel) - 0x4f) <= 6;
}

// Read the selector (u16 at source_rail_trig + 0x4) of an event.
inline uint16_t selectorOf(const uint32_t ev32) {
    const uint8_t* e = ev(ev32);
    const uint32_t srt = *reinterpret_cast<const uint32_t*>(e + 0x20);
    return *reinterpret_cast<const uint16_t*>(ev(srt) + 4);
}

// 64-entry atcSigBuf, 8-byte {u32 ptr, int32 val} entries at base + idx*8.
inline void atcBufPtr(uint8_t* base, int idx, uint32_t v) {
    *reinterpret_cast<uint32_t*>(base + idx * 8) = v;
}
inline void atcBufVal(uint8_t* base, int idx, int32_t v) {
    *reinterpret_cast<int32_t*>(base + idx * 8 + 4) = v;
}

}  // namespace set_atc_detail

// ── setAtcEventPointTop (0x1baf29) — the byte-exact port ────────────────────
// No parameter (the original reads only process-globals), so the impl takes
// none (the native_ports.h forwarder calls impl_setAtcEventPointTop() as-is).
inline void impl_setAtcEventPointTop() {
    namespace a = set_atc_detail;
    uint8_t* base = a::p_atcGrp;
    const int runDir = a::p_runDir ? *a::p_runDir : 0;

    // 001baf36: grp = getEventGrpPointAddr(0).
    const uint32_t grp =
        a::s_getEventGrpPointAddr ? a::s_getEventGrpPointAddr(0) : 0;

    // 001baf3a: atcEventTop = grp.
    if (base) *reinterpret_cast<uint32_t*>(base + 0x210) = grp;

    // 001baf3e/0x1baf40: grp null -> tail (b_Frm = 0).
    if (grp == 0) {
        if (base) *reinterpret_cast<int32_t*>(base + 0x20c) = 0;  // b_Frm
        return;
    }

    // 001baf4c: frontChk = 1.
    if (base) *reinterpret_cast<int32_t*>(base + 0x208) = 1;

    // 001baf50-0x1baf5a: p = grp - _RunDir*36.
    uint32_t p = grp + static_cast<uint32_t>(-runDir * 36);

    // ── first loop (reverse scan) ────────────────────────────────────────────
    for (;;) {
        // 001baf6c-0x1baf76: checkEventListUse(0, p) == 0 -> break (to 0x78).
        if (!a::s_checkEventListUse || a::s_checkEventListUse(0, p) == 0)
            break;
        // Hardening: a null event breaks (the original would ldr through it).
        if (p == 0) break;
        // 001baf5e-0x1baf68: in range -> setAtcEvent(p); break.
        if (a::inAtcRange(a::selectorOf(p))) {
            if (a::s_setAtcEvent) a::s_setAtcEvent(p);  // 001bb018
            break;
        }
        // 001baf6a: p += -_RunDir*36.
        p = p + static_cast<uint32_t>(-runDir * 36);
    }

    // 001baf78: atcEventTop = *(base + 0x210) (reload; == grp here).
    const uint32_t atcTop =
        base ? *reinterpret_cast<uint32_t*>(base + 0x210) : 0;
    // 001baf7e: frontChk = 0.
    if (base) *reinterpret_cast<int32_t*>(base + 0x208) = 0;
    // 001baf82/0x1baf84: atcEventTop null -> tail.
    if (atcTop == 0) {
        if (base) *reinterpret_cast<int32_t*>(base + 0x20c) = 0;  // b_Frm
        return;
    }

    // ── second loop (advance atcEventTop forward) ────────────────────────────
    uint32_t cur = atcTop;
    while (a::s_checkEventListUse && a::s_checkEventListUse(0, cur) != 0 &&
           cur != 0) {
        // 001baf90-0x1baf9a: in range -> break (to buffer fill).
        if (a::inAtcRange(a::selectorOf(cur))) break;
        // 001baf9c-0x1bafa8: cur += _RunDir*36; atcEventTop = cur.
        cur = cur + static_cast<uint32_t>(runDir * 36);
        if (base) *reinterpret_cast<uint32_t*>(base + 0x210) = cur;
    }
    // 001bafba: atcEventTop (== cur) null -> tail.
    if (cur == 0) {
        if (base) *reinterpret_cast<int32_t*>(base + 0x20c) = 0;  // b_Frm
        return;
    }

    // ── buffer fill (from cur) ───────────────────────────────────────────────
    int idx = 0;     // r5
    int c15 = 0;     // r9 (the 0x15 counter)
    for (;;) {
        // 001bafe2/0x1bafea: checkEventListUse(0, cur) == 0 -> tail.
        if (!a::s_checkEventListUse || a::s_checkEventListUse(0, cur) == 0 ||
            cur == 0) {
            if (base) *reinterpret_cast<int32_t*>(base + 0x20c) = 0;  // b_Frm
            return;
        }
        const uint16_t sel = a::selectorOf(cur);
        if (a::inAtcRange(sel)) {
            // 001bafc6: atcSigBuf[idx].ptr = cur.
            if (base) a::atcBufPtr(base, idx, cur);
            // 001bafca: idx++.
            ++idx;
            // 001bafce: atcSigBuf[idx-1].val = 7.
            if (base) a::atcBufVal(base, idx - 1, 7);
            // 001bafcc/0x1bafd2: idx == 64 -> tail.
            if (idx == 0x40) {
                if (base) *reinterpret_cast<int32_t*>(base + 0x20c) = 0;
                return;
            }
        } else if (sel == 0x15) {
            // 001baffc/0x1bb000: c15++; c15 == 3 -> null + tail.
            ++c15;
            if (c15 == 3) {
                if (base) a::atcBufPtr(base, idx, 0);  // 001bb008
                if (base) *reinterpret_cast<int32_t*>(base + 0x20c) = 0;
                return;
            }
        }
        // 001bafd4-0x1bafda: cur += _RunDir*36.
        cur = cur + static_cast<uint32_t>(runDir * 36);
    }
}

}  // namespace dgf
