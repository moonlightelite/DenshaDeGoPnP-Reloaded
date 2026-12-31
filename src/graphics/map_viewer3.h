// src/graphics/map_viewer3.h — the byte-exact port of mapViewer3 (0x211955),
// the orphaned debug/dev harness (zero callers anywhere in the binary):
// structurally a sibling to testProcess() — a long init chain (queue/read the
// sun flare, CdSyncRead between nearly every call, MapRead/MapSet,
// ttTrainInit, the GameConditionBk |= 1 stamp), then an infinite
// do { ... } ttDelayTask(1) loop that free-drives the train along the
// currently-loaded route under direct debug-key control (the inkeyP words at
// +0x2c/+0x34 steer the speed factor and the speng engine bit; the inkeyP+0x4
// pointer's +0x38 word cycles a 0..5 index and previews the
// inKiraStar/outKiraStar sparkle effect) while pumping the normal game draw
// chain (GameViewProc .. RendMap).
//
// Source of truth: Ghidra program `dgf` — mapViewer3 @ 0x211955 (Thumb; the
// disassembly lists the entry at 0x211954, 214 instructions, code to
// 0x211bef plus a 12-byte float literal pool at 0x211bf2-0x211bfc). Raw
// disassembly (GROUND TRUTH) verified instruction-by-instruction. Decode
// facts (the places the decompiler misleads):
//
//  * FLOAT POOL (0x211bf2-0x211bfc): s17 <- 0x3c23d70a = 0.01f,
//    -0.01f, s18 <- 0x00000000 = 0.0f. (vpush {d8,d9} preserves s16-s19.)
//  * Speed-factor block (0x211a84-0x211ad8): s14 = +1.25f (0x3fa00000),
//    s15 = -1.25f (0xbfa00000); if (k2c & 4): s14 = s17, s15 = s16 (the
//    0.01/-0.01 pair). If bit 9 of k34 (lsls #0x16 sign): speng =
//    (speng == 0) (the clz/lsr #5 idiom at 0x211aa8-ab0). If bit 12 of
//    k2c (lsls #0x13 sign) clear AND speng == 0: s14 = s18 = 0.0f. If bit
//    14 of k2c (lsls #0x11 sign) set: speng = 0 (and the clamp is
//    SKIPPED). Else: s15 = -12.0f (0xc1400000); vcmpe s14, s15;
//    vmrs; vmov.ge s15, s14 — i.e. s15 = (s14 >= -12.0f) ? s14 : -12.0f,
//    ported as the explicit compare (the VFP flag sync).
//  * _RunMove (0x211adc-0x211af6): s13 = *(0x6f0458) = _RunDir raw;
//    vcvt.f32.s32 s14, s13 (int32 -> float); vmul.f32 s15, s15, s14;
//    vstr to 0x6f0450. _RunMove = s15 * (float)_RunDir — ONE multiply, no
//    FMA.
//  * BIT-INDEX TRAP (verified against the raw disasm): an ARM/Thumb
//    `lsls rX, rY, #n` + sign test checks bit (31-n) of rY — the shift
//    amount is NOT the bit index. The key38 block: bit 15 (lsls #0x10)
//    no-- wrap, bit 13 (lsls #0x12) no++ wrap, bit 4 (lsls #0x1b)
//    inKiraStar(0,no,0x1e), bit 5 (lsls #0x1a) inKiraStar(1,no,-1),
//    bit 6 (lsls #0x19) the outKiraStar pair. The flow is LINEAR with a
//    key RE-READ after each inKiraStar (0x211bd4-6 and 0x211bea-c):
//    the bit 5 and bit 6 checks both run on the CURRENT (re-read) key,
//    which is the decompiler's linear reading — it is correct here.
//
// ── Process-global layout (32-bit ARM, verified) ───────────────────────────
//   inkey block @ 0x6d18c8 (two adjacent pointer words):
//     0x6d18c8  inkeyP   ptr — the +0x2c/+0x34 key words (u32 reads)
//     0x6d18cc  inkeyP2  ptr — the +0x38 key word (u32 reads)
//   debug-control block @ 0x6ec270:
//     +0x0  no    s32 — the 0..5 sparkle-preview index (_2ddraw_test()::no)
//     +0x4  speng u32 — the engine bit (debugMoveEngine()::speng)
//   route/stop floats:
//     0x6ec1c4  distStop    f32
//     0x6ec1f0  runPos      f32 — stored = stopPos - distStop
//     0x6ec1fc  stopPos     f32
//     0x6ec200  distStopMax f32
//   run-route block @ 0x6f0434 (16 bytes; the RilMoveRoute/trStUpdateDist
//   seam args are this BLOCK's base address, 0x6f0434):
//     +0x0  pos   ptr — the ROUTE_POS* (trRilRoutePosToVector arg 1)
//     +0x4  dist  f32 — trRilRoutePosToVector arg 2 (s0)
//     +0x8  x     f32 — stored = local_48[0].x
//     +0xc  y     f32 — stored = local_48[0].y
//     +0x10 z     f32 — stored = local_48[0].z
//   run dynamics:
//     0x6f0450  runMove      f32 — stored = s15 * (float)runDir
//     0x6f0454  runDist      f32 — stored = distStopMax - distStop
//     0x6f0458  runDir       s32 — READ as int32, vcvt to float
//     0x6f045c  mainRailTagID s32 — MainGameMapCheck arg (RE-READ)
//     0x6f05a4  hwgpMain     ptr — DEREFFED once, WgpGetWin arg 1
//   0x6d74d0  gameConditionBk u32 — the |= 1 stamp (init chain)
//
// ── Porting conventions (matching auto_run_init.h / menu_task.h) ───────────
//  * The original is a 32-bit ARM binary; the 32-bit addresses above are the
//    audit trail. What is preserved byte-exactly is the BEHAVIOUR (the exact
//    call sequence with exact arguments + the exact store sequence + the
//    exact float ops in order).
//  * The 40 callees are SEAMS: the mv3Seams struct (one process-wide
//    instance). Unbound seams are skipped (the original always calls; the
//    bindings are the port's wiring).
//  * Every process-global is a FIELD of the MapViewer3State struct, bound as
//    a whole (mv3State slot) — the original reads/writes them in place; the
//    test binds a fixture. Null inkey pointers read key word 0 (hardening:
//    the original would fault).
//  * The infinite loop: the original NEVER returns. menu_task.h's
//    convention: mapViewer3Step() runs ONE loop iteration;
//    impl_mapViewer3() runs the init + the unbounded step loop exactly like
//    the original.
//
// ── UNBOUND in the host (not live code) ────────────────────────────────────
//  The stub dgf::mapViewer3() in native_ports.h:9147 is replaced by a
//  forwarder to impl_mapViewer3 at integration; the seams are bound there.
//  Until then the byte-exact test (tests/map_viewer3_test.cpp) is the only
//  consumer; it supplies recording fixtures for every seam.
#pragma once

