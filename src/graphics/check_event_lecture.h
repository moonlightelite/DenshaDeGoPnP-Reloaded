// src/graphics/check_event_lecture.h — the byte-exact port of
// CheckEventLecture (0x1c77c9), the scripted route-position lecture trigger:
// gated on GameCondition < 0, getGameMode() == 1 (lecture) and
// checkLecturePcmPlay() != 0 (no lecture PCM already playing), it walks the
// group-0 event list in the _RunDir direction (±36-byte records) while the
// lookahead distance |rec+0x18 - _RunPos| (the SIGN follows the _RunDir
// branch, not abs) is <= 400.0m: tag 0x30 fires entryLecture(0x33) once
// (DAT_006d4310 latch); tags 0x31..0x41 fire entryLecture(0x1e) for
// time_zone_policy 0 or entryLecture(0x1d) for 3 — both gated on
// getSpeed() >= 5.0 and the once-only DAT_006d4314 latch (policy 2 sets the
// latch but fires nothing; policy 1 never enters).
//
// Source of truth: Ghidra program `dgf` — CheckEventLecture @ 0x1c77c9
// (Thumb; the disassembly lists the entry at 0x1c77c8, 87 instructions, body
// to 0x1c78c6). Raw disassembly (GROUND TRUTH) verified
// instruction-by-instruction:
//
//   001c77c8: push {r3,r4,r5,r6,r7,r8,r9,lr}
//   001c77cc: movs r0, #0x0
//   001c77ce: vpush {d8}
//   001c77d2: bl 0x001c1644      │ getEventGrpPointAddr(0) -> r4 (base)
//   001c77d6: mov r4, r0
//   001c77d8: bl 0x001a0e14      │ getGameData() -> r0
//   001c77dc: movw r3, #0x74cc   ┐
//   001c77e0: ldr r5, [r0,#0x4]  │ r5 = gameData->+4 (time_zone_policy)
//   001c77e2: movt r3, #0x6d     │ r3 = 0x6d74cc (GameCondition)
//   001c77e6: ldr r3, [r3,#0x0]  │ cond = *0x6d74cc
//   001c77e8: lsls r3, r3, #0x1f │ sign test: cond < 0 ?
//   001c77ea: bmi 0x001c77f4     │ (RETURN below if cond >= 0)
//   001c77ec: vpop {d8}
//   001c77f0: pop.w {r3,r4,r5,r6,r7,r8,r9,pc}   (RETURN)
//   001c77f4: bl 0x001c3e3c      │ getGameMode() -> r6
//   001c77f8: cmp r0, #0x1
//   001c77fa: mov r6, r0         │ mode = r0
//   001c77fc: bne 0x001c77ec     │ RETURN if mode != 1
//   001c77fe: bl 0x001c70c0      │ checkLecturePcmPlay() -> r0
//   001c7802: cmp r0, #0x0
//   001c7804: beq 0x001c77ec     │ RETURN if == 0
//   001c7806: movw r9, #0x458    ┐
//   001c780a: movw r8, #0xc1f0   │ r9 = 0x6f0458 (_RunDir), r8 = 0x6ec1f0
//   001c780e: movt r9, #0x6f     │ (_RunPos, float)
//   001c7812: movt r8, #0x6e
//   001c7816: movw r7, #0x42e8   ┐
//   001c7822: movt r7, #0x6d     │ r7 = 0x6d42e8 (latch struct: +0x28 / +0x2c)
//   001c781a: ldr.w r3, [r9,#0x0] │ i = *_RunDir
//   001c781e: vldr.32 s14, [r8]  │ pos = *_RunPos
//   001c7826: vldr.32 s16, [pc,#0xa0] │ LIMIT = literal @ 0x1c78c8 = 400.0f
//                                  │   (hexdump-verified: 00 00 c8 43)
//   001c782a: vmov.f32 s17, 0x40a00000 │ SPEED_GATE = 5.0f
//   001c782e: b 0x001c7866       │ -> loop head
//   ── loop (base = r4, index = r3, pos = s14) ───────────────────────────────
//   001c7866: vldr.32 s15, [r4,#0x18] │ rec = *(float*)(base + 0x18)
//   001c786a: cmp r3, #0x0
//   001c786c: ite gt
//   001c786e: vsub.gt.f32 s15, s15, s14 │ diff = (i > 0) ? rec - pos
//   001c7872: vsub.le.f32 s15, s14, s15 │                  : pos - rec
//   001c7876: vcmpe.f32 s15, s16
//   001c787a: vmrs apsr, fpscr
//   001c787e: bgt 0x001c77ec     │ RETURN if diff > 400.0f (strict, ordered;
//                                  │ NaN does NOT return)
//   001c7880: ldrsh.w r2, [r4,#0x8] │ tag = (s16)(base + 8)
//   001c7884: cmp r2, #0x30
//   001c7886: bne 0x001c7830     │ (tag != 0x30 -> low-tag path, FLAGS from
//                                  │ the cmp)
//   ── tag == 0x30 ────────────────────────────────────────────────────────────
//   001c7888: ldr r2, [r7,#0x28] │ f1 = DAT_006d4310
//   001c788a: cmp r2, #0x0
//   001c788c: bne 0x001c785e     │ f1 != 0 -> ADVANCE (no re-read)
//   001c788e: str r6, [r7,#0x28] │ DAT_006d4310 = mode
//   001c7890: bl 0x001c3e3c      │ getGameMode()
//   001c7894: cmp r0, #0x1
//   001c7896: bne 0x001c7856     │ != 1 -> RE-READ + ADVANCE
//   001c7898: movs r0, #0x33
//   001c789a: bl 0x001c7040      │ entryLecture(0x33)
//   001c789e: ldr.w r3, [r9,#0x0] │ RE-READ i = *_RunDir
//   001c78a2: vldr.32 s14, [r8]  │ RE-READ pos = *_RunPos
//   001c78a6: b 0x001c785e       │ ADVANCE
//   ── low / high tag paths ───────────────────────────────────────────────────
//   001c7830: blt 0x001c785e     │ tag < 0x30 -> ADVANCE (no re-read)
//   (tag > 0x30 falls through)
//   001c7832: subs r2, #0x35     │ tag - 0x35
//   001c7834: cmp r2, #0xc
//   001c7836: bhi 0x001c785e     │ tag > 0x41 -> ADVANCE (no re-read)
//   (tags 0x31..0x41 fall through)
//   001c7838: cmp r5, #0x1
//   001c783a: beq 0x001c785e     │ policy == 1 -> ADVANCE (no re-read)
//   001c783c: bl 0x001b9d0c      │ getSpeed() -> s0
//   001c7840: vcmpe.f32 s0, s17
//   001c7844: vmrs apsr, fpscr
//   001c7848: bmi 0x001c7856     │ speed < 5.0f (OR NaN — VFP unordered sets
//                                  │ N=V=1, bmi on N) -> RE-READ + ADVANCE
//   001c784a: ldr r3, [r7,#0x2c] │ f2 = DAT_006d4314
//   001c784c: cbnz r3, 0x001c7856 │ f2 != 0 -> RE-READ + ADVANCE
//   001c784e: str r6, [r7,#0x2c] │ DAT_006d4314 = mode
//   001c7850: cbz r5, 0x001c78a8 │ policy == 0 -> fire-0x1e path
//   001c7852: cmp r5, #0x3
//   001c7854: beq 0x001c78b8     │ policy == 3 -> fire-0x1d path
//   (policy == 2 falls through)
//   001c7856: ldr.w r3, [r9,#0x0] │ RE-READ i = *_RunDir
//   001c785a: vldr.32 s14, [r8]  │ RE-READ pos = *_RunPos
//   001c785e: add.w r2, r3, r3, lsl #0x3 │ r2 = i * 9
//   001c7862: add.w r4, r4, r2, lsl #0x2 │ base += i * 36   (ADVANCE)
//   (back to 001c7866)
//   ── fire-0x1e (policy 0) ──────────────────────────────────────────────────
//   001c78a8: bl 0x001c3e3c      │ getGameMode()
//   001c78ac: cmp r0, #0x1
//   001c78ae: bne 0x001c7856     │ != 1 -> RE-READ + ADVANCE
//   001c78b0: movs r0, #0x1e
//   001c78b2: bl 0x001c7040      │ entryLecture(0x1e)
//   001c78b6: b 0x001c7856       │ RE-READ + ADVANCE
//   ── fire-0x1d (policy 3) ──────────────────────────────────────────────────
//   001c78b8: bl 0x001c3e3c      │ getGameMode()
//   001c78bc: cmp r0, #0x1
//   001c78be: bne 0x001c7856     │ != 1 -> RE-READ + ADVANCE
//   001c78c0: movs r0, #0x1d
//   001c78c2: bl 0x001c7040      │ entryLecture(0x1d)
//   001c78c6: b 0x001c7856       │ RE-READ + ADVANCE
//
//   Literal pool (verified by hexdump): 0x1c78c8 = 00 00 c8 43 = 400.0f.
//
// Decompiler output (control flow identical to the disassembly above; note
// the misrendered speed gate `-1 < (int)((uint)(fVar8 < 5.0) << 0x1f)` —
// the disassembly says vcmpe.f32 s0, #5.0 + bmi, i.e. skip when speed < 5.0
// OR unordered/NaN):
//
//   void CheckEventLecture(void)
//   {
//     int base = getEventGrpPointAddr(0);
//     DGF_GameData *gd = getGameData();
//     int tz = gd->time_zone_policy_04;
//     if ((*0x6d74cc >= 0) || (getGameMode() != 1) ||
//         (checkLecturePcmPlay() == 0))
//       return;
//     int i = _RunDir;  float pos = _RunPos;
//     for (;;) {
//       float diff = (i > 0) ? *(float*)(base+0x18) - pos : pos - *(float*)(base+0x18);
//       if (diff > 400.0f) return;
//       int tag = (short)(base + 8);
//       if (tag == 0x30) {
//         if (*0x6d4310 == 0) {
//           *0x6d4310 = mode;
//           if (getGameMode() == 1) entryLecture(0x33);
//           i = _RunDir; pos = _RunPos;    // re-read on fire/skip-after-fire
//         }
//         base += i * 36;
//       } else if (tag < 0x30 || tag > 0x41 || tz == 1) {
//         base += i * 36;                  // no re-read on plain skips
//       } else {
//         float sp = getSpeed();
//         if (sp < 5.0f || sp != sp || *0x6d4314 != 0) {
//           i = _RunDir; pos = _RunPos;
//           base += i * 36;
//         } else {
//           *0x6d4314 = mode;
//           if (tz == 0) { if (getGameMode() == 1) entryLecture(0x1e); }
//           else if (tz == 3) { if (getGameMode() == 1) entryLecture(0x1d); }
//           i = _RunDir; pos = _RunPos;
//           base += i * 36;
//         }
//       }
//     }
//   }
//
// ── Process-global layout (32-bit ARM, verified) ────────────────────────────
//   0x6d74cc  GameCondition  s32 — READ, sign-tested (continue iff < 0)
//   0x6f0458  _RunDir        s32 — READ initially; RE-READ after the fire /
//                                     speed-gate paths (not after plain
//                                     skips); base += i * 36
//   0x6ec1f0  _RunPos        f32 — READ initially; re-read on the same paths;
//                                     the lookahead reference
//   0x6d4310  DAT_006d4310   s32 — READ; WRITTEN = mode (the 0x30 once-latch)
//   0x6d4314  DAT_006d4314   s32 — READ; WRITTEN = mode (the speed-limit
//                                     once-latch; also read by
//                                     SpeedLimitLect_Pass as the chained
//                                     follow-up gate)
//
// ── Callee side-effects (verified against their disassembly / stubs) ────────
//   getEventGrpPointAddr @ 0x1c1644: void*(int grp) — the group-0 event
//     pointer; MAY BE NULL. The original would fault on a null base in the
//     loop; the port skips the loop instead (see UNBOUND note).
//   getGameData @ 0x1a0e14:    DGF_GameData* — process static, never null;
//     only its +4 word (time_zone_policy) is read here.
//   getGameMode @ 0x1c3e3c:    int — game_status.game_mode; read-only.
//   checkLecturePcmPlay @ 0x1c70c0: bool — non-zero while a lecture PCM is
//     playing (state 1 + pcmCheck 1); the gate here is "pcm playing".
//   getSpeed @ 0x1b9d0c:       float in s0 — current speed; the >= 5.0 gate
//     (VFP flag sync via vmrs apsr,fpscr; NaN skips, like speed < 5.0).
//   entryLecture @ 0x1c7040:   void(int id) — thunk to __sub_entrymlecture
//     (0x1c6e90); looks the id up in the lecture record tables, arms the
//     lecture manager (DAT_006d42b8..006d42e0) and optionally plays the PCM
//     voice; read-mostly from this caller's viewpoint (the latches above are
//     this function's own state).
// CheckEventLecture's OWN observable work is therefore exactly: the 4 gate
// calls, then the per-iteration getSpeed / getGameMode / entryLecture calls
// it actually takes, plus the two latch stores — in the order above.
//
// ── Porting conventions (matching map_free.h / auto_run_init.h) ─────────────
//  * The original is a 32-bit ARM binary; the 32-bit addresses above are the
//    audit trail. What is preserved byte-exactly is the BEHAVIOUR (control
//    flow + the exact sequence of operations and their arguments).
//  * The 6 callees are STATIC/functions: SEAMS — bindable function pointers.
//    The host binds them to the real native_ports.h targets (entryLecture
//    has no stub yet — the host exposes the 0x1c7040 thunk through
//    src/gamelogic/lecture.h at integration); the byte-exact test binds
//    recording fixtures. An unbound seam is skipped.
//  * The 5 process-globals are SEAMS: file-static inline slot pointers.
//  * The FP ops are the ARM VFP ones: vldr.32 loads, vsub.f32, vcmpe.f32 +
//    vmrs flag sync. The 400.0f break is bgt (strict ordered: NaN does not
//    break); the 5.0f gate is bmi (taken for speed < 5.0 OR NaN).
//  * Hardening (not in the original, noted per site): a null base skips the
//    loop instead of faulting.
//
// ── UNBOUND in the host (not live trigger) ──────────────────────────────────
//  The stub dgf::CheckEventLecture() in native_ports.h:6831 is replaced by a
//  forwarder to impl_CheckEventLecture at integration; the seams are bound
//  there (the real getEventGrpPointAddr/getGameData/getGameMode/
//  checkLecturePcmPlay/getSpeed in native_ports.h, entryLecture from
//  src/gamelogic/lecture.h, and the session mirrors for the 5 globals).
//  Until then the byte-exact test (tests/check_event_lecture_test.cpp) is
//  the only consumer; it supplies recording fixtures for every seam.
#pragma once

