// src/graphics/set_dead_line_event_point_top.h — the byte-exact port of
// setDeadLineEventPointTop (0x1be9cd), the deadline-event front-point setter:
// it refreshes the station status, fetches the active event group 0, zeros
// deadLineFlg and deadLineEvent, then (if the group is in use) walks the
// END-STATION's main-station event list from its first event forward (or
// backward, by _RunDir) looking for the event whose type word (+0x08) is
// 0x17. The walk stops when the running event's station word (+0x00, a
// signed 16-bit halfword) strays more than 2 away from the group's station
// word: forward (_RunDir > 0) it stops when event > group + 2, backward
// (_RunDir <= 0) when event < group - 2. A type-0x17 hit stores the event
// into deadLineEvent and returns; every other stop leaves deadLineEvent at 0.
//
// Source of truth: Ghidra program `dgf` — setDeadLineEventPointTop @
// 0x1be9cd (Thumb; the disassembly lists the entry at 0x1be9cc, 48
// instructions, body to 0x1bea52). Raw disassembly (GROUND TRUTH) verified
// instruction-by-instruction:
//
// 001be9cc: push {r4,r5,r6,r7,r8,lr}
// 001be9d0: movw r5, #0x2e50
// 001be9d4: bl 0x0020ec08         │ getStationStatus()
// 001be9d8: movs r0, #0x0
// 001be9da: movt r5, #0x6d        │ r5 = 0x6d2e50 (the deadline global base)
// 001be9de: bl 0x001c1644         │ r0 = getEventGrpPointAddr(0)
// 001be9e2: movs r3, #0x0
// 001be9e4: mov r4, r0            │ r4 = grp (the event-group pointer)
// 001be9e6: mov r1, r4            │ r1 = grp
// 001be9e8: mov r0, r3            │ r0 = 0
// 001be9ea: str r3, [r5,#0x10]    │ deadLineFlg = 0   (base + 0x10)
// 001be9ec: str r3, [r5,#0xc]     │ deadLineEvent = 0 (base + 0x0c)
// 001be9ee: bl 0x001bb680         │ checkEventListUse(0, grp)
// 001be9f2: cbnz r0, 0x001be9f8   │ grp not in use -> return
// 001be9f4: pop.w {...,pc}        │ return
// ── main ────────────────────────────────────────────────────────────────────
// 001be9f8: ldrsh.w r6, [r4,#0x0] │ A = (int16)(grp + 0x00) — the group's
//                                 │  station word
// 001be9fc: movw r8, #0x458
// 001bea00: bl 0x0020ecfc         │ r0 = trStGetEndStation()
// 001bea04: bl 0x002103d0         │ r0 = trStGetMainStationEvent(r0)
// 001bea08: subs r7, r6, #0x2     │ r7 = A - 2 (the backward stop bound)
// 001bea0a: ldr r4, [r0,#0x4]     │ r4 = *(msv + 4) — the main-station
//                                 │  event list's FIRST event
// 001bea0c: adds r6, #0x2         │ r6 = A + 2 (the forward stop bound)
// 001bea0e: movt r8, #0x6f        │ r8 = 0x6f0458 (_RunDir)
// 001bea12: b 0x001bea24          │ -> loop head
// ── forward branch (_RunDir > 0) ────────────────────────────────────────────
// 001bea14: cmp r2, r6            │ B (event station) vs A + 2 (SIGNED)
// 001bea16: bgt 0x001bea52        │ B > A + 2 -> return (STOP)
// 001bea18: ldrsh.w r2, [r4,#0x8] │ type = (int16)(event + 0x08)
// 001bea1c: cmp r2, #0x17
// 001bea1e: beq 0x001bea4c        │ type == 0x17 -> deadLineEvent = event
// 001bea20: add.w r4, r4, r3,lsl#2│ event += _RunDir * 36 (r3 = _RunDir*9)
//                                 │  -> loop head (fall through to 0x...a24?
//                                 │  no — 0x1bea20 falls into 0x1bea24)
// ── loop head ───────────────────────────────────────────────────────────────
// 001bea24: movs r0, #0x0
// 001bea26: mov r1, r4            │ r1 = event
// 001bea28: bl 0x001bb680         │ checkEventListUse(0, event)
// 001bea2c: cmp r0, #0x0
// 001bea2e: beq 0x001be9f4        │ event not in use -> return (STOP)
// 001bea30: ldr.w r3, [r8,#0x0]   │ r3 = _RunDir
// 001bea34: ldrsh.w r2, [r4,#0x0] │ B = (int16)(event + 0x00)
// 001bea38: cmp r3, #0x0          │ _RunDir vs 0
// 001bea3a: add.w r3, r3, r3,lsl#3│ r3 = _RunDir * 9 (flags PRESERVED from
//                                 │  the cmp — `add.w` is the no-flag T32)
// 001bea3e: bgt 0x001bea14        │ _RunDir > 0 -> forward branch
// ── backward branch (_RunDir <= 0) ──────────────────────────────────────────
// 001bea40: cmp r2, r7            │ B vs A - 2 (SIGNED)
// 001bea42: blt 0x001be9f4        │ B < A - 2 -> return (STOP)
// 001bea44: ldrsh.w r2, [r4,#0x8] │ type = (int16)(event + 0x08)
// 001bea48: cmp r2, #0x17
// 001bea4a: bne 0x001bea20        │ type != 0x17 -> advance (loop head)
// ── hit / return tails ──────────────────────────────────────────────────────
// 001bea4c: str r4, [r5,#0xc]     │ deadLineEvent = event (the type-0x17 hit)
// 001bea4e: pop.w {...,pc}        │ return
// 001bea52: pop.w {...,pc}        │ return
//
// Decompiler output (control flow identical; the `add.w r3, r3, r3, lsl #3`
// no-flag detail and the forward/backward split are confirmed by the disasm):
//
//   void setDeadLineEventPointTop(void) {
//     getStationStatus();
//     EVENT_TAG* grp = getEventGrpPointAddr(0);
//     deadLineFlg = 0;          // base + 0x10
//     deadLineEvent = 0;        // base + 0x0c
//     if (checkEventListUse(0, grp) == 0) return;
//     int A = (short)grp->unknown_00;        // +0x00
//     void* msv = trStGetMainStationEvent(trStGetEndStation());
//     EVENT_TAG* ev = *(EVENT_TAG**)(msv + 4);
//     for (;;) {
//       if (checkEventListUse(0, ev) == 0) return;
//       int B = (short)ev->unknown_00;       // +0x00
//       if (_RunDir < 1) {                   // backward
//         if (B < A - 2) return;
//       } else {                              // forward
//         if (A + 2 < B) return;
//       }
//       if ((short)ev->type == 0x17) { deadLineEvent = ev; return; }  // +0x08
//       ev = ev + _RunDir;                   // 36-byte EVENT_TAG stride
//     }
//   }
//
// ── Process-global layout (32-bit ARM, verified) ────────────────────────────
//   0x6d2e50  deadline base  — deadLineEvent (u32 event ptr) at +0x0c,
//                              deadLineFlg (int32) at +0x10.
//   0x6f0458  _RunDir        — the run direction (int32, +1 forward / -1
//                              backward in practice); the stride is
//                              _RunDir * 36 bytes.
//
// ── Callee side-effects (seams) ─────────────────────────────────────────────
//   getStationStatus         @ 0x0020ec08: void().
//   getEventGrpPointAddr     @ 0x001c1644: u32(int grp=0) — the event-group
//                              pointer (32-bit).
//   checkEventListUse        @ 0x001bb680: int(int grp=0, u32 event) —
//                              non-zero iff the event is in use.
//   trStGetEndStation        @ 0x0020ecfc: int().
//   trStGetMainStationEvent  @ 0x002103d0: u32(int) — the main-station event
//                              structure; its FIRST event is the u32 at +4.
//
// ── Traps ───────────────────────────────────────────────────────────────────
//  * The forward/backward split is `cmp r3,_RunDir; bgt` (SIGNED): forward
//    is _RunDir > 0, backward is _RunDir <= 0 (NOT _RunDir < 0). The
//    decompiler's `_RunDir < 1` is the same cut.
//  * `add.w r3, r3, r3, lsl #3` (0x1bea3a) is the no-flag T32 form — it does
//    NOT clobber the `cmp r3, #0` flags that the following `bgt` tests. The
//    branch is on _RunDir, not on _RunDir*9.
//  * A/B and the stop bounds are SIGNED 16-bit halfwords (ldrsh) compared as
//    signed 32-bit ints; A±2 is computed in 32-bit (A in [-32768,32767]).
//  * The stride is _RunDir * 36 (EVENT_TAG = 36 bytes); the decompiler's
//    `ev + _RunDir` is 36-byte pointer arithmetic.
//
// ── Porting conventions (matching map_free.h / allmenu_x_button.h) ──────────
//  * The original is a 32-bit ARM binary; the 32-bit addresses above are the
//    audit trail. What is preserved byte-exactly is the BEHAVIOUR: the exact
//    operation sequence and its arguments, in the original's address order.
//  * Event pointers are 32-bit (u32) in the original; the port keeps them as
//    uint32_t and zero-extends only when dereferencing (the host mirror keeps
//    the event tables below 4GB — the byte-exact test uses a MAP_32BIT
//    region, the same convention as cursor2_move_test).
//  * The 5 callees are SEAMS (bindable function pointers); the two
//    process-globals (the deadline base, _RunDir) are SEAMS (bindable slot
//    pointers). An unbound callee is treated as a no-op / zero return; an
//    unbound global is treated as the zero/null value.
//  * Hardening (not in the original, noted per site): a null group / msv /
//    base returns instead of faulting (the original would read through them).
//
// ── UNBOUND in the host (not live) ──────────────────────────────────────────
//  The stub dgf::setDeadLineEventPointTop() in native_ports.h stays no-op; at
//  integration a forwarder calls impl_setDeadLineEventPointTop() as-is (the
//  signature matches the stub: no parameters). The seams are bound there.
//  Until then the byte-exact test (tests/set_dead_line_event_point_top_test.
//  cpp) is the only consumer; it supplies the fixtures.
#pragma once