#include <cstdint>

namespace dgf {

// ── The state (the process-globals the harness reads/writes) ───────────────
namespace gfx {

struct MapViewer3RunRoute {  // @ 0x6f0434 (16 bytes)
    void* pos = nullptr;  // +0x0 the ROUTE_POS*
    float dist = 0.0f;    // +0x4
    float x = 0.0f;       // +0x8
    float y = 0.0f;       // +0xc
    float z = 0.0f;       // +0x10
};

struct MapViewer3State {
    const uint32_t* inkeyP = nullptr;   // 0x6d18c8 (+0x2c/+0x34 keys)
    const uint32_t* inkeyP2 = nullptr;  // 0x6d18cc (+0x38 keys)
    int32_t no = 0;                     // 0x6ec270
    uint32_t speng = 0;                 // 0x6ec274
    float distStop = 0.0f;              // 0x6ec1c4
    float runPos = 0.0f;                // 0x6ec1f0
    float stopPos = 0.0f;               // 0x6ec1fc
    float distStopMax = 0.0f;           // 0x6ec200
    MapViewer3RunRoute runRoute;        // 0x6f0434 block
    float runMove = 0.0f;               // 0x6f0450
    float runDist = 0.0f;               // 0x6f0454
    int32_t runDir = 0;                 // 0x6f0458
    int32_t mainRailTagID = 0;          // 0x6f045c
    void* hwgpMain = nullptr;           // 0x6f05a4 (dereffed, by value)
    uint32_t gameConditionBk = 0;       // 0x6d74d0
};

}  // namespace gfx

namespace map_viewer3_detail {

// ── Function seams (original addresses, exact call shapes) ─────────────────
using VoidFn = void (*)();
using PtrFn = void (*)(void*);                        // 0x1e2cb0, 0x1962a4
using IntFn = void (*)(int);
using Int3Fn = void (*)(int, int, int);
using Int5Fn = void (*)(int, int, int, int, int);
using CrPrintFn = void (*)(const char*, int);          // 0x1abbd0 (variadic
                                                       //   in the original)
using RilMoveRouteFn = void (*)(void*, float);         // 0x208310
using TrStUpdateDistFn = void (*)(void*);              // 0x2105e4
using TrRilRoutePosToVectorFn = void (*)(void*, float, float*);  // 0x208128
using WgpGetWinFn = void* (*)(void*, int);             // 0x196d38
using TtDelayTaskFn = void (*)(int);                   // 0x198e1c

struct MapViewer3Seams {
    // ── the init chain (25 calls, cdSyncRead x6) ──
    VoidFn         queueGameSp           = nullptr;  // 0x1d19d4
    VoidFn         readSunFlare          = nullptr;  // 0x210c6c
    VoidFn         cdSyncRead            = nullptr;  // 0x1ad198
    Int5Fn         setStationStatus      = nullptr;  // 0x20ec10
    VoidFn         mapInit               = nullptr;  // 0x1ed218
    VoidFn         initMapMainBefore     = nullptr;  // 0x1e77a8
    IntFn          readDiaDecisionGameData = nullptr;  // 0x1eb860
    VoidFn         initSunFlare          = nullptr;  // 0x210cd4
    Int3Fn         queueSe               = nullptr;  // 0x20d10c
    VoidFn         initGameSp            = nullptr;  // 0x1d1898
    VoidFn         queueLecture          = nullptr;  // 0x1c6f80
    VoidFn         initLecture           = nullptr;  // 0x1c6ff4
    IntFn          changeGameViewType    = nullptr;  // 0x1dc230
    VoidFn         mapRead               = nullptr;  // 0x1ed714
    VoidFn         mapSet                = nullptr;  // 0x1ed92c
    VoidFn         initEffectAll         = nullptr;  // 0x1e6388
    VoidFn         ttTrainInit           = nullptr;  // 0x1b975c
    VoidFn         onGameSp              = nullptr;  // 0x1d1a94
    VoidFn         inGameSp              = nullptr;  // 0x1d1ab4
    // ── the per-frame loop ──
    VoidFn         setNochBrake          = nullptr;  // 0x200630
    IntFn          mainGameMapCheck      = nullptr;  // 0x1edd48
    Int3Fn         inKiraStar            = nullptr;  // 0x1d7b10
    IntFn          outKiraStar           = nullptr;  // 0x1d7ba8
    CrPrintFn      crPrint               = nullptr;  // 0x1abbd0
    RilMoveRouteFn rilMoveRoute          = nullptr;  // 0x208310
    TrStUpdateDistFn trStUpdateDist      = nullptr;  // 0x2105e4
    TrRilRoutePosToVectorFn trRilRoutePosToVector = nullptr;  // 0x208128
    VoidFn         gameViewProc          = nullptr;  // 0x1dc358
    PtrFn          setLight              = nullptr;  // 0x1e2cb0 (r0 = 0)
    WgpGetWinFn    wgpGetWin             = nullptr;  // 0x196d38
    PtrFn          winAddPacketDBCommonInfo = nullptr;  // 0x1962a4 (r0 = win)
    VoidFn         procLecture           = nullptr;  // 0x1c70ec
    VoidFn         procDispConductor     = nullptr;  // 0x1c3844
    VoidFn         procGameSp            = nullptr;  // 0x1d1be0
    VoidFn         procWordMenu          = nullptr;  // 0x224988
    VoidFn         procSprMove           = nullptr;  // 0x20db60
    VoidFn         procSprAttach         = nullptr;  // 0x20d988
    VoidFn         procSprShade          = nullptr;  // 0x20df3c
    VoidFn         rendMap               = nullptr;  // 0x209784
    TtDelayTaskFn  ttDelayTask           = nullptr;  // 0x198e1c
};
// The seam table (one process-wide instance; the host installs it).
inline MapViewer3Seams mv3Seams{};

// ── Global-data seam (the state struct, bound as a whole) ──────────────────
inline gfx::MapViewer3State* mv3State = nullptr;

}  // namespace map_viewer3_detail

// ── mapViewer3 (0x211955) — the byte-exact port ────────────────────────────

// The 25-call init chain + the gameConditionBk |= 1 stamp, in the
// ORIGINAL's address order (cdSyncRead at 0x1ad198 fires six times;
// the stamp lands between ttTrainInit and onGameSp).
inline void mapViewer3Init() {
    namespace mv3 = map_viewer3_detail;
    using namespace mv3;
    auto& S = mv3Seams;
    auto* st = mv3State;

    // 00211968
    if (S.queueGameSp) S.queueGameSp();
    // 0021196c
    if (S.readSunFlare) S.readSunFlare();
    // 00211970
    if (S.cdSyncRead) S.cdSyncRead();
    // 00211974..00211984
    if (S.setStationStatus) S.setStationStatus(0x1f, 0, 0, -1, 0);
    // 00211988
    if (S.mapInit) S.mapInit();
    // 0021198c
    if (S.initMapMainBefore) S.initMapMainBefore();
    // 00211990/00211996
    if (S.readDiaDecisionGameData) S.readDiaDecisionGameData(0);
    // 0021199a
    if (S.cdSyncRead) S.cdSyncRead();
    // 0021199e
    if (S.readSunFlare) S.readSunFlare();
    // 002119a2
    if (S.cdSyncRead) S.cdSyncRead();
    // 002119a6
    if (S.initSunFlare) S.initSunFlare();
    // 002119aa..002119b4
    if (S.queueSe) S.queueSe(0, 0x6c, 0);
    // 002119b8
    if (S.cdSyncRead) S.cdSyncRead();
    // 002119bc
    if (S.initGameSp) S.initGameSp();
    // 002119c0
    if (S.queueLecture) S.queueLecture();
    // 002119c4
    if (S.cdSyncRead) S.cdSyncRead();
    // 002119c8
    if (S.initLecture) S.initLecture();
    // 002119cc/002119d2
    if (S.changeGameViewType) S.changeGameViewType(0);
    // 002119d6
    if (S.mapRead) S.mapRead();
    // 002119da
    if (S.cdSyncRead) S.cdSyncRead();
    // 002119de
    if (S.mapSet) S.mapSet();
    // 002119e2
    if (S.initEffectAll) S.initEffectAll();
    // 002119e6
    if (S.ttTrainInit) S.ttTrainInit();
    // 00211a04..00211a28: ldr r2,[r3]; orr r2,r2,#1; str r2,[r3]
    // (0x6d74d0) — gameConditionBk |= 1 (BETWEEN ttTrainInit and onGameSp)
    if (st) st->gameConditionBk |= 1;
    // 00211a56
    if (S.onGameSp) S.onGameSp();
    // 00211a5a
    if (S.inGameSp) S.inGameSp();
}

// ONE loop iteration (the menu_task.h convention for the original's
// infinite do { ... } ttDelayTask(1) loop).
inline void mapViewer3Step() {
    namespace mv3 = map_viewer3_detail;
    using namespace mv3;
    auto& S = mv3Seams;
    auto* st = mv3State;
    if (!st) return;  // hardening: unbound state (the original faults)

    // 00211b80: bl setNochBrake
    if (S.setNochBrake) S.setNochBrake();
    // 00211b84/00211b88: r0 = *(0x6f045c) RE-READ; bl MainGameMapCheck
    if (S.mainGameMapCheck) S.mainGameMapCheck(st->mainRailTagID);

    // 00211b8c/00211b90: key38 = *(inkeyP2 + 0x38)
    const uint32_t* kp2 = st->inkeyP2;
    uint32_t key = kp2 ? kp2[0x38 / 4] : 0;  // hardening: null -> 0
    {
        // 00211b90..00211b9c: bit 15 (lsls #0x10 sign) -> no-- (wrap to 5)
        if (key & (1u << 15)) {
            const int32_t no = st->no - 1;
            st->no = no;
            if (no < 0) st->no = 5;  // 00211b9e-00211ba8 (itttt lt)
        }
        // 00211baa..00211bc2: bit 13 (lsls #0x12 sign) -> no++ (wrap to 0)
        if (key & (1u << 13)) {
            const int32_t no = st->no + 1;
            st->no = no;
            if (no > 5) st->no = 0;  // 00211bb8-00211bc2 (itttt gt)
        }
        // 00211bc4/0x211bc6: bit 4 (lsls #0x1b sign)
        if (key & (1u << 4)) {
            // 00211bca..00211bd0: inKiraStar(0, no, 0x1e)
            if (S.inKiraStar) S.inKiraStar(0, st->no, 0x1e);
            // 00211bd4/00211bd6: key RE-READ
            key = kp2 ? kp2[0x38 / 4] : 0;
        }
        // 00211bd8 (the bit-4 path) / 00211a60 (the bit-4-clear path):
        // bit 5 (lsls #0x1a sign) on the CURRENT key
        if (key & (1u << 5)) {
            // 00211bde..00211be6: inKiraStar(1, no, -1)
            if (S.inKiraStar) S.inKiraStar(1, st->no, -1);
            // 00211bea/00211bec: key RE-READ
            key = kp2 ? kp2[0x38 / 4] : 0;
        }
        // 00211a66: bit 6 (lsls #0x19 sign) on the CURRENT key
        if (key & (1u << 6)) {
            if (S.outKiraStar) S.outKiraStar(0);
            if (S.outKiraStar) S.outKiraStar(1);
        }
        // bit 6 clear: fall through to the crPrint (0x211a68 bpl).
    }
    // 00211a76..00211a80: crPrint("  no : %d\n", no) (the string at
    // 0x4318c0)
    if (S.crPrint) S.crPrint("  no : %d\n", st->no);

    // ── the speed-factor block (0x211a84-0x211af6) ─────────────────────────
    const uint32_t* kp = st->inkeyP;
    const uint32_t k2c = kp ? kp[0x2c / 4] : 0;  // 00211a8e *(inkeyP+0x2c)
    const uint32_t k34 = kp ? kp[0x34 / 4] : 0;  // 00211a90 *(inkeyP+0x34)
    // 00211a86/00211a8a: s14 = 1.25f, s15 = -1.25f
    float pos = 1.25f, neg = -1.25f;
    // 00211a92..00211aa0: (k2c & 4) -> the 0.01/-0.01 pair (the pool)
    if (k2c & 4) {
        pos = 0.01f;
        neg = -0.01f;
    }
    // 00211aa4..00211ab0: bit 9 (lsls #0x16 sign) of k34 -> speng = (speng == 0)
    if (k34 & (1u << 9)) st->speng = (st->speng == 0) ? 1u : 0u;
    // 00211ab2..00211abc: bit 12 (lsls #0x13 sign) of k2c clear AND
    // speng == 0 -> pos = 0.0f
    if ((k2c & (1u << 12)) == 0 && st->speng == 0) pos = 0.0f;
    // 00211ac0..00211ad8: bit 14 (lsls #0x11 sign) of k2c
    if (k2c & (1u << 14)) {
        st->speng = 0;  // 00211ac4/00211ac6 (the clamp is SKIPPED)
    } else {
        neg = -12.0f;  // 00211aca (0xc1400000)
        // 00211ace/ad2/ad8: vcmpe s14,s15; vmrs; vmov.ge — the FPU flag
        // select, ported as the explicit compare (VFP flag-sync trap).
        if (pos >= -12.0f) neg = pos;
    }
    // 00211adc..00211af6: s13 = *(0x6f0458); vcvt.f32.s32 s14,s13;
    // vmul.f32 s15,s15,s14; vstr s15,[0x6f0450]
    const float dir = static_cast<float>(st->runDir);
    st->runMove = neg * dir;  // ONE multiply, no FMA

    // ── the route update (0x211afa-0x211b3e) ───────────────────────────────
    // 00211afa: r0 = 0x6f0434 (the block BASE), s0 = runMove
    if (S.rilMoveRoute) S.rilMoveRoute(&st->runRoute, st->runMove);
    // 00211b06: r0 = 0x6f0434
    if (S.trStUpdateDist) S.trStUpdateDist(&st->runRoute);
    // 00211b0a..00211b12: s0 = *(0x6f0438) (the dist word), r0 = the pos
    // pointer word, r1 = local_48 (the ALVector[3] on the original's stack)
    float vec[9];  // local_48 (uninitialised in the original too)
    if (S.trRilRoutePosToVector)
        S.trRilRoutePosToVector(st->runRoute.pos, st->runRoute.dist, vec);
    // 00211b16/0x211b1a/0x211b20: s15 = distStop, s14 = stopPos,
    // s13 = distStopMax
    const float ds = st->distStop;
    const float sp = st->stopPos;
    const float dsm = st->distStopMax;
    // 00211b26: vsub s14,s14,s15 — runPos = stopPos - distStop
    const float s14v = sp - ds;
    // 00211b2e: vsub s15,s13,s15 — runDist = distStopMax - distStop
    const float s15v = dsm - ds;
    // The stores, disasm order:
    st->runRoute.x = vec[0];  // 00211b2a *(0x6f043c)
    st->runPos = s14v;        // 00211b34 *(0x6ec1f0)
    st->runRoute.y = vec[1];  // 00211b3a *(0x6f0440)
    st->runRoute.z = vec[2];  // 00211b3c *(0x6f0444)
    st->runDist = s15v;       // 00211b3e *(0x6f0454)

    // ── the draw chain (0x211b42-0x211b7c) ─────────────────────────────────
    // 00211b42
    if (S.gameViewProc) S.gameViewProc();
    // 00211b46/00211b48: r0 = 0
    if (S.setLight) S.setLight(nullptr);
    // 00211b4c..00211b52: r0 = *(0x6f05a4) (DEREFFED), r1 = 0
    void* win = S.wgpGetWin ? S.wgpGetWin(st->hwgpMain, 0) : nullptr;
    // 00211b56
    if (S.winAddPacketDBCommonInfo)
        S.winAddPacketDBCommonInfo(win);
    // 00211b5a
    if (S.procLecture) S.procLecture();
    // 00211b5e
    if (S.procDispConductor) S.procDispConductor();
    // 00211b62
    if (S.procGameSp) S.procGameSp();
    // 00211b66
    if (S.procWordMenu) S.procWordMenu();
    // 00211b6a
    if (S.procSprMove) S.procSprMove();
    // 00211b6e
    if (S.procSprAttach) S.procSprAttach();
    // 00211b72
    if (S.procSprShade) S.procSprShade();
    // 00211b76
    if (S.rendMap) S.rendMap();
    // 00211b7a/00211b7c: r0 = 1 — the loop delay (the original then loops
    // FOREVER back to 0x211b80).
    if (S.ttDelayTask) S.ttDelayTask(1);
}

// The full original: the init chain + the infinite step loop (never
// returns, exactly like the original's do { ... } while(true)).
inline void impl_mapViewer3() {
    mapViewer3Init();
    for (;;) mapViewer3Step();
}

}  // namespace dgf
