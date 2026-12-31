// src/graphics/map_tex_trans.h — the byte-exact port of MapTexTrans
// (0x1ef358), the per-frame stepper for the map texture transition.
//
// It is the sibling of SetMapTexTrans (0x1ef30d, the setup pass; see
// set_map_tex_trans.h). The two are driven from the stage texture-transition
// pipeline: SetMapTexTrans arms N section-texture transition slots (one per
// visible section texture, at most 10), and MapTexTrans is called every
// frame to advance them.
//
// Source of truth: Ghidra program `dgf` (image base 0x8000; the addresses
// below are as Ghidra names them). The disassembly below is GROUND TRUTH,
// verified instruction-by-instruction against the decompilation (both
// decompilers agree on the control flow; the listing fixes the table
// addressing, the in-loop re-reads, and the clamp branch encoding).
//
// For GetStageTransTexNum() > 0 (signed):
//   delta = getSpeed() * 0.01f
//   if (delta == 0.0f)  — the CLEAR pass: zero the phase word (+0x08) of
//     the first min(count, 10) slots.
//   else                — the STEPPER pass: for each of the first count
//     slots (NO cap at 10 — byte-exact; the original walks the 12-byte
//     slots unbounded):
//       phase += delta
//       if (phase < 1.0f)
//         slot.phase = phase                       (word 2 only)
//       else
//         tag   = *(_SectionTextureDatTag)         (re-read every iteration)
//         txm   = tag[i]                           (8-byte-stride table)
//         whole = (int32)phase                     (vcvt.s32.f32, truncates)
//         slot.phase  = phase - (float)whole
//         offset  = _RunDir * whole + slot.offset  (_RunDir re-read, MLA)
//         slot.offset = offset                     (always stored first)
//         if (offset > (int16)txm->width0)
//           { slot.offset = 1;        arg = 1; }
//         else if (offset < 0)
//           { slot.offset = width0-1; arg = width0-1; }
//         else
//           { arg = offset; }
//         TTRtransW_256(slot.trans_manager, arg)
//         win = WgpGetWin0(HwgpMain)               (HwgpMain re-read)
//         TxmAddTransPacket(win, txm, (int16)txm->texID0,
//                           (int16)txm->texID1, 0)
//
// The 12-byte slot (3 words) at 0x6dc9e8 + i*12 (shared with
// SetMapTexTrans — the session's mapTexTransData mirror):
//   +0x00  trans_manager  (u32 — passed whole to TTRtransW_256)
//   +0x04  offset         (i32 — the integer texture offset)
//   +0x08  phase          (float — the fractional texture offset)
//
// ── MapTexTrans @ 0x1ef358 (disassembly) ───────────────────────────────────
//   001ef358: push {r4,r5,r6,r7,r8,r9,r10,r11,lr}
//   001ef35c: vpush {d8}
//   001ef360: sub sp, #0xc
//   001ef362: bl 0x001a0f48                   count = GetStageTransTexNum()
//   001ef366: subs r7, r0, #0x0               r7 = count (sets flags)
//   001ef368: ble 0x001ef3c4                  count <= 0 -> done
//   001ef36a: vldr.32 s16, [pc,#0x11c]        s16 = 0.01f (0x3c23d70a)
//   001ef36e: bl 0x001b9d0c                   speed = getSpeed() (VFP s0)
//   001ef372: movs r2, #0x0                   r2 = 0
//   001ef374: vmul.f32 s16, s0, s16           delta = speed * 0.01f
//   001ef378: vcmpe.f32 s16, #0               delta == 0.0f? (sets flags)
//   001ef37c: vmrs apsr, fpscr
//   001ef380: bne 0x001ef3ce                  delta != 0 -> STEPPER
//
//   ── CLEAR pass (delta == 0.0f) — 0x1ef382..0x1ef3c2 ────────────────────
//   001ef382: movw r3, #0xc9e8 ┐
//   001ef388: movt r3, #0x6d   ┘ r3 = 0x6dc9e8 (&MapTexTransData)
//   001ef38c: str r2, [r3,#0x8]               slot0.phase = 0 (u32 store)
//   001ef386: cmp r7, #0x1 ; ble done         count > 1 ?
//   001ef392: str r2, [r3,#0x14]              slot1.phase = 0
//   001ef390: cmp r7, #0x2 ; ble done
//   001ef398: str r2, [r3,#0x20]              slot2.phase = 0
//   001ef396: cmp r7, #0x3 ; ble done
//   001ef39e: str r2, [r3,#0x2c]              slot3.phase = 0
//   001ef39c: cmp r7, #0x4 ; ble done
//   001ef3a4: str r2, [r3,#0x38]              slot4.phase = 0
//   001ef3a2: cmp r7, #0x5 ; ble done
//   001ef3aa: str r2, [r3,#0x44]              slot5.phase = 0
//   001ef3a8: cmp r7, #0x6 ; ble done
//   001ef3b0: str r2, [r3,#0x50]              slot6.phase = 0
//   001ef3ae: cmp r7, #0x7 ; ble done
//   001ef3b6: str r2, [r3,#0x5c]              slot7.phase = 0
//   001ef3b4: cmp r7, #0x8 ; ble done
//   001ef3bc: mov r1, r2                      r1 = 0
//   001ef3be: str r1, [r3,#0x68]              slot8.phase = 0
//   001ef3ba: cmp r7, #0x9 ; ble done
//   001ef3c2: str r1, [r3,#0x74]              slot9.phase = 0
//
//   ── STEPPER pass (delta != 0.0f) — 0x1ef3ce..0x001ef47a ────────────────
//   001ef3ce: ldr r4, [0x001ef48c]            r4 = &MapTexTransData (the
//                                                  literal pool, 0x6dc9e8)
//   001ef3d0: movs r5, #0x0                   i = 0
//   001ef3d2: movw r11, #0x564 ┐
//   001ef3e0: movt r11, #0x6f   ┘ r11 = 0x6f0564 (&_SectionTextureDatTag)
//   001ef3d6: movw r9, #0x458 ┐
//   001ef3e4: movt r9, #0x6f    ┘ r9  = 0x6f0458 (&_RunDir)
//   001ef3da: movw r8, #0x5a4 ┐
//   001ef3e8: movt r8, #0x6f    ┘ r8  = 0x6f05a4 (&HwgpMain)
//   001ef3de: mov r10, r5                     r10 = 0 (the 5th
//                                                  TxmAddTransPacket arg,
//                                                  via the stack)
//   001ef3ec: vmov.f32 s17, 0x3f800000        s17 = 1.0f
//   ┌ 001ef3f0: vldr.32 s15, [r4]             s15 = slot.phase
//   │  001ef3f4: vadd.f32 s15, s16, s15       s15 = delta + phase
//   │  001ef3f8: vcvt.s32.f32 s14, s15        s14 = (float)(int32)(s15),
//   │                                                  truncation toward 0
//   │  001ef3fc: vcmpe.f32 s15, s17           s15 < 1.0f? (sets flags)
//   │  001ef400: vmrs apsr, fpscr
//   │  001ef404: vcvt.f32.s32 s13, s14        s13 = (float)whole
//   │  001ef408: it mi
//   │  001ef40a: vstr.mi.32 s15, [r4]         phase < 1.0: store the phase
//   │  001ef40e: bmi 0x001ef474               phase < 1.0 -> tail
//   │  ; phase >= 1.0f:
//   │  001ef410: ldr.w r0, [r11]              tag = *_SectionTextureDatTag
//   │                                                  (re-read each iter)
//   │  001ef414: movs r1, #0x1                r1 = 1 (the clamp arg)
//   │  001ef416: ldr.w r3, [r4,#-0x4]         r3 = slot.offset (i32)
//   │  001ef41a: ldr.w r2, [r9]               r2 = _RunDir (i32, re-read)
//   │  001ef41e: ldr.w r6, [r0,r5,lsl#3]      r6 = tag[i] (TXM_HEAD*,
//   │                                                  stride 8)
//   │  001ef422: vmov r0, s14                 r0 = whole (i32)
//   │  001ef426: vsub.f32 s15, s15, s13       s15 = phase - (float)whole
//   │  001ef42a: mla r3, r2, r0, r3           r3 = _RunDir*whole + offset
//   │  001ef42e: ldrsh.w r2, [r6,#0x2]        r2 = (int16)txm->width0
//   │  001ef432: vstr.32 s15, [r4]            slot.phase = fraction
//   │  001ef436: cmp r3, r2                   newOffset vs width0
//   │  001ef438: str.w r3, [r4,#-0x4]         slot.offset = newOffset
//   │                                                  (ALWAYS stored)
//   │  001ef43c: it gt
//   │  001ef43e: str.w.gt r1, [r4,#-4]        newOffset > width0: offset = 1
//   │  001ef442: bgt 0x001ef452               (arg stays r1 = 1)
//   │  001ef444: subs r2, #0x1                r2 = width0 - 1
//   │  001ef446: cmp r3, #0x0                 newOffset vs 0 (sets flags)
//   │  001ef448: mov r1, r2                   r1 = width0 - 1
//   │  001ef44a: ite ge
//   │  001ef44c: mov.ge r1, r3                newOffset >= 0: arg = newOffset
//   │  001ef44e: str.w.lt r2, [r4,#-4]        newOffset < 0: offset = w0-1
//   │  001ef452: ldr.w r0, [r4,#-0x8]         r0 = slot.trans_manager
//   │  001ef456: bl 0x00214488                TTRtransW_256(transMgr, r1)
//   │  001ef45a: ldr.w r0, [r8]               r0 = HwgpMain (re-read)
//   │  001ef45e: bl 0x00196e1c                win = WgpGetWin0(HwgpMain)
//   │  001ef462: ldrsh.w r2, [r6,#0x6]        r2 = (int16)txm->texID0
//   │  001ef466: mov r1, r6                   r1 = txm
//   │  001ef468: ldrsh.w r3, [r6,#0xe]        r3 = (int16)txm->texID1
//   │  001ef46c: str.w r10, [sp,#0x0]         [sp] = 0 (the 5th arg)
//   │  001ef470: bl 0x001974c8                TxmAddTransPacket(win, txm,
//   │                                                      texID0, texID1, 0)
//   └  001ef474: adds r5, #0x1                i++
//       001ef476: adds r4, #0xc               slot = slot + 12
//       001ef478: cmp r7, r5                  count > i?
//       001ef47a: bgt 0x001ef3f0              loop
//   001ef47c: add sp, #0xc
//   001ef47e: vpop {d8}
//   001ef482: pop.w {r4,r5,r6,r7,r8,r9,r10,r11,pc}
//
// Notes:
// * The original does NOT cap the stepper loop at 10 (count comes from the
//   re-armed short; >10 would walk past the table). The port keeps the
//   original's bound (i < count) byte-exact, including that pathological
//   over-walk.
// * On the >= 1.0f path the observable store order is: slot.phase (the
//   fraction) -> slot.offset (the unclamped newOffset) -> the conditional
//   clamp overwrite of slot.offset -> TTRtransW_256 -> WgpGetWin0 ->
//   TxmAddTransPacket. The port preserves that order so a test seam
//   observing the slots mid-call sees the same sequence.
// * The 5th TxmAddTransPacket arg is the constant 0 (r10 = r5 = 0, set
//   before the loop, stored on the stack at 0x1ef46c).
//
// Seam conventions follow set_map_tex_trans.h: the p_* slot pointers are
// bound per call (session or test fixture), the function seams are
// bindable, and an unbound seam means "the original's call is skipped" (the
// state updates still run, so a test verifies them in isolation).

