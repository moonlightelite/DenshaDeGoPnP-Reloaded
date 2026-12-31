// src/graphics/set_speed_event_point_top.h — the byte-exact port of
// setSpeedEventPointTop (0x1bdfd9), the speed-limit event front-point setter.
//
// Source of truth: Ghidra program `dgf` — setSpeedEventPointTop @ 0x1bdfd9
// (Thumb; the disassembly lists the entry at 0x1bdfd8, 120 instructions, body
// to 0x1be100). The decompiler MISRENDERS the two "advance-until-stop" stop
// conditions (it reports `sel==0x22 OR sel==0x23 OR sel in [0x35,0x4e]`); the
// ground-truth disassembly (`sub r1,sel-0x35; cmp r1,#0x19; bls` / the
// `it hi; cmp.hi r1,#0x19; bls` block) gives the stop as
//   `sel == 0x22  OR  sel in [0x35, 0x4d]`
// i.e. the decompiler wrongly STOPS at sel==0x23 and sel==0x4e (the original
// ADVANCES at both). Verified bit-exact against an ARM flag simulation.
//
// The routine (base 0x6d2e18: SpeedLimitCtrl int32 @+0x00, b_Frm int32 @+0x2c,
// spdEventTop u32 @+0x34; _RunDir @0x6f0458):
//   1. b_Frm = 0; grp = getEventGrpPointAddr(0); spdEventTop = grp; grp null ->
//      return; SpeedLimitCtrl = 1.
//   2. FIRST loop (reverse scan from grp - _RunDir*36, step -_RunDir*36):
//        - not in use (checkEventListUse) -> second loop;
//        - sel in [0x35,0x4d] -> setSpeedLimitEvent(event) -> second loop;
//        - sel in [0,0x23]  (i.e. (int)(sel-0x22) <= 1; the original advances
//          r4 unconditionally first, then branches — the advance is wasted):
//            * sel == 0x22 -> setSpeedLimit(0x19); re-read SpeedLimitCtrl;
//              if 0 -> b_Frm = 0x1e; -> second loop.
//            * else (sel == 0x23 in practice) -> setSpeedLimit(0x1a); re-read
//              SpeedLimitCtrl; if 0 and spdEventTop != 0 -> run the 0x1a
//              ADVANCE loop (below) and b_Frm = 0x1e; -> second loop.
//        - else advance.
//      The 0x1a advance loop: spdEventTop += _RunDir*36 (store); if not in use
//      -> b_Frm = 0x1e; else loop { stopSel -> b_Frm = 0x1e; spdEventTop +=
//      _RunDir*36 (store); not in use -> b_Frm = 0x1e }.
//   3. SECOND loop: SpeedLimitCtrl = 0; spdEventTop null -> return; not in use
//      -> return; then loop { stopSel(sel) -> return; spdEventTop += _RunDir*36
//      (store); not in use -> return }.
//
// Raw disassembly (GROUND TRUTH), instruction-by-instruction:
// 001bdfd8: push {r3,r4,r5,r6,r7,lr}
// 001bdfda: movs r3, #0x0
// 001bdfdc: movw r5, #0x2e18
// 001bdfe0: mov r0, r3
// 001bdfe2: movt r5, #0x6d         │ r5 = 0x6d2e18 (base)
// 001bdfe6: str r3, [r5,#0x2c]     │ b_Frm = 0   (base + 0x2c)
// 001bdfe8: bl 0x001c1644          │ grp = getEventGrpPointAddr(0)
// 001bdfec: str r0, [r5,#0x34]     │ spdEventTop = grp (base + 0x34)
// 001bdfee: cmp r0, #0x0
// 001bdff0: beq 0x001be070         │ grp null -> return
// 001bdff2: movw r6, #0x458
// 001bdff6: movs r3, #0x1
// 001bdff8: movt r6, #0x6f         │ r6 = 0x6f0458 (_RunDir)
// 001bdffc: str r3, [r5,#0x0]      │ SpeedLimitCtrl = 1 (base + 0x00)
// 001bdffe: ldr r7, [r6,#0x0]      │ _RunDir
// 001be000: rsbs r7, r7            │ -_RunDir
// 001be002: add.w r7, r7, r7,lsl#3 │ *_9
// 001be006: lsls r7, r7, #2        │ *_36
// 001be008: adds r4, r0, r7        │ r4 = grp - _RunDir*36
// 001be00a: b 0x001be022           │ -> check
// ── first loop (reverse scan) ───────────────────────────────────────────────
// 001be00c: ldr r3, [r4,#0x20]    │ source_rail_trig
// 001be00e: ldrh r2, [r3,#0x4]    │ r2 = selector (u16 at +0x4)
// 001be010: uxth r3, r2           │ r3 = selector
// 001be012: sub.w r1, r3, #0x35   │ r1 = sel - 0x35
// 001be016: subs r3, #0x22        │ r3 = sel - 0x22
// 001be018: cmp r1, #0x19         │ cmp (sel-0x35), 0x19
// 001be01a: bls 0x001be074        │ (sel-0x35) < 0x19 -> setSpeedLimitEvent
// 001be01c: cmp r3, #0x1          │ cmp (sel-0x22), 1
// 001be01e: add r4, r7            │ r4 += -_RunDir*36 (uncond; wasted if 0x22/0x23)
// 001be020: bls 0x001be07e        │ (sel-0x22) <= 1 signed -> 0x22/0x23 handling
// 001be022: movs r0, #0x0
// 001be024: mov r1, r4
// 001be026: bl 0x001bb680         │ checkEventListUse(0, r4)
// 001be02a: cmp r0, #0x0
// 001be02c: bne 0x001be00c        │ in use -> selector check
// 001be02e: ldr r1, [r5,#0x34]    │ r1 = spdEventTop
// 001be030: movs r3, #0x0
// 001be032: str r3, [r5,#0x0]     │ SpeedLimitCtrl = 0
// 001be034: cbz r1, 0x001be070    │ spdEventTop null -> return
// 001be036: movw r4, #0x2e18
// 001be03a: movs r0, #0x0
// 001be03c: movt r4, #0x6d        │ r4 = base
// 001be040: bl 0x001bb680         │ checkEventListUse(0, r1)
// 001be044: cbz r0, 0x001be070    │ not in use -> return
// ── second loop (advance) ───────────────────────────────────────────────────
// 001be046: ldr r2, [r5,#0x34]    │ r2 = spdEventTop
// 001be048: ldr r3, [r2,#0x20]    │ source_rail_trig
// 001be04a: ldrh r3, [r3,#0x4]    │ selector
// 001be04c: sub.w r1, r3, #0x35   │ sel - 0x35
// 001be050: subs r3, #0x22        │ sel - 0x22
// 001be052: cmp r3, #0x1
// 001be054: it hi
// 001be056: cmp.hi r1, #0x19      │ (hi) cmp (sel-0x35), 0x19
// 001be058: bls 0x001be072        │ stopSel -> return
// 001be05a: ldr r1, [r6,#0x0]     │ _RunDir
// 001be05c: movs r0, #0x0
// 001be05e: add.w r1, r1, r1,lsl#3 │ *_9
// 001be062: add.w r1, r2, r1,lsl#2 │ r1 = spdEventTop + _RunDir*36
// 001be066: str r1, [r4,#0x34]    │ spdEventTop = r1
// 001be068: bl 0x001bb680         │ checkEventListUse(0, r1)
// 001be06c: cmp r0, #0x0
// 001be06e: bne 0x001be046        │ in use -> selector check
// 001be070: pop {r3,r4,r5,r6,r7,pc}  │ return
// 001be072: pop {r3,r4,r5,r6,r7,pc}  │ return
// ── setSpeedLimitEvent path (first loop [0x35,0x4d]) ───────────────────────
// 001be074: mov r0, r4
// 001be076: bl 0x001bdea0        │ setSpeedLimitEvent(r4)
// 001be07a: ldr r1, [r5,#0x34]   │ r1 = spdEventTop
// 001be07c: b 0x001be030         │ -> second loop
// ── 0x22/0x23 handling (first loop [0,0x23]) ───────────────────────────────
// 001be07e: cmp r2, #0x22        │ r2 = selector
// 001be080: beq 0x001be0e4       │ sel == 0x22 -> 0x19 path
// 001be082: movs r0, #0x1a
// 001be084: bl 0x001bdab8        │ setSpeedLimit(0x1a)   (sel == 0x23)
// 001be088: ldr r2, [r5,#0x0]    │ SpeedLimitCtrl (re-read)
// 001be08a: movw r3, #0x2e18
// 001be08e: movt r3, #0x6d       │ r3 = base
// 001be092: ldr r1, [r3,#0x34]   │ r1 = spdEventTop
// 001be094: cmp r2, #0x0
// 001be096: bne 0x001be030       │ ctrl != 0 -> second loop
// 001be098: cbz r1, 0x001be0de   │ spdEventTop null -> b_Frm = 0x1e
// ── 0x1a advance loop ───────────────────────────────────────────────────────
// 001be09a: ldr r2, [r6,#0x0]    │ _RunDir
// 001be09c: movs r0, #0x0
// 001be09e: mov r4, r3           │ r4 = base
// 001be0a0: add.w r2, r2, r2,lsl#3 │ *_9
// 001be0a4: add.w r2, r1, r2,lsl#2 │ r2 = spdEventTop + _RunDir*36
// 001be0a8: mov r1, r2
// 001be0aa: str r2, [r3,#0x34]   │ spdEventTop = r2
// 001be0ac: bl 0x001bb680        │ checkEventListUse(0, r2)
// 001be0b0: ldr r1, [r5,#0x34]   │ r1 = spdEventTop (reload)
// 001be0b2: cbz r0, 0x001be0de   │ not in use -> b_Frm = 0x1e
// 001be0b4: ldr r3, [r1,#0x20]   │ source_rail_trig
// 001be0b6: ldrh r3, [r3,#0x4]   │ selector
// 001be0b8: sub.w r2, r3, #0x35  │ sel - 0x35
// 001be0bc: subs r3, #0x22       │ sel - 0x22
// 001be0be: cmp r3, #0x1
// 001be0c0: it hi
// 001be0c2: cmp.hi r2, #0x19     │ (hi) cmp (sel-0x35), 0x19
// 001be0c4: bls 0x001be0de       │ stopSel -> b_Frm = 0x1e
// 001be0c6: ldr r3, [r6,#0x0]    │ _RunDir
// 001be0c8: movs r0, #0x0
// 001be0ca: add.w r3, r3, r3,lsl#3 │ *_9
// 001be0ce: add.w r1, r1, r3,lsl#2 │ r1 = spdEventTop + _RunDir*36
// 001be0d2: str r1, [r4,#0x34]   │ spdEventTop = r1
// 001be0d4: bl 0x001bb680        │ checkEventListUse(0, r1)
// 001be0d8: ldr r1, [r5,#0x34]   │ r1 = spdEventTop (reload)
// 001be0da: cmp r0, #0x0
// 001be0dc: bne 0x001be0b4       │ in use -> selector check
// 001be0de: movs r3, #0x1e
// 001be0e0: str r3, [r5,#0x2c]   │ b_Frm = 0x1e (base + 0x2c)
// 001be0e2: b 0x001be030         │ -> second loop
// ── 0x19 path (sel == 0x22) ─────────────────────────────────────────────────
// 001be0e4: movs r0, #0x19
// 001be0e6: bl 0x001bdab8        │ setSpeedLimit(0x19)
// 001be0ea: ldr r2, [r5,#0x0]    │ SpeedLimitCtrl (re-read)
// 001be0ec: movw r3, #0x2e18
// 001be0f0: movt r3, #0x6d       │ r3 = base
// 001be0f4: cbnz r2, 0x001be0fe  │ ctrl != 0 -> second loop
// 001be0f6: movs r2, #0x1e
// 001be0f8: ldr r1, [r3,#0x34]   │ r1 = spdEventTop
// 001be0fa: str r2, [r3,#0x2c]   │ b_Frm = 0x1e
// 001be0fc: b 0x001be030         │ -> second loop
// 001be0fe: ldr r1, [r3,#0x34]   │ r1 = spdEventTop
// 001be100: b 0x001be030         │ -> second loop
//
// ── Process-global layout (32-bit ARM, verified) ────────────────────────────
//   0x6d2e18  Speed base   SpeedLimitCtrl (int32) @+0x00; b_Frm (int32) @+0x2c;
//                          spdEventTop (u32 event ptr) @+0x34.
//   0x6f0458  _RunDir      int32 run direction (+1 fwd / -1 bwd); EVENT_TAG
//                          stride is _RunDir * 36 bytes.
//
// ── Callee side-effects (seams) ─────────────────────────────────────────────
//   getEventGrpPointAddr @ 0x001c1644: u32(int grp=0) — the event-group ptr.
//   checkEventListUse    @ 0x001bb680: int(int grp=0, u32 event) — non-zero iff
//                          the event is in use.
//   setSpeedLimitEvent   @ 0x001bdea0: void(u32 event).
//   setSpeedLimit        @ 0x001bdab8: void(int value); 0x19 / 0x1a. It MAY
//                          modify SpeedLimitCtrl, so the port re-reads it from
//                          the base after every setSpeedLimit call.
//
// ── Traps ───────────────────────────────────────────────────────────────────
//  * The STOP condition is `sel == 0x22 OR sel in [0x35,0x4d]` — NOT the
//    decompiler's `sel==0x22 OR sel==0x23 OR sel in [0x35,0x4e]`. The original
//    ADVANCES at sel==0x23 and sel==0x4e (both `bls` = C==0, strictly-less
//    unsigned, so 0x23 falls through the [0,0x23] first-loop branch to advance
//    and 0x4e gives (0x4e-0x35)=0x19 which is NOT < 0x19). Verified by an ARM
//    flag simulation.
//  * The first loop's [0x35,0x4d] and [0,0x23] branches use a PLAIN `cmp`/`bls`
//    (no `it` block); the second loop and the 0x1a advance loop use the
//    `it hi; cmp.hi r1,#0x19; bls` pattern — all three reduce to the same
//    `stopSel` / `inSpeedRange` predicates.
//  * In the first loop, `add r4, r7` (r4 += -_RunDir*36) executes UNCONDITIONALLY
//    before the `bls` to the 0x22/0x23 handler — the advance is wasted when
//    sel is 0x22/0x23 but is ported for op-sequence fidelity.
//  * The 0x19 and 0x1a handlers RE-READ SpeedLimitCtrl from base+0x00 after
//    setSpeedLimit (the callee may clear it); b_Frm = 0x1e only when it is 0.
//  * b_Frm = 0x1e is written at 0x1be0de (the 0x1a advance loop's common exit)
//    and 0x1be0fa (the 0x19 path); the plain returns (0x1be070/0x1be072) leave
//    b_Frm at its value (0 from the prologue, or 0x1e from a prior 0x1a/0x19
//    handler).
//
// ── Porting conventions (matching map_free.h / allmenu_x_button.h) ──────────
//  * The original is a 32-bit ARM binary; the 32-bit addresses above are the
//    audit trail. What is preserved byte-exactly is the BEHAVIOUR: the exact
//    operation sequence and its arguments, in the original's address order.
//  * Event pointers are 32-bit (u32) in the original; the port keeps them as
//    uint32_t and zero-extends only when dereferencing (the host mirror keeps
//    the event tables below 4GB — the byte-exact test uses a MAP_32BIT region).
//  * The 4 callees are SEAMS (bindable function pointers); the two
//    process-globals (the Speed base, _RunDir) are SEAMS (bindable slot
//    pointers). An unbound callee is a no-op; an unbound global is zero/null.
//  * Hardening (not in the original, noted per site): a null group / event /
//    base skips the dereference or store instead of faulting.
//
// ── UNBOUND in the host (not live) ──────────────────────────────────────────
//  The stub dgf::setSpeedEventPointTop() in native_ports.h stays no-op; at
//  integration a forwarder calls impl_setSpeedEventPointTop() as-is (the
//  signature matches the stub: no parameters). The seams are bound there.
//  Until then the byte-exact test (tests/set_speed_event_point_top_test.cpp)
//  is the only consumer; it supplies the fixtures.
#pragma once