#include <cstdint>
#include "../gamelogic/core_types.h"  // dgf::nativeGameSession (the GameState accessor)

namespace dgf {

namespace check_event_lecture_detail {

// ── Function seams (original addresses, exact call shapes) ──────────────────
using GetEventGrpPointAddrFn = void* (*)(int);    // 0x1c1644
inline GetEventGrpPointAddrFn s_getEventGrpPointAddr = nullptr;
inline void bindGetEventGrpPointAddr(GetEventGrpPointAddrFn f) {
    s_getEventGrpPointAddr = f;
}

using GetGameDataFn = void* (*)();                // 0x1a0e14
inline GetGameDataFn s_getGameData = nullptr;
inline void bindGetGameData(GetGameDataFn f) { s_getGameData = f; }

using GetGameModeFn = int (*)();                  // 0x1c3e3c
inline GetGameModeFn s_getGameMode = nullptr;
inline void bindGetGameMode(GetGameModeFn f) { s_getGameMode = f; }

using CheckLecturePcmPlayFn = bool (*)();         // 0x1c70c0
inline CheckLecturePcmPlayFn s_checkLecturePcmPlay = nullptr;
inline void bindCheckLecturePcmPlay(CheckLecturePcmPlayFn f) {
    s_checkLecturePcmPlay = f;
}

using GetSpeedFn = float (*)();                   // 0x1b9d0c (float in s0)
inline GetSpeedFn s_getSpeed = nullptr;
inline void bindGetSpeed(GetSpeedFn f) { s_getSpeed = f; }

using EntryLectureFn = void (*)(int);             // 0x1c7040
inline EntryLectureFn s_entryLecture = nullptr;
inline void bindEntryLecture(EntryLectureFn f) { s_entryLecture = f; }

// ── Global-data seams (bindable slot pointers; 32-bit addresses in comments) ─
inline int32_t* p_gameCondition = nullptr;        // 0x6d74cc
inline int32_t* p_runDir        = nullptr;        // 0x6f0458
inline float*   p_runPos        = nullptr;        // 0x6ec1f0
inline int32_t* p_lectFlg30     = nullptr;        // 0x6d4310
inline int32_t* p_lectFlgSpd    = nullptr;        // 0x6d4314

}  // namespace check_event_lecture_detail

// ── CheckEventLecture (0x1c77c9) — the byte-exact port ──────────────────────
// The operations in the ORIGINAL's address order. No parameter (the original
// reads only process-globals), so the impl takes none (the native_ports.h
// forwarder calls impl_CheckEventLecture() as-is).
inline void impl_CheckEventLecture() {
    namespace csl = check_event_lecture_detail;

    // (2026-10-14, the chibi round) The session-facing seams are LATE-BOUND
    // by native_ports.h (bindCheckEventLecturePorts, called right after the
    // GameState definition is visible) — the unbound seams here no-op so a
    // stray call before the bind cannot fault.

    // 001c77d2: bl getEventGrpPointAddr(0)
    void* base =
        csl::s_getEventGrpPointAddr ? csl::s_getEventGrpPointAddr(0) : nullptr;

    // 001c77d8: bl getGameData
    void* gd = csl::s_getGameData ? csl::s_getGameData() : nullptr;

    // 001c77e0: ldr r5,[r0,#4] — time_zone_policy (the original always
    // dereferences; a null gd is the unbound-seam case -> 0)
    const int tz =
        gd ? *reinterpret_cast<int32_t*>(static_cast<char*>(gd) + 4) : 0;

    // 001c77e2..001c77ea: ldr [0x6d74cc]; lsls #0x1f; bmi — continue iff < 0
    const int cond = csl::p_gameCondition ? *csl::p_gameCondition : 0;
    if (cond >= 0) return;

    // 001c77f4: bl getGameMode
    const int mode = csl::s_getGameMode ? csl::s_getGameMode() : 0;
    // 001c77f8..001c77fc: cmp #1; bne return
    if (mode != 1) return;

    // 001c77fe: bl checkLecturePcmPlay
    const bool pcm =
        csl::s_checkLecturePcmPlay ? csl::s_checkLecturePcmPlay() : false;
    // 001c7802..001c7804: cmp #0; beq return
    if (!pcm) return;

    // 001c781a: i = *_RunDir ; 001c781e: pos = *_RunPos
    int i = csl::p_runDir ? *csl::p_runDir : 0;
    float pos = csl::p_runPos ? *csl::p_runPos : 0.0f;
    const float kLookahead = 400.0f;  // literal @ 0x1c78c8 (0x43c80000)
    const float kSpeedGate = 5.0f;    // vmov.f32 s17, 0x40a00000

    // 001c782e: b loop — the scan. Hardening: the original would fault on a
    // null base; the port skips the scan instead.
    if (!base) return;

    const char* b = static_cast<const char*>(base);
    for (;;) {
        // 001c7866: vldr.32 s15,[r4,#0x18]
        const float rec = *reinterpret_cast<const float*>(b + 0x18);
        // 001c786a..001c7872: ite gt — the SIGN follows the index branch
        // (NOT abs): i > 0 -> rec - pos, else pos - rec.
        const float diff = (i > 0) ? rec - pos : pos - rec;
        // 001c7876..001c787e: vcmpe s15, 400.0; vmrs; bgt — strict ordered
        // greater; a NaN diff does NOT return (VFP unordered: N=V=1).
        if (diff > kLookahead) return;

        // 001c7880: ldrsh r2,[r4,#8] — tag
        const int tag = *reinterpret_cast<const int16_t*>(b + 8);

        // Which tail the original takes: the plain skips (tag < 0x30,
        // tag > 0x41, policy == 1, the f1 != 0 skip) advance WITHOUT
        // re-reading _RunDir/_RunPos; every fire / speed-gate / latch path
        // re-reads both before advancing.
        bool reload = false;
        if (tag == 0x30) {
            // 001c7888..001c788c: f1 = DAT_006d4310; bne advance
            const int f1 = csl::p_lectFlg30 ? *csl::p_lectFlg30 : 0;
            if (f1 == 0) {
                // 001c788e: str r6,[r7,#0x28]
                if (csl::p_lectFlg30) *csl::p_lectFlg30 = mode;
                // 001c7890..001c7896: bl getGameMode; cmp #1; bne re-read
                if (csl::s_getGameMode && csl::s_getGameMode() == 1) {
                    // 001c7898/001c789a: entryLecture(0x33)
                    if (csl::s_entryLecture) csl::s_entryLecture(0x33);
                }
                // 001c789e/001c78a2 (or 001c7856/001c785a): re-read i/pos
                reload = true;
            }
        } else if (tag < 0x30) {
            // 001c7830: blt advance (no re-read)
        } else if (tag - 0x35 > 0xc) {
            // 001c7832..001c7836: subs #0x35; cmp #0xc; bhi advance
        } else if (tz == 1) {
            // 001c7838..001c783a: cmp r5,#1; beq advance
        } else {
            // 001c783c: bl getSpeed
            const float sp = csl::s_getSpeed ? csl::s_getSpeed() : 0.0f;
            // 001c7840..001c7848: vcmpe s0, 5.0; vmrs; bmi — skip for
            // speed < 5.0f OR NaN (VFP unordered sets N=V=1; bmi on N).
            if (!(sp >= kSpeedGate)) {
                reload = true;  // 001c7856: re-read i/pos
            } else {
                // 001c784a..001c784c: f2 = DAT_006d4314; cbnz re-read
                const int f2 = csl::p_lectFlgSpd ? *csl::p_lectFlgSpd : 0;
                if (f2 != 0) {
                    reload = true;
                } else {
                    // 001c784e: str r6,[r7,#0x2c]
                    if (csl::p_lectFlgSpd) *csl::p_lectFlgSpd = mode;
                    if (tz == 0) {
                        // 001c78a8..001c78b6: entryLecture(0x1e) if mode == 1
                        if (csl::s_getGameMode && csl::s_getGameMode() == 1) {
                            if (csl::s_entryLecture) csl::s_entryLecture(0x1e);
                        }
                    } else if (tz == 3) {
                        // 001c78b8..001c78c6: entryLecture(0x1d) if mode == 1
                        if (csl::s_getGameMode && csl::s_getGameMode() == 1) {
                            if (csl::s_entryLecture) csl::s_entryLecture(0x1d);
                        }
                    }
                    // (tz == 2: latch set, nothing fired)
                    reload = true;  // 001c7856: re-read i/pos
                }
            }
        }
        // 001c7856/001c785a: the re-read (only on the reload paths)
        if (reload) {
            i = csl::p_runDir ? *csl::p_runDir : 0;
            pos = csl::p_runPos ? *csl::p_runPos : 0.0f;
        }
        // 001c785e/001c7862: base += i * 36
        b += i * 36;
    }
}

}  // namespace dgf