#pragma once

#include <cstddef>
#include <cstdint>

#include "maptxm.h"  // maptxm_detail::TxmHead (width0 +0x02, texID0 +0x06,
                     // texID1 +0x0e — the verified 32-bit offsets)

namespace dgf {

namespace map_tex_trans_detail {

// 0x6dc9e8: the MapTexTransData base — 10 slots of 12 bytes
// (0x6dc9e8..0x6dca61). Slot i: { u32 trans_manager; i32 offset; float
// phase; }.
inline uint8_t* p_mapTexTransData = nullptr;
inline void bindMapTexTransData(uint8_t* p) { p_mapTexTransData = p; }

// 0x6f0564: _SectionTextureDatTag — a u32 word holding a pointer to the
// 8-byte-stride TXM_HEAD table the stepper reads (re-read on every
// >= 1.0f iteration).
inline void** p_sectionTextureDatTag = nullptr;
inline void bindSectionTexDatTag(void** p) { p_sectionTextureDatTag = p; }

// 0x6f0458: _RunDir — an int32 word (+1 forward / -1 reverse), re-read on
// every >= 1.0f iteration.
inline int32_t* p_runDir = nullptr;
inline void bindRunDir(int32_t* p) { p_runDir = p; }

// 0x6f05a4: HwgpMain — a u32 word holding the H_WINGROUP*, re-read on every
// >= 1.0f iteration.
inline void** p_hwgpMain = nullptr;
inline void bindHwgpMain(void** p) { p_hwgpMain = p; }

// GetStageTransTexNum @ 0x1a0f48: () -> int32 (signed gate; <= 0 skips).
using GetStageTransTexNumFn = int32_t (*)();
inline GetStageTransTexNumFn s_getStageTransTexNum = nullptr;
inline void bindGetStageTransTexNum(GetStageTransTexNumFn f) {
    s_getStageTransTexNum = f;
}

// getSpeed @ 0x1b9d0c: () -> float (returned in VFP s0).
using GetSpeedFn = float (*)();
inline GetSpeedFn s_getSpeed = nullptr;
inline void bindGetSpeedFn(GetSpeedFn f) { s_getSpeed = f; }

// TTRtransW_256 @ 0x214488: (trans_manager, offset) -> void.
using TtrTransW256Fn = void (*)(void* transManager, int32_t offset);
inline TtrTransW256Fn s_ttrTransW256 = nullptr;
inline void bindTtrTransW256(TtrTransW256Fn f) { s_ttrTransW256 = f; }

// WgpGetWin0 @ 0x196e1c: (group) -> H_WIN*
//   00196e1c: ldr r3, [r0, #0x8]   the H_WINGROUP win array (+0x08)
//   00196e22: ldr r0, [r3, #0x0]   window 0
using WgpGetWin0Fn = void* (*)(void* group);
inline WgpGetWin0Fn s_wgpGetWin0 = nullptr;
inline void bindWgpGetWin0(WgpGetWin0Fn f) { s_wgpGetWin0 = f; }

// TxmAddTransPacket @ 0x1974c8: (hwin, txmHead, texID0, texID1, flag) ->
// void. flag = 0 here (the constant stored on the stack at 0x1ef46c); the
// original issues an extra WinAddTexFlush only when flag == 1.
using TxmAddTransPacketFn = void (*)(void* hwin, void* txmHead,
                                     int32_t texID0, int32_t texID1,
                                     int32_t flag);
inline TxmAddTransPacketFn s_txmAddTransPacket = nullptr;
inline void bindTxmAddTransPacketFn(TxmAddTransPacketFn f) {
    s_txmAddTransPacket = f;
}

}  // namespace map_tex_trans_detail

// 0x1ef358 MapTexTrans — the per-frame stepper. No parameters (the original
// reads only process globals, mirrored here as the seams above).
inline void impl_mapTexTrans() {
    namespace st = map_tex_trans_detail;

    // 0x1ef362/0x1ef366/0x1ef368: count = GetStageTransTexNum();
    // count <= 0 (signed) -> done.
    const int32_t count =
        st::s_getStageTransTexNum ? st::s_getStageTransTexNum() : 0;
    if (count <= 0) return;

    // 0x1ef36a/0x1ef36e/0x1ef374: delta = getSpeed() * 0.01f (the literal
    // 0.01f is 0x3c23d70a); 0x1ef378/0x1ef37c/0x1ef380: bne on
    // delta != 0.0f.
    const float speed = st::s_getSpeed ? st::s_getSpeed() : 0.0f;
    const float delta = speed * 0.01f;

    if (delta == 0.0f) {
        // The CLEAR pass — 0x1ef382..0x1ef3c2: zero the phase word (+0x08)
        // of the first min(count, 10) slots (the 10-step cmp/#1..#9 ladder;
        // slot0 is stored unconditionally).
        if (!st::p_mapTexTransData) return;
        uint8_t* base = st::p_mapTexTransData;
        for (int32_t i = 0; i < count && i < 10; ++i)
            *reinterpret_cast<uint32_t*>(base + i * 12 + 8) = 0;
        return;
    }

    // The STEPPER pass — 0x1ef3ce..0x001ef47a.
    if (!st::p_mapTexTransData) return;
    uint8_t* slot = st::p_mapTexTransData;
    for (int32_t i = 0; i < count; ++i) {
        // 0x1ef3f0/0x1ef3f4: phase += delta.
        float& phase = *reinterpret_cast<float*>(slot + 8);
        phase += delta;
        // 0x1ef3f8/0x1ef3fc/0x1ef400/0x1ef404: whole = (int32)phase (the
        // vcvt.s32.f32 truncation); s13 = (float)whole.
        const int32_t whole = static_cast<int32_t>(phase);
        if (phase < 1.0f) {
            // 0x1ef408/0x1ef40a: vstr.mi — store only the phase (done
            // above); jump to the tail.
        } else {
            // 0x1ef410: tag = *_SectionTextureDatTag (re-read each
            // iteration).
            const void* tag =
                st::p_sectionTextureDatTag ? *st::p_sectionTextureDatTag
                                           : nullptr;
            // 0x1ef41e: txm = tag[i] (the 8-byte-stride TXM_HEAD table).
            // The original's `ldr` reads the slot's first u32 word (the
            // pointer) and zero-extends it; an 8-byte load on a 64-bit
            // host would swallow the slot's size word (0x10) as the high
            // dword.
            const maptxm_detail::TxmHead* txm = nullptr;
            if (tag)
                txm = reinterpret_cast<const maptxm_detail::TxmHead*>(
                    static_cast<uintptr_t>(*reinterpret_cast<const uint32_t*>(
                        static_cast<const uint8_t*>(tag) +
                        static_cast<size_t>(i) * 8)));
            // 0x1ef416: offset (i32); 0x1ef41a: _RunDir (i32, re-read).
            int32_t& offset = *reinterpret_cast<int32_t*>(slot + 4);
            const int32_t runDir = st::p_runDir ? *st::p_runDir : 0;
            // 0x1ef422/0x1ef426: slot.phase = phase - (float)whole.
            phase = phase - static_cast<float>(whole);
            // 0x1ef42a/0x1ef438: offset = _RunDir*whole + offset (always
            // stored, pre-clamp).
            offset = runDir * whole + offset;
            int32_t arg = offset;
            if (txm) {
                // 0x1ef42e: width0 = (int16)txm->width0 (ldrsh, +0x02).
                const int32_t width0 =
                    static_cast<int32_t>(static_cast<int16_t>(txm->width0));
                // 0x1ef436/0x1ef43c/0x1ef43e: newOffset > width0:
                // offset = 1, arg = 1.
                if (offset > width0) {
                    offset = 1;
                    arg = 1;
                }
                // 0x1ef444..0x1ef44e: newOffset < 0: offset = width0-1,
                // arg = width0-1 (0x1ef44a/0x1ef44c: otherwise arg =
                // newOffset).
                else if (offset < 0) {
                    offset = width0 - 1;
                    arg = width0 - 1;
                }
            }
            // 0x1ef452/0x1ef456: TTRtransW_256(slot.trans_manager, arg).
            const uint32_t transManager =
                *reinterpret_cast<const uint32_t*>(slot + 0);
            if (st::s_ttrTransW256)
                st::s_ttrTransW256(
                    reinterpret_cast<void*>(static_cast<uintptr_t>(transManager)),
                    arg);
            // 0x1ef45a/0x1ef45e: win = WgpGetWin0(HwgpMain) (HwgpMain
            // re-read).
            void* hwgpMain =
                st::p_hwgpMain ? *st::p_hwgpMain : nullptr;
            void* win = st::s_wgpGetWin0 ? st::s_wgpGetWin0(hwgpMain)
                                         : nullptr;
            // 0x1ef462..0x1ef470: TxmAddTransPacket(win, txm, texID0,
            // texID1, 0).
            if (st::s_txmAddTransPacket && win && txm)
                st::s_txmAddTransPacket(
                    win, const_cast<maptxm_detail::TxmHead*>(txm),
                    static_cast<int32_t>(txm->texID0),
                    static_cast<int32_t>(txm->texID1), 0);
        }
        // 0x1ef474/0x1ef476/0x1ef478/0x1ef47a: i++; slot += 12; loop while
        // i < count.
        slot += 12;
    }
}

}  // namespace dgf