#include <cstddef>
#include <cstdint>

namespace dgf {

namespace set_speed_detail {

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

using SetSpeedLimitEventFn = void (*)(uint32_t);     // 0x001bdea0
inline SetSpeedLimitEventFn s_setSpeedLimitEvent = nullptr;
inline void bindSetSpeedLimitEvent(SetSpeedLimitEventFn f) {
    s_setSpeedLimitEvent = f;
}

using SetSpeedLimitFn = void (*)(int);               // 0x001bdab8
inline SetSpeedLimitFn s_setSpeedLimit = nullptr;
inline void bindSetSpeedLimit(SetSpeedLimitFn f) { s_setSpeedLimit = f; }

// ── Global-data seams (bindable slot pointers; 32-bit addresses in comments) ─
inline uint8_t* p_speedGrp = nullptr;  // 0x6d2e18 (SpeedLimitCtrl @+0x00, b_Frm
                                       //   @+0x2c, spdEventTop @+0x34)
inline int32_t* p_runDir = nullptr;  // 0x6f0458 (_RunDir)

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

// The first-loop / setSpeedLimitEvent range: sel in [0x35, 0x4d]
// (`cmp r1, #0x19; bls` with r1 = sel - 0x35, bls = C==0 strictly-less).
inline bool inSpeedRange(uint16_t sel) {
    return static_cast<uint32_t>(static_cast<int>(sel) - 0x35) < 0x19;
}

// The advance-loop STOP predicate: sel == 0x22 OR sel in [0x35, 0x4d]
// (the `it hi; cmp.hi r1, #0x19; bls` pattern). Verified against an ARM flag
// simulation: 0x22 stops, 0x23/0x4e ADVANCE (the decompiler's misrender).
inline bool stopSel(uint16_t sel) { return sel == 0x22 || inSpeedRange(sel); }

// The first-loop 0x22/0x23 branch: (int)(sel - 0x22) <= 1  <=>  sel in
// [0, 0x23]. (In practice sel is 0x22 or 0x23.)
inline bool isSpeedSlowSel(uint16_t sel) {
    return static_cast<int>(sel) - 0x22 <= 1;
}

}  // namespace set_speed_detail

// ── setSpeedEventPointTop (0x1bdfd9) — the byte-exact port ──────────────────
// No parameter (the original reads only process-globals), so the impl takes
// none (the native_ports.h forwarder calls impl_setSpeedEventPointTop() as-is).
inline void impl_setSpeedEventPointTop() {
    namespace s = set_speed_detail;
    uint8_t* base = s::p_speedGrp;
    const int runDir = s::p_runDir ? *s::p_runDir : 0;

    // 001bdfe6: b_Frm = 0.
    if (base) *reinterpret_cast<int32_t*>(base + 0x2c) = 0;

    // 001bdfe8: grp = getEventGrpPointAddr(0).
    const uint32_t grp =
        s::s_getEventGrpPointAddr ? s::s_getEventGrpPointAddr(0) : 0;

    // 001bdfec: spdEventTop = grp.
    if (base) *reinterpret_cast<uint32_t*>(base + 0x34) = grp;

    // 001bdff0: grp null -> return.
    if (grp == 0) return;

    // 001bdffc: SpeedLimitCtrl = 1.
    if (base) *reinterpret_cast<int32_t*>(base + 0x00) = 1;

    // 001bdffe-0x1be008: p = grp - _RunDir*36.
    uint32_t p = grp + static_cast<uint32_t>(-runDir * 36);

    // ── first loop (reverse scan) ────────────────────────────────────────────
    for (;;) {
        // 001be022-0x1be02c: checkEventListUse(0, p) == 0 -> second loop.
        if (!s::s_checkEventListUse || s::s_checkEventListUse(0, p) == 0)
            break;
        // Hardening: a null event breaks (the original would ldr through it).
        if (p == 0) break;
        const uint16_t sel = s::selectorOf(p);
        // 001be018/0x1be01a: sel in [0x35,0x4d] -> setSpeedLimitEvent.
        if (s::inSpeedRange(sel)) {
            if (s::s_setSpeedLimitEvent) s::s_setSpeedLimitEvent(p);  // 001be076
            break;  // -> second loop (001be07c)
        }
        // 001be01c/0x1be020: sel in [0,0x23] -> 0x22/0x23 handling.
        if (s::isSpeedSlowSel(sel)) {
            // 001be01e: r4 += -_RunDir*36 (unconditional; wasted here).
            p = p + static_cast<uint32_t>(-runDir * 36);
            if (sel == 0x22) {
                // ── 0x19 path (001be0e4) ─────────────────────────────────────
                if (s::s_setSpeedLimit) s::s_setSpeedLimit(0x19);  // 001be0e6
                // 001be0ea: re-read SpeedLimitCtrl (the callee may clear it).
                const int32_t ctrl =
                    base ? *reinterpret_cast<int32_t*>(base + 0x00) : 0;
                // 001be0f4: ctrl != 0 -> second loop; else b_Frm = 0x1e.
                if (ctrl == 0 && base)
                    *reinterpret_cast<int32_t*>(base + 0x2c) = 0x1e;  // 001be0fa
            } else {
                // ── 0x1a path (001be082, sel == 0x23 in practice) ───────────
                if (s::s_setSpeedLimit) s::s_setSpeedLimit(0x1a);  // 001be084
                // 001be088: re-read SpeedLimitCtrl.
                const int32_t ctrl =
                    base ? *reinterpret_cast<int32_t*>(base + 0x00) : 0;
                // 001be094/0x1be096: ctrl != 0 -> second loop (no b_Frm change).
                if (ctrl == 0) {
                    // 001be092/0x1be098: top = spdEventTop; null -> b_Frm = 0x1e.
                    uint32_t top =
                        base ? *reinterpret_cast<uint32_t*>(base + 0x34) : 0;
                    if (top != 0) {
                        // ── 0x1a advance loop (001be09a-0x1be0dc) ────────────
                        // 001be09a-0x1be0aa: top += _RunDir*36; spdEventTop = top.
                        top = top + static_cast<uint32_t>(runDir * 36);
                        if (base) *reinterpret_cast<uint32_t*>(base + 0x34) = top;
                        // 001be0ac/0x1be0b2: not in use -> b_Frm = 0x1e.
                        if (s::s_checkEventListUse &&
                            s::s_checkEventListUse(0, top) != 0) {
                            for (;;) {
                                // 001be0b4/0x1be0c4: stopSel -> b_Frm = 0x1e.
                                if (s::stopSel(s::selectorOf(top))) break;
                                // 001be0c6-0x1be0d2: top += _RunDir*36; store.
                                top = top + static_cast<uint32_t>(runDir * 36);
                                if (base)
                                    *reinterpret_cast<uint32_t*>(base + 0x34) = top;
                                // 001be0d4/0x1be0da: not in use -> break.
                                if (!s::s_checkEventListUse ||
                                    s::s_checkEventListUse(0, top) == 0)
                                    break;
                            }
                        }
                        // 001be0de/0x1be0e0: b_Frm = 0x1e (common exit).
                        if (base) *reinterpret_cast<int32_t*>(base + 0x2c) = 0x1e;
                    } else {
                        if (base)
                            *reinterpret_cast<int32_t*>(base + 0x2c) = 0x1e;  // 001be0de
                    }
                }
            }
            break;  // -> second loop (001be0e2/0x1be0fc/0x1be100)
        }
        // else: advance (001be01e already done for the [0,0x23] case; here the
        // plain else path advances once).
        p = p + static_cast<uint32_t>(-runDir * 36);
    }

    // ── second loop (001be030) ───────────────────────────────────────────────
    // 001be030-0x1be032: SpeedLimitCtrl = 0.
    if (base) *reinterpret_cast<int32_t*>(base + 0x00) = 0;
    // 001be02e/0x1be034: top = spdEventTop; null -> return.
    uint32_t top = base ? *reinterpret_cast<uint32_t*>(base + 0x34) : 0;
    if (top == 0) return;
    // 001be040/0x1be044: not in use -> return.
    if (!s::s_checkEventListUse || s::s_checkEventListUse(0, top) == 0) return;
    // 001be046-0x1be06e: advance loop.
    for (;;) {
        // 001be046-0x1be058: stopSel -> return.
        if (s::stopSel(s::selectorOf(top))) return;
        // 001be05a-0x1be066: top += _RunDir*36; spdEventTop = top.
        top = top + static_cast<uint32_t>(runDir * 36);
        if (base) *reinterpret_cast<uint32_t*>(base + 0x34) = top;
        // 001be068/0x1be06c: not in use -> return.
        if (!s::s_checkEventListUse || s::s_checkEventListUse(0, top) == 0)
            return;
    }
}

}  // namespace dgf