#include <cstddef>
#include <cstdint>

namespace dgf {

namespace set_dead_line_detail {

// ── Function seams (original addresses, exact call shapes) ──────────────────
using GetStationStatusFn = void (*)();               // 0x0020ec08
inline GetStationStatusFn s_getStationStatus = nullptr;
inline void bindGetStationStatus(GetStationStatusFn f) {
    s_getStationStatus = f;
}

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

using TrStGetEndStationFn = int (*)();               // 0x0020ecfc
inline TrStGetEndStationFn s_trStGetEndStation = nullptr;
inline void bindTrStGetEndStation(TrStGetEndStationFn f) {
    s_trStGetEndStation = f;
}

using TrStGetMainStationEventFn = uint32_t (*)(int); // 0x002103d0
inline TrStGetMainStationEventFn s_trStGetMainStationEvent = nullptr;
inline void bindTrStGetMainStationEvent(TrStGetMainStationEventFn f) {
    s_trStGetMainStationEvent = f;
}

// ── Global-data seams (bindable slot pointers; 32-bit addresses in comments) ─
inline uint8_t* p_deadLineGrp = nullptr;  // 0x6d2e50 (deadLineEvent @+0x0c,
                                          //   deadLineFlg @+0x10)
inline int32_t* p_runDir = nullptr;       // 0x6f0458 (_RunDir)

// Zero-extend a 32-bit event/structure pointer to a host read pointer.
inline const uint8_t* ev(const uint32_t p) {
    return reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(p));
}

}  // namespace set_dead_line_detail

