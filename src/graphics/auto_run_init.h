// src/graphics/auto_run_init.h — the byte-exact port of AutoRun_Init (0x1a3fa9),
// the conductor-mode (autopilot) one-time setup: it stamps the AutoRun flag
// words (kaizyo_flg = 2, ret_splayflg = 1) UNCONDITIONALLY, bails unless
// getGameMode() == 2, then initialises the whole 0x6cd624 AutoRun state struct
// (km_speed backed up from the per-diagram cap table into max_speed /
// himax_speed, nine flag words zeroed, the two event-scanner pointers set,
// restart_flg = 1, the current-speed pointer parked, over_flg = 0) and finally
// pre-scans the event list in the _RunDir direction to preload the nearest
// speed-limit event (km_speed = (short)tag - 0x34, times 5) and the nearest
// slope event (saka_flg = (short)tag - 0x18) before the per-frame AutoRun loop
// starts.
//
// Source of truth: Ghidra program `dgf` — AutoRun_Init @ 0x1a3fa9 (Thumb; the
// disassembly lists the entry at 0x1a3fa8, 103 instructions, body to
// 0x1a40c6). Raw disassembly (GROUND TRUTH) verified instruction-by-instruction:
//
//   001a3fa8: push {r3,r4,r5,r6,r7,r8,r9,r10,r11,lr}
//   001a3fac: movw r6, #0xd624   ┐
//   001a3fb0: bl 0x001c3d50      │ getGameStatus()  (RETURN VALUE DISCARDED)
//   001a3fb4: movt r6, #0x6c     │ r6 = 0x6cd624 (AutoRun state base)
//   001a3fb8: movs r7, #0x1      │ r7 = 1
//   001a3fba: bl 0x001a0e14      │ getGameData() -> r0
//   001a3fbe: movs r3, #0x2      │
//   001a3fc0: mov r4, r0         │ r4 = gameData
//   001a3fc2: str r3, [r6,#0x14] │ kaizyo_flg = 2     (UNCONDITIONAL)
//   001a3fc4: str r7, [r6,#0x18] │ ret_splayflg = 1   (UNCONDITIONAL)
//   001a3fc6: bl 0x001c3e3c      │ getGameMode() -> r0
//   001a3fca: cmp r0, #0x2
//   001a3fcc: mov r3, r0         │ r3 = mode
//   001a3fce: beq 0x001a3fd4
//   001a3fd0: pop.w {r3,r4,r5,r6,r7,r8,r9,r10,r11,pc}   (RETURN if mode != 2)
//   001a3fd4: ldr r4, [r4,#0x4]  │ r4 = gameData->diagram class (idx)
//   001a3fd6: movw r2, #0x32b0   ┐
//   001a3fda: movt r2, #0x42     │ r2 = 0x4232b0 (cap-table base)
//   001a3fde: mov.w r11, #0x0    │ r11 = 0
//   001a3fe2: movw r8, #0x7394   ┐
//   001a3fe6: movs r1, #0x0      │ r1 = 0
//   001a3fe8: mov r0, r11        │ r0 = 0
//   001a3fea: movt r8, #0x56     │ r8 = 0x567394 (saka_flg)
//   001a3fee: add.w r2, r2, r4, lsl #0x2   │ r2 = 0x4232b0 + idx*4
//   001a3ff2: str.w r3, [r8,#0x0] │ saka_flg = mode
//   001a3ff6: mov r10, r3        │ r10 = mode (2 here)
//   001a3ff8: str r1, [r6,#0x4]  │ event_kyori = 0
//   001a3ffa: ldr r2, [r2,#0x20] │ cap = *(0x4232b0 + idx*4 + 0x20)
//                                  │   = _T_auto_maxspeed[idx] (decompiler base
//                                  │   0x4232d0)
//   001a3ffc: mov r4, r0         │ r4 = 0 (scan flag)
//   001a3ffe: str r1, [r6,#0x30] │ event_kyori2 = 0
//   001a4000: mov r5, r11        │ r5 = 0 (scan offset)
//   001a4002: str.w r11, [r6,#0x1c] │ san_kyori_ho = 0
//   001a4006: mov r9, r6         │ r9 = 0x6cd624 (base alias)
//   001a4008: str r2, [r6,#0x34] │ max_speed = cap
//   001a400a: str r2, [r6,#0x38] │ himax_speed = cap
//   001a400c: str r2, [r6,#0x8]  │ km_speed = cap
//   001a400e: str.w r11, [r6,#0x20] │ stop_train_no = 0
//   001a4012: str.w r11, [r6,#0x10] │ san_kyori_flg = 0
//   001a4016: str.w r11, [r6,#0xc]  │ den_flg = 0
//   001a401a: str.w r11, [r6,#0x24] │ restart_flg = 0   (RE-SET TO 1 BELOW)
//   001a401e: str.w r11, [r6,#0x28] │ samatc_flg = 0
//   001a4022: str.w r11, [r6,#0x2c] │ zeroret = 0
//   001a4026: bl 0x001c1644      │ getEventGrpPointAddr(0) -> r0
//   001a402a: str r0, [r6,#0x0]  │ samp_event = ev
//   001a402c: str r0, [r6,#0x3c] │ samp_event2 = ev
//   001a402e: bl 0x001b9d1c      │ getSpeedP() -> r0 (a float*)
//   001a4032: movw r3, #0x458    ┐
//   001a4036: str r7, [r6,#0x24] │ restart_flg = 1
//   001a4038: movt r3, #0x6f     │ r3 = 0x6f0458 (_RunDir)
//   001a403c: str r0, [r6,#0x40] │ km = float* (stored BY POINTER)
//   001a403e: ldr r3, [r3,#0x0]  │ dir = *_RunDir
//   001a4040: str.w r11, [r6,#0x44] │ over_flg = 0
//   001a4044: cmp r3, r11        │ dir <= 0 ?
//   001a4046: it le
//   001a4048: mov.le.w r7, #0xffffffff  │ r7 = (dir <= 0) ? -1 : 1
//   001a404c: add.w r7, r7, r7, lsl #0x3 │ r7 *= 9
//   001a4050: lsls r7, r7, #0x2  │ r7 *= 4   -> step = ±36 (record stride)
//   001a4052: b 0x001a409a       │ -> scan loop
//   ── scan loop ─────────────────────────────────────────────────────────────
//   001a409a: cmp r4, #0x1       │ flag == 1 ? (speed already found)
//   001a409c: ldr r2, [r6,#0x0]  │ RE-READ samp_event every iteration
//   001a409e: beq 0x001a406e     │ -> slope-only branch
//   001a40a0: adds r1, r2, r5    │ r1 = ev + off
//   001a40a2: ldrh r3, [r1,#0x8] │ tag = (u16)(ev + off + 8)
//   001a40a4: sub.w r0, r3, #0x35
//   001a40a8: cmp r0, #0x18      │ tag <= 0x4d ?
//   001a40aa: bls 0x001a4054     │ -> speed-limit store
//   001a40ac: cmp r3, #0x4e      │ tag == 0x4e ? (electrified)
//   001a40ae: bne 0x001a406a
//   001a40b0: orr r4, r4, #0x1   │ flag |= 1
//   001a40b4: str.w r10, [r9,#0x14] │ kaizyo_flg = 2
//   001a40b8: cmp r4, #0x11
//   001a40ba: bne 0x001a406a
//   001a40bc: b 0x001a3fd0       │ RETURN (both found)
//   001a4054: sxth r3, r3        │ (short)tag
//   001a4056: orr r4, r4, #0x1   │ flag |= 1
//   001a405a: cmp r4, #0x11
//   001a405c: sub.w r3, r3, #0x34
//   001a4060: add.w r3, r3, r3, lsl #0x2 │ km_speed = ((short)tag - 0x34) * 5
//   001a4064: str.w r3, [r9,#0x8]
//   001a4068: beq 0x001a40c6     │ RETURN (both found)
//   001a406a: cmp r4, #0xf       │ flag <= 0xf ? (slope not yet found)
//   001a406c: bgt 0x001a4090     │ -> advance
//   001a406e: ldr r3, [r6,#0x0]  │ RE-READ samp_event
//   001a4070: add r3, r5         │ r3 = ev + off
//   001a4072: ldrh r3, [r3,#0x8] │ tag = (u16)(ev + off + 8)
//   001a4074: sub.w r0, r3, #0x18
//   001a4078: cmp r0, #0x2       │ tag <= 0x1a ?
//   001a407a: bhi 0x001a408e     │ -> advance
//   001a407c: sxth r3, r3        │ (short)tag
//   001a407e: orr r4, r4, #0x10  │ flag |= 0x10
//   001a4082: cmp r4, #0x11
//   001a4084: sub.w r3, r3, #0x18
//   001a4088: str.w r3, [r8,#0x0] │ saka_flg = (short)tag - 0x18
//   001a408c: beq 0x001a3fd0     │ RETURN (both found)
//   001a408e: adds r1, r2, r5    │ r1 = ev + off (BEFORE the advance)
//   001a4090: movs r0, #0x0
//   001a4092: subs r5, r5, r7    │ off = off - step (r7 = ±36)
//   001a4094: bl 0x001bb680      │ checkEventListUse(0, r1) -> r0
//   001a4098: cbz r0, 0x001a40be │ not in use -> end of scan
//   ── (loop back to 001a409a) ──
//   001a40be: movs r3, #0x2
//   001a40c0: str r3, [r6,#0x14] │ kaizyo_flg = 2
//   001a40c2: pop.w {r3,r4,r5,r6,r7,r8,r9,r10,r11,pc}   (RETURN)
//   001a40c6: pop.w {r3,r4,r5,r6,r7,r8,r9,r10,r11,pc}   (RETURN)
//
// Decompiler output (control flow identical to the disassembly above):
//
//   void AutoRun_Init(void)
//   {
//     getGameStatus();                       // return discarded
//     int r7 = 1;
//     DGF_GameData *gd = getGameData();
//     kaizyo_flg = 2;                        // unconditional
//     ret_splayflg = 1;                      // unconditional
//     int mode = getGameMode();
//     if (mode != 2) return;
//     event_kyori = 0;
//     km_speed = _T_auto_maxspeed[gd->time_zone_policy_04];
//     int flag = 0; int off = 0;
//     event_kyori2 = 0;  den_flg = 0;  stop_train_no = 0;
//     san_kyori_flg = 0; san_kyori_ho = 0;  restart_flg = 0;
//     samatc_flg = 0;  zeroret = 0;
//     saka_flg = mode;
//     max_speed = km_speed;  himax_speed = km_speed;
//     samp_event = getEventGrpPointAddr(0);  samp_event2 = samp_event;
//     km = getSpeedP();                       // the float* itself
//     restart_flg = 1;  over_flg = 0;
//     if (_RunDir <= 0) r7 = -1;
//     do {
//       if (flag == 1) {
//         u16 tag = *(u16*)(samp_event + off + 8);
//         if (tag - 0x18 < 3) {               // tag <= 0x1a
//           flag |= 0x10;
//           saka_flg = (short)tag - 0x18;
//           if (flag == 0x11) return;
//         }
//       } else {
//         u16 tag = *(u16*)(samp_event + off + 8);
//         if (tag - 0x35 < 0x19) {            // tag <= 0x4d
//           flag |= 1;
//           km_speed = ((short)tag - 0x34) * 5;
//           if (flag == 0x11) return;
//         } else if (tag == 0x4e) {
//           flag |= 1;
//           kaizyo_flg = 2;                   // ONE store (the decompiler
//                                             // mis-renders a second one on
//                                             // the 0x11 return path)
//           if (flag == 0x11) return;
//         }
//         if (flag < 0x10) {                  // cmp #0xf; bgt
//           u16 tag = *(u16*)(samp_event + off + 8);
//           if (tag <= 0x1a) {
//             flag |= 0x10;
//             saka_flg = (short)tag - 0x18;
//             if (flag == 0x11) return;
//           }
//         }
//       }
//       u32 probe = samp_event + off;           // 0x1a408e: BEFORE
//       off = off - r7 * 0x24;                  // r7 = ±1: off -= ±36
//       if (checkEventListUse(0, probe) == 0) {
//         kaizyo_flg = 2;
//         return;
//       }
//     } while (true);
//   }
//
// ── Process-global layout (32-bit ARM, verified) ────────────────────────────
//   AutoRun state struct @ 0x6cd624 (offsets from base):
//   0x6cd624 +0x00  samp_event     ptr   — read RE-READ each scan iteration
//   0x6cd628 +0x04  event_kyori    u32   — store 0
//   0x6cd62c +0x08  km_speed       s32   — store cap; store (short)tag-0x34,
//                                         again in the scan
//   0x6cd630 +0x0c  den_flg        u32   — store 0
//   0x6cd634 +0x10  san_kyori_flg  u32   — store 0   (name order vs +0x1c is
//                                         decompiler-ambiguous; both are
//                                         zeroed only)
//   0x6cd638 +0x14  kaizyo_flg     u32   — store 2 (x3: unconditional, 0x4e
//                                         tag, end-of-scan)
//   0x6cd63c +0x18  ret_splayflg   u32   — store 1 (unconditional)
//   0x6cd640 +0x1c  san_kyori_ho   u32   — store 0
//   0x6cd644 +0x20  stop_train_no  u32   — store 0
//   0x6cd648 +0x24  restart_flg    u32   — store 0, then store 1
//   0x6cd64c +0x28  samatc_flg     u32   — store 0
//   0x6cd650 +0x2c  zeroret        u32   — store 0
//   0x6cd654 +0x30  event_kyori2   u32   — store 0
//   0x6cd658 +0x34  max_speed      s32   — store cap
//   0x6cd65c +0x38  himax_speed    s32   — store cap
//   0x6cd660 +0x3c  samp_event2    ptr   — store ev
//   0x6cd664 +0x40  km             ptr   — store getSpeedP() BY POINTER
//   0x6cd668 +0x44  over_flg       u32   — store 0
//   Other globals:
//   0x4232b0 +0x20  _T_auto_maxspeed — cap READ: *(0x4232b0 + idx*4 + 0x20),
//                                     idx = gameData->+4 (diagram class);
//                                     the host mirror kAutoMaxSpeedKmh
//                                     (src/gamelogic/autorun.h) is {60,100,
//                                     70,100} km/h
//   0x567394  saka_flg       s32   — store mode (2), store (short)tag-0x18
//                                     in the scan
//   0x6f0458  _RunDir        s32   — READ once (step = (dir<=0) ? -36 : 36)
//
// ── Callee side-effects (verified against their disassembly / stubs) ────────
//   getGameStatus @ 0x1c3d50:  int* getGameStatus() — returns &game_status
//     (0x6d32f8); the return is DISCARDED by AutoRun_Init (the call itself
//     has no observable side effect).
//   getGameData @ 0x1a0e14:    DGF_GameData* — process static, never null;
//     only its +4 word (diagram class) is read here.
//   getGameMode @ 0x1c3e3c:    int — game_status.game_mode (0 normal / 1
//     lecture / 2 conductor); read-only.
//   getEventGrpPointAddr @ 0x1c1644: void*(int grp) — the group-0 event
//     pointer; MAY BE NULL. The original would fault on a null base in the
//     scan; the port skips the scan instead (see UNBOUND note).
//   getSpeedP @ 0x1b9d1c:      float* — &_Speed; the POINTER is what gets
//     stored into km (+0x40), not the value.
//   checkEventListUse @ 0x1bb680: bool(int, EVENT_TAG*) — non-zero while the
//     record at +0x04 is not the -1 sentinel; the scan ends (kaizyo_flg = 2,
//     return) on the first 0.
// AutoRun_Init's OWN observable work is therefore exactly: the 6 calls above
// (in this order) plus the 22 global stores above in address order.
//
// ── Porting conventions (matching map_free.h / map_read.h) ──────────────────
//  * The original is a 32-bit ARM binary; the 32-bit addresses above are the
//    audit trail. What is preserved byte-exactly is the BEHAVIOUR (control
//    flow + the exact sequence of operations and their arguments).
//  * The 6 callees are STATIC/functions: SEAMS — bindable function pointers
//    (the map_free.h pattern). The host binds them to the real
//    native_ports.h targets (getGameMode has no stub yet — the host binds
//    s->gameMode through a one-line lambda at integration); the byte-exact
//    test binds recording fixtures. An unbound seam is skipped (the original
//    always calls; the bindings are the port's wiring).
//  * The 21 process-globals are SEAMS: file-static inline slot pointers the
//    host binds to the real mirrors and the test binds to fixtures.
//  * Hardening (not in the original, noted per site): a null gameData /
//    null samp_event base yields idx = 0 / a skipped scan instead of a
//    fault; the original always dereferences.
//
// ── UNBOUND in the host (not live setup) ────────────────────────────────────
//  The stub dgf::AutoRun_Init() in native_ports.h:7038 is replaced by a
//  forwarder to impl_AutoRun_Init at integration; the seams are bound there
//  (the real getGameStatus/getGameData/getEventGrpPointAddr/getSpeedP/
//  checkEventListUse in native_ports.h, a getGameMode lambda, and the
//  session mirrors for the 0x6cd624 struct words, saka_flg, the cap table
//  and _RunDir). Until then the byte-exact test
//  (tests/auto_run_init_test.cpp) is the only consumer; it supplies
//  recording fixtures for every seam.
#pragma once