// ── setDeadLineEventPointTop (0x1be9cd) — the byte-exact port ───────────────
// No parameter (the original reads only process-globals), so the impl takes
// none (the native_ports.h forwarder calls impl_setDeadLineEventPointTop()
// as-is).
inline void impl_setDeadLineEventPointTop() {
    namespace d = set_dead_line_detail;
    uint8_t* base = d::p_deadLineGrp;

    // 001be9d4: getStationStatus().
    if (d::s_getStationStatus) d::s_getStationStatus();

    // 001be9de: grp = getEventGrpPointAddr(0).
    const uint32_t grp =
        d::s_getEventGrpPointAddr ? d::s_getEventGrpPointAddr(0) : 0;

    // 001be9ea/0x1be9ec: deadLineFlg = 0; deadLineEvent = 0.
    // Hardening: an unbound base skips the stores (the original would fault).
    if (base) {
        *reinterpret_cast<int32_t*>(base + 0x10) = 0;
        *reinterpret_cast<uint32_t*>(base + 0x0c) = 0;
    }

    // 001be9ee: checkEventListUse(0, grp) == 0 -> return.
    if (!d::s_checkEventListUse || d::s_checkEventListUse(0, grp) == 0)
        return;
    // Hardening: a null group returns (the original would ldrsh through it).
    if (grp == 0) return;

    // 001be9f8: A = (int16)(grp + 0x00) — the group's station word.
    const int A = *reinterpret_cast<const int16_t*>(d::ev(grp));

    // 001bea00/0x1bea04: msv = trStGetMainStationEvent(trStGetEndStation()).
    const int endSt = d::s_trStGetEndStation ? d::s_trStGetEndStation() : 0;
    const uint32_t msv = d::s_trStGetMainStationEvent
                             ? d::s_trStGetMainStationEvent(endSt)
                             : 0;
    // Hardening: a null msv returns (the original would ldr through it).
    if (msv == 0) return;

    // 001bea0a: ev = *(msv + 4) — the main-station list's first event.
    uint32_t ev32 = *reinterpret_cast<const uint32_t*>(d::ev(msv) + 4);

    const int runDir = d::p_runDir ? *d::p_runDir : 0;

    for (;;) {
        // 001bea28: checkEventListUse(0, ev) == 0 -> return.
        if (!d::s_checkEventListUse || d::s_checkEventListUse(0, ev32) == 0)
            return;
        // Hardening: a null event returns (the original would ldrsh through it).
        if (ev32 == 0) return;
        const uint8_t* e = d::ev(ev32);

        // 001bea34: B = (int16)(event + 0x00).
        const int B = *reinterpret_cast<const int16_t*>(e);
        // 001bea44/0x1bea18: type = (int16)(event + 0x08).
        const int type = *reinterpret_cast<const int16_t*>(e + 8);

        if (runDir > 0) {
            // 001bea14/0x1bea16: B > A + 2 (SIGNED) -> return.
            if (B > A + 2) return;
        } else {
            // 001bea40/0x1bea42: B < A - 2 (SIGNED) -> return.
            if (B < A - 2) return;
        }
        // 001bea1c/0x1bea48/0x1bea4c: type == 0x17 -> deadLineEvent = ev.
        if (type == 0x17) {
            if (base) *reinterpret_cast<uint32_t*>(base + 0x0c) = ev32;
            return;
        }
        // 001bea20: ev += _RunDir * 36 (32-bit stride).
        ev32 = ev32 + static_cast<uint32_t>(runDir * 36);
    }
}

}  // namespace dgf