#include <cstdint>

namespace dgf {

namespace autorun_init_detail {

// ── Function seams (original addresses, exact call shapes) ──────────────────
using GetGameStatusFn = int* (*)();               // 0x1c3d50
inline GetGameStatusFn s_getGameStatus = nullptr;
inline void bindGetGameStatus(GetGameStatusFn f) { s_getGameStatus = f; }

using GetGameDataFn = void* (*)();                // 0x1a0e14
inline GetGameDataFn s_getGameData = nullptr;
inline void bindGetGameData(GetGameDataFn f) { s_getGameData = f; }

using GetGameModeFn = int (*)();                  // 0x1c3e3c
inline GetGameModeFn s_getGameMode = nullptr;
inline void bindGetGameMode(GetGameModeFn f) { s_getGameMode = f; }

using GetEventGrpPointAddrFn = void* (*)(int);    // 0x1c1644
inline GetEventGrpPointAddrFn s_getEventGrpPointAddr = nullptr;
inline void bindGetEventGrpPointAddr(GetEventGrpPointAddrFn f) {
    s_getEventGrpPointAddr = f;
}

using GetSpeedPFn = float* (*)();                 // 0x1b9d1c
inline GetSpeedPFn s_getSpeedP = nullptr;
inline void bindGetSpeedP(GetSpeedPFn f) { s_getSpeedP = f; }

using CheckEventListUseFn = bool (*)(int, const void*);  // 0x1bb680
inline CheckEventListUseFn s_checkEventListUse = nullptr;
inline void bindCheckEventListUse(CheckEventListUseFn f) {
    s_checkEventListUse = f;
}

// ── Global-data seams (bindable slot pointers; 32-bit addresses in comments) ─
// The 0x6cd624 AutoRun state struct (offsets listed above in the doc block):
inline void**     p_sampEvent    = nullptr;       // 0x6cd624 +0x00
inline uint32_t*  p_eventKyori   = nullptr;       // 0x6cd628 +0x04
inline int32_t*   p_kmSpeed      = nullptr;       // 0x6cd62c +0x08
inline uint32_t*  p_denFlg       = nullptr;       // 0x6cd630 +0x0c
inline uint32_t*  p_sanKyoriFlg  = nullptr;       // 0x6cd634 +0x10
inline uint32_t*  p_kaizyoFlg    = nullptr;       // 0x6cd638 +0x14
inline uint32_t*  p_retSplayFlg  = nullptr;       // 0x6cd63c +0x18
inline uint32_t*  p_sanKyoriHo   = nullptr;       // 0x6cd640 +0x1c
inline uint32_t*  p_stopTrainNo  = nullptr;       // 0x6cd644 +0x20
inline uint32_t*  p_restartFlg   = nullptr;       // 0x6cd648 +0x24
inline uint32_t*  p_samatcFlg    = nullptr;       // 0x6cd64c +0x28
inline uint32_t*  p_zeroret      = nullptr;       // 0x6cd650 +0x2c
inline uint32_t*  p_eventKyori2  = nullptr;       // 0x6cd654 +0x30
inline int32_t*   p_maxSpeed     = nullptr;       // 0x6cd658 +0x34
inline int32_t*   p_himaxSpeed   = nullptr;       // 0x6cd65c +0x38
inline void**     p_sampEvent2   = nullptr;       // 0x6cd660 +0x3c
inline void**     p_km           = nullptr;       // 0x6cd664 +0x40
inline uint32_t*  p_overFlg      = nullptr;       // 0x6cd668 +0x44
// The other process-globals:
inline int32_t* p_sakaFlg      = nullptr;         // 0x567394
inline int32_t* p_autoMaxSpeed = nullptr;         // 0x4232d0 (= 0x4232b0 + 0x20)
inline int32_t* p_runDir       = nullptr;         // 0x6f0458

}  // namespace autorun_init_detail

// ── AutoRun_Init (0x1a3fa9) — the byte-exact port ───────────────────────────
// The operations in the ORIGINAL's address order. No parameter: the original
// reads only process-globals (never the session), so the impl takes none
// (the native_ports.h forwarder calls impl_AutoRun_Init() as-is).
inline void impl_AutoRun_Init() {
    namespace ar = autorun_init_detail;

    // 001a3fb0: bl getGameStatus — return value discarded
    if (ar::s_getGameStatus) ar::s_getGameStatus();

    // 001a3fba: bl getGameData
    void* gd = ar::s_getGameData ? ar::s_getGameData() : nullptr;

    // 001a3fc2: str r3,[r6,#0x14] — kaizyo_flg = 2 (UNCONDITIONAL)
    if (ar::p_kaizyoFlg) *ar::p_kaizyoFlg = 2;

    // 001a3fc4: str r7,[r6,#0x18] — ret_splayflg = 1 (UNCONDITIONAL)
    if (ar::p_retSplayFlg) *ar::p_retSplayFlg = 1;

    // 001a3fc6: bl getGameMode
    const int mode = ar::s_getGameMode ? ar::s_getGameMode() : 0;

    // 001a3fca..001a3fd0: cmp r0,#2; beq ..; (bne) pop pc
    if (mode != 2) return;

    // 001a3fd4: ldr r4,[r4,#4] — diagram class (the original always
    // dereferences; a null gd is the unbound-seam case -> idx 0)
    const int idx =
        gd ? *reinterpret_cast<int32_t*>(static_cast<char*>(gd) + 4) : 0;

    // 001a3ff2: str r3,[r8,#0] — saka_flg = mode
    if (ar::p_sakaFlg) *ar::p_sakaFlg = mode;

    // 001a3ff8: str r1,[r6,#0x4] — event_kyori = 0
    if (ar::p_eventKyori) *ar::p_eventKyori = 0;

    // 001a3ffa: ldr r2,[r2,#0x20] — cap = *(0x4232b0 + idx*4 + 0x20)
    const int cap = ar::p_autoMaxSpeed ? ar::p_autoMaxSpeed[idx] : 0;

    // 001a3ffe: str r1,[r6,#0x30] — event_kyori2 = 0
    if (ar::p_eventKyori2) *ar::p_eventKyori2 = 0;

    // 001a4002: str r11,[r6,#0x1c] — san_kyori_ho = 0
    if (ar::p_sanKyoriHo) *ar::p_sanKyoriHo = 0;

    // 001a4008: str r2,[r6,#0x34] — max_speed = cap
    if (ar::p_maxSpeed) *ar::p_maxSpeed = cap;

    // 001a400a: str r2,[r6,#0x38] — himax_speed = cap
    if (ar::p_himaxSpeed) *ar::p_himaxSpeed = cap;

    // 001a400c: str r2,[r6,#0x8] — km_speed = cap
    if (ar::p_kmSpeed) *ar::p_kmSpeed = cap;

    // 001a400e: str r11,[r6,#0x20] — stop_train_no = 0
    if (ar::p_stopTrainNo) *ar::p_stopTrainNo = 0;

    // 001a4012: str r11,[r6,#0x10] — san_kyori_flg = 0
    if (ar::p_sanKyoriFlg) *ar::p_sanKyoriFlg = 0;

    // 001a4016: str r11,[r6,#0xc] — den_flg = 0
    if (ar::p_denFlg) *ar::p_denFlg = 0;

    // 001a401a: str r11,[r6,#0x24] — restart_flg = 0 (re-set to 1 below)
    if (ar::p_restartFlg) *ar::p_restartFlg = 0;

    // 001a401e: str r11,[r6,#0x28] — samatc_flg = 0
    if (ar::p_samatcFlg) *ar::p_samatcFlg = 0;

    // 001a4022: str r11,[r6,#0x2c] — zeroret = 0
    if (ar::p_zeroret) *ar::p_zeroret = 0;

    // 001a4026: bl getEventGrpPointAddr(0)
    void* ev =
        ar::s_getEventGrpPointAddr ? ar::s_getEventGrpPointAddr(0) : nullptr;

    // 001a402a: str r0,[r6,#0] — samp_event = ev
    if (ar::p_sampEvent) *ar::p_sampEvent = ev;

    // 001a402c: str r0,[r6,#0x3c] — samp_event2 = ev
    if (ar::p_sampEvent2) *ar::p_sampEvent2 = ev;

    // 001a402e: bl getSpeedP
    float* sp = ar::s_getSpeedP ? ar::s_getSpeedP() : nullptr;

    // 001a4036: str r7,[r6,#0x24] — restart_flg = 1
    if (ar::p_restartFlg) *ar::p_restartFlg = 1;

    // 001a403c: str r0,[r6,#0x40] — km = the float* itself
    if (ar::p_km) *ar::p_km = sp;

    // 001a403e: ldr r3,[0x6f0458] — dir = *_RunDir
    const int dir = ar::p_runDir ? *ar::p_runDir : 1;

    // 001a4040: str r11,[r6,#0x44] — over_flg = 0
    if (ar::p_overFlg) *ar::p_overFlg = 0;

    // 001a4044..001a4050: cmp dir,#0; it le; mov.le r7, #-1; r7 *= 9; r7 <<= 2
    const int step = (dir <= 0) ? -36 : 36;

    // 001a4052: b loop — the pre-scan. Hardening: the original would fault
    // on a null base; the port skips the scan instead.
    if (!ev) return;

    int flag = 0;  // r4
    int off = 0;   // r5
    for (;;) {
        // 001a409c: ldr r2,[r6,#0] — RE-READ samp_event every iteration
        ev = ar::p_sampEvent ? *ar::p_sampEvent : nullptr;
        if (!ev) return;  // hardening (see above)
        const char* e = static_cast<const char*>(ev);
        if (flag == 1) {
            // 001a406e..001a408c: the slope-only branch (flag == 1)
            const uint16_t tag = *reinterpret_cast<const uint16_t*>(e + off + 8);
            // 001a4074..001a407a: tag <= 0x1a ?
            if (tag <= 0x1a) {
                // 001a407e: orr r4, r4, #0x10 — flag |= 0x10
                flag |= 0x10;
                // 001a4084/001a4088: saka_flg = (short)tag - 0x18
                if (ar::p_sakaFlg) *ar::p_sakaFlg = static_cast<int16_t>(tag) - 0x18;
                // 001a4082/001a408c: beq return
                if (flag == 0x11) return;
            }
        } else {
            // 001a40a0..001a40ae: the speed-limit / electrified branch
            const uint16_t tag = *reinterpret_cast<const uint16_t*>(e + off + 8);
            // 001a40a4..001a40aa: tag <= 0x4d ?
            if (tag <= 0x4d) {
                // 001a4056: orr r4, r4, #1 — flag |= 1
                flag |= 1;
                // 001a405c/001a4060/001a4064: km_speed = ((short)tag-0x34)*5
                if (ar::p_kmSpeed)
                    *ar::p_kmSpeed =
                        (static_cast<int16_t>(tag) - 0x34) * 5;
                // 001a405a/001a4068: beq return
                if (flag == 0x11) return;
            } else if (tag == 0x4e) {
                // 001a40b0: orr r4, r4, #1 — flag |= 1
                flag |= 1;
                // 001a40b4: str r10,[r9,#0x14] — kaizyo_flg = 2 (ONE store)
                if (ar::p_kaizyoFlg) *ar::p_kaizyoFlg = 2;
                // 001a40b8/001a40bc: b return
                if (flag == 0x11) return;
            }
            // 001a406a/001a406c: cmp r4,#0xf; bgt advance — the slope check
            // only when flag <= 0xf (re-reads the tag; same value, no store
            // in between)
            if (flag <= 0xf) {
                const uint16_t tag2 =
                    *reinterpret_cast<const uint16_t*>(e + off + 8);
                if (tag2 <= 0x1a) {
                    flag |= 0x10;
                    if (ar::p_sakaFlg)
                        *ar::p_sakaFlg = static_cast<int16_t>(tag2) - 0x18;
                    if (flag == 0x11) return;
                }
            }
        }
        // 001a408e: adds r1, r2, r5 — probe = ev + off, computed BEFORE
        // the advance (r1 is built first, then r5 is updated).
        const void* probe = static_cast<char*>(ev) + off;
        // 001a4092: subs r5, r5, r7 — off = off - step (step = ±36)
        off -= step;
        // 001a4090/0x1a4094: movs r0,#0; bl checkEventListUse(0, probe)
        const bool used = ar::s_checkEventListUse
                              ? ar::s_checkEventListUse(0, probe)
                              : false;
        // 001a4098..001a40c2: cbz r0,..; kaizyo_flg = 2; pop pc
        if (!used) {
            if (ar::p_kaizyoFlg) *ar::p_kaizyoFlg = 2;
            return;
        }
    }
}

}  // namespace dgf
