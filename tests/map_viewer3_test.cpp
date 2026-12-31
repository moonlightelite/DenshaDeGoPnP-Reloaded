// tests/map_viewer3_test.cpp — lock test for the byte-exact port of
// mapViewer3 (0x211955, 214 instructions, 0x211954-0x211bef + a 12-byte
// float pool at 0x211bf0-0x211bfc): the orphaned debug harness — a 25-call
// init chain (CdSyncRead x6, the gameConditionBk |= 1 stamp between
// ttTrainInit and onGameSp), then one infinite do { ... } ttDelayTask(1)
// loop. Each seam is a recording fixture; every store lands in a bound
// MapViewer3State fixture and is asserted exactly (32-bit floats included).
//
// The exact operation sequence locked here (per phase below):
//   Phase 1: the 25-call init order + every argument + the stamp.
//   Phase 2: a keyless step — the full 21-call loop order, crPrint, the
//            runMove clamp chain (pos zeroed by speng, neg clamped to pos),
//            the 5 stores (x/y/z/runPos/runDist), the draw chain.
//   Phase 3: the k2c bit 2 (the 0.01/-0.01 pool pair) with speng gating.
//   Phase 4: the k2c bit 14 (speng = 0, the clamp SKIPPED) and bit 12 (the
//            pos de-zero) — the runMove values locked bit-for-bit.
//   Phase 5: the k34 bit 9 speng toggle (0<->1).
//   Phase 6: the key38 bit-15/b13 no-- / no++ wraparound (0..5).
//   Phase 7: the key38 bit-4/b5/b6 kira-star block, including the
//            bit-5-set / bit-4-clear path: inKiraStar(1, no, -1) (the
//            0x211a60/0x211a62 branch) — bit 6 alone gives the OUT pair.
//   Phase 8: negative controls (null inkey -> key 0; unbound state;
//            unbound seams).
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "graphics/map_viewer3.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                        \
    do {                                                                        \
        if (!(cond)) {                                                          \
            std::printf("FAIL %s (tests/map_viewer3_test.cpp:%d)\n", msg,       \
                        __LINE__);                                              \
            ++failures;                                                         \
        }                                                                       \
    } while (0)

// ── The op recorder ────────────────────────────────────────────────────────
enum {
    OP_QUEUEGAMESP = 1, OP_READSUNFLARE, OP_CD_SYNCREAD, OP_SETSTATION,
    OP_MAPINIT, OP_INITMAPMAINBEFORE, OP_READDIADATA, OP_INITSUNFLARE,
    OP_QUEUESE, OP_INITGAMESP, OP_QUEUELECTURE, OP_INITLECTURE,
    OP_CHANGEVIEWS, OP_MAPREAD, OP_MAPSET, OP_INITEFFECTALL, OP_TTTRAININIT,
    OP_STAMP, OP_ONGAMESP, OP_INGAMESP,
    OP_SETNOCHBRAKE, OP_MAPCHECK, OP_INKIRA, OP_OUTKIRA, OP_CRPRINT,
    OP_RILMOVEROUTE, OP_TRSTUPDATEDIST, OP_POS2VECTOR, OP_GAMEVIEWPROC,
    OP_SETLIGHT, OP_WGPGETWIN, OP_WINADDPACKET, OP_PROCLECTURE,
    OP_PROCDISPCONDUCTOR, OP_PROCGAMESP, OP_PROCWORDMENU, OP_PROCSPRMOVE,
    OP_PROCSPRATTACH, OP_PROCSPRSHADE, OP_RENDMAP, OP_TTDELAY,
};

struct Op {
    int kind = 0;
    int a = 0, b = 0, c = 0;      // the int args
    float f = 0.0f;               // a float arg
    void* p = nullptr;            // a pointer arg
    int sysTimeAtCall = -12345;   // (unused for mapViewer3; kept uniform)
};

static Op g_ops[256];
static int g_opsN = 0;

static void logOp(int kind, int a = 0, int b = 0, int c = 0) {
    Op& o = g_ops[g_opsN < 256 ? g_opsN : 255];
    o = Op{};
    o.kind = kind;
    o.a = a;
    o.b = b;
    o.c = c;
    if (g_opsN < 256) ++g_opsN;
}

static void resetOps() {
    g_opsN = 0;
}

// ── The world fixture ──────────────────────────────────────────────────────
static uint32_t g_key[0x40];   // the inkeyP block
static uint32_t g_key2[0x40];  // the inkeyP2 block
static gfx::MapViewer3State g_state;
static int g_delayTicks = 0;
static int g_kiraCallN = 0;
static void* g_lastRilRouteBase = nullptr;
static float g_lastRilRouteMove = 0.0f;
static void* g_lastPos2VecPos = nullptr;
static float g_lastPos2VecDist = 0.0f;
static void* g_lastWin = nullptr;
static void* g_fakeWin = (void*)0xC0FFEE11;

static void resetWorld() {
    resetOps();
    std::memset(g_key, 0, sizeof(g_key));
    std::memset(g_key2, 0, sizeof(g_key2));
    g_state = gfx::MapViewer3State{};
    g_state.inkeyP = g_key;
    g_state.inkeyP2 = g_key2;
    g_state.mainRailTagID = 0x55;
    g_state.runDir = 1;
    g_state.hwgpMain = (void*)0x6f05a4;
    g_state.gameConditionBk = 0;
    g_state.no = 0;
    g_state.speng = 0;
    g_state.distStop = 2.5f;
    g_state.stopPos = 10.0f;
    g_state.distStopMax = 40.0f;
    g_state.runRoute.pos = (void*)0x6f0434;
    g_state.runRoute.dist = 7.25f;
    g_state.runRoute.x = 0.0f;
    g_state.runRoute.y = 0.0f;
    g_state.runRoute.z = 0.0f;
    g_delayTicks = 0;
    g_kiraCallN = 0;
    g_lastWin = nullptr;
    map_viewer3_detail::mv3Seams = map_viewer3_detail::MapViewer3Seams{};
    map_viewer3_detail::mv3State = &g_state;
}

static void bindAll() {
    using mv3seams_t = map_viewer3_detail::MapViewer3Seams;
    auto& S = map_viewer3_detail::mv3Seams;
    // ── the init chain ──
    S.queueGameSp = [](void) { logOp(OP_QUEUEGAMESP); };
    S.readSunFlare = [](void) { logOp(OP_READSUNFLARE); };
    S.cdSyncRead = [](void) { logOp(OP_CD_SYNCREAD); };
    S.setStationStatus = [](int a, int b, int c, int d, int e) {
        logOp(OP_SETSTATION, a, b, c);
        CHECK(d == -1 && e == 0, "setStationStatus(0x1f,0,0,-1,0)");
    };
    S.mapInit = [](void) { logOp(OP_MAPINIT); };
    S.initMapMainBefore = [](void) { logOp(OP_INITMAPMAINBEFORE); };
    S.readDiaDecisionGameData = [](int a) { logOp(OP_READDIADATA, a); };
    S.initSunFlare = [](void) { logOp(OP_INITSUNFLARE); };
    S.queueSe = [](int a, int b, int c) { logOp(OP_QUEUESE, a, b, c); };
    S.initGameSp = [](void) { logOp(OP_INITGAMESP); };
    S.queueLecture = [](void) { logOp(OP_QUEUELECTURE); };
    S.initLecture = [](void) { logOp(OP_INITLECTURE); };
    S.changeGameViewType = [](int a) { logOp(OP_CHANGEVIEWS, a); };
    S.mapRead = [](void) { logOp(OP_MAPREAD); };
    S.mapSet = [](void) { logOp(OP_MAPSET); };
    S.initEffectAll = [](void) { logOp(OP_INITEFFECTALL); };
    S.ttTrainInit = [](void) { logOp(OP_TTTRAININIT); };
    S.onGameSp = [](void) { logOp(OP_ONGAMESP); };
    S.inGameSp = [](void) { logOp(OP_INGAMESP); };
    // ── the per-frame loop ──
    S.setNochBrake = [](void) { logOp(OP_SETNOCHBRAKE); };
    S.mainGameMapCheck = [](int a) { logOp(OP_MAPCHECK, a); };
    S.inKiraStar = [](int a, int b, int c) {
        logOp(OP_INKIRA, a, b, c);
        ++g_kiraCallN;
    };
    S.outKiraStar = [](int a) { logOp(OP_OUTKIRA, a); };
    S.crPrint = [](const char* fmt, int a) {
        logOp(OP_CRPRINT, 0, 0, a);
        CHECK(std::strcmp(fmt, "  no : %d\n") == 0, "crPrint fmt string");
    };
    S.rilMoveRoute = [](void* base, float mv) {
        logOp(OP_RILMOVEROUTE);
        g_lastRilRouteBase = base;
        g_lastRilRouteMove = mv;
    };
    S.trStUpdateDist = [](void* base) {
        logOp(OP_TRSTUPDATEDIST);
        CHECK(base == &g_state.runRoute, "trStUpdateDist(&runRoute)");
    };
    S.trRilRoutePosToVector = [](void* pos, float dist, float* out) {
        logOp(OP_POS2VECTOR);
        g_lastPos2VecPos = pos;
        g_lastPos2VecDist = dist;
        // The fixture vector: a recognisable triple (verified through the
        // state stores in checkStepTail).
        out[0] = 100.0f;
        out[1] = 200.0f;
        out[2] = 300.0f;
    };
    S.gameViewProc = [](void) { logOp(OP_GAMEVIEWPROC); };
    S.setLight = [](void* l) {
        logOp(OP_SETLIGHT);
        CHECK(l == nullptr, "setLight(0)");
    };
    S.wgpGetWin = [](void* h, int a) -> void* {
        logOp(OP_WGPGETWIN, 0, 0, a);
        CHECK(h == g_state.hwgpMain, "wgpGetWin(*(0x6f05a4), 0)");
        return g_fakeWin;
    };
    S.winAddPacketDBCommonInfo = [](void* w) {
        logOp(OP_WINADDPACKET);
        g_lastWin = w;
    };
    S.procLecture = [](void) { logOp(OP_PROCLECTURE); };
    S.procDispConductor = [](void) { logOp(OP_PROCDISPCONDUCTOR); };
    S.procGameSp = [](void) { logOp(OP_PROCGAMESP); };
    S.procWordMenu = [](void) { logOp(OP_PROCWORDMENU); };
    S.procSprMove = [](void) { logOp(OP_PROCSPRMOVE); };
    S.procSprAttach = [](void) { logOp(OP_PROCSPRATTACH); };
    S.procSprShade = [](void) { logOp(OP_PROCSPRSHADE); };
    S.rendMap = [](void) { logOp(OP_RENDMAP); };
    S.ttDelayTask = [](int a) {
        logOp(OP_TTDELAY, a);
        ++g_delayTicks;
    };
}

// The expected full-step op order (21 calls, keyless): indices into g_ops.
static const int kStepOrder[] = {
    OP_SETNOCHBRAKE,  OP_MAPCHECK, OP_CRPRINT, OP_RILMOVEROUTE,
    OP_TRSTUPDATEDIST, OP_POS2VECTOR, OP_GAMEVIEWPROC, OP_SETLIGHT,
    OP_WGPGETWIN,     OP_WINADDPACKET, OP_PROCLECTURE, OP_PROCDISPCONDUCTOR,
    OP_PROCGAMESP,    OP_PROCWORDMENU, OP_PROCSPRMOVE, OP_PROCSPRATTACH,
    OP_PROCSPRSHADE,  OP_RENDMAP, OP_TTDELAY,
};

// Check the tail of a step (from the crPrint on): the 19 non-key ops after
// it, in order, with their arguments.
static void checkStepTail(int firstIdx, int expectedNo) {
    const int tail[] = {
        OP_CRPRINT, OP_RILMOVEROUTE, OP_TRSTUPDATEDIST, OP_POS2VECTOR,
        OP_GAMEVIEWPROC, OP_SETLIGHT, OP_WGPGETWIN, OP_WINADDPACKET,
        OP_PROCLECTURE, OP_PROCDISPCONDUCTOR, OP_PROCGAMESP, OP_PROCWORDMENU,
        OP_PROCSPRMOVE, OP_PROCSPRATTACH, OP_PROCSPRSHADE, OP_RENDMAP,
        OP_TTDELAY,
    };
    for (int i = 0; i < 17; ++i)
        CHECK(g_ops[firstIdx + i].kind == tail[i], "step tail order");
    CHECK(g_ops[firstIdx].c == expectedNo, "crPrint(no)");
    CHECK(g_lastRilRouteBase == &g_state.runRoute,
          "rilMoveRoute(&runRoute, runMove)");
    CHECK(g_lastRilRouteMove == g_state.runMove,
          "rilMoveRoute carries the runMove value");
    CHECK(g_lastPos2VecPos == g_state.runRoute.pos,
          "pos2vec arg1 = runRoute.pos");
    CHECK(g_lastPos2VecDist == g_state.runRoute.dist,
          "pos2vec arg2 = runRoute.dist");
    // The 5 stores (the fixture triple 100/200/300):
    CHECK(g_state.runRoute.x == 100.0f, "runRoute.x = vec[0]");
    CHECK(g_state.runRoute.y == 200.0f, "runRoute.y = vec[1]");
    CHECK(g_state.runRoute.z == 300.0f, "runRoute.z = vec[2]");
    CHECK(g_state.runPos == (g_state.stopPos - g_state.distStop),
          "runPos = stopPos - distStop");
    CHECK(g_state.runDist == (g_state.distStopMax - g_state.distStop),
          "runDist = distStopMax - distStop");
    // The draw chain:
    CHECK(g_lastWin == g_fakeWin, "winAddPacketDBCommonInfo(wgpGetWin result)");
    CHECK(g_ops[firstIdx + 6].c == 0, "wgpGetWin arg2 = 0");
    CHECK(g_ops[firstIdx + 16].a == 1, "ttDelayTask(1)");
}

int main() {
    // ── Phase 1: the init (25 calls, exact order + arguments) ──────────────
    {
        resetWorld();
        bindAll();
        const uint32_t bk0 = g_state.gameConditionBk;
        mapViewer3Init();

        CHECK(g_opsN == 25, "init logs exactly 25 ops");
        const int expect[] = {
            OP_QUEUEGAMESP, OP_READSUNFLARE, OP_CD_SYNCREAD, OP_SETSTATION,
            OP_MAPINIT, OP_INITMAPMAINBEFORE, OP_READDIADATA, OP_CD_SYNCREAD,
            OP_READSUNFLARE, OP_CD_SYNCREAD, OP_INITSUNFLARE, OP_QUEUESE,
            OP_CD_SYNCREAD, OP_INITGAMESP, OP_QUEUELECTURE, OP_CD_SYNCREAD,
            OP_INITLECTURE, OP_CHANGEVIEWS, OP_MAPREAD, OP_CD_SYNCREAD,
            OP_MAPSET, OP_INITEFFECTALL, OP_TTTRAININIT, OP_ONGAMESP,
            OP_INGAMESP,
        };
        for (int i = 0; i < 25; ++i)
            CHECK(g_ops[i].kind == expect[i], "init call order");
        // The arguments:
        CHECK(g_ops[3].a == 0x1f && g_ops[3].b == 0 && g_ops[3].c == 0,
              "setStationStatus(0x1f, 0, 0)");
        CHECK(g_ops[6].a == 0, "readDiaDecisionGameData(0)");
        CHECK(g_ops[11].a == 0 && g_ops[11].b == 0x6c && g_ops[11].c == 0,
              "queueSe(0, 0x6c, 0)");
        CHECK(g_ops[17].a == 0, "changeGameViewType(0)");
        // The gameConditionBk |= 1 stamp (between ttTrainInit and onGameSp —
        // the op recorder cannot observe it directly; assert the state):
        CHECK(g_state.gameConditionBk == (bk0 | 1),
              "gameConditionBk |= 1 stamped");
    }

    // ── Phase 2: a keyless step (all defaults) ─────────────────────────────
    {
        resetWorld();
        bindAll();
        mapViewer3Step();

        CHECK(g_opsN == 19, "keyless step logs 19 ops");
        for (int i = 0; i < 19; ++i)
            CHECK(g_ops[i].kind == kStepOrder[i], "keyless step order");
        CHECK(g_ops[1].a == 0x55, "mainGameMapCheck(mainRailTagID)");
        // The speed chain (k2c = 0, k34 = 0, speng = 0, runDir = 1):
        // pos: 1.25 -> (bit13 clear && speng==0) -> 0.0; neg: -12 clamp,
        // pos(0.0) >= -12 -> neg = 0.0; runMove = 0.0 * 1 = 0.0
        CHECK(g_state.speng == 0, "speng untouched (no k34 bit16)");
        CHECK(g_state.runMove == 0.0f, "runMove = 0.0 (keyless)");
        checkStepTail(2, g_state.no);
    }

    // ── Phase 3: k2c bit 2 (the 0.01/-0.01 pool pair) ──────────────────────
    {
        resetWorld();
        bindAll();
        g_key[0x2c / 4] = 4;  // bit 2 only
        mapViewer3Step();
        // pos: 0.01 -> (bit13 clear && speng==0) -> 0.0; neg clamps to 0.0.
        CHECK(g_state.runMove == 0.0f, "k2c&4 with speng=0: pos still 0.0");

        // With speng = 1 the de-zero is skipped: pos = 0.01 survives.
        resetOps();
        g_state.speng = 1;
        g_state.runDir = 2;
        mapViewer3Step();
        // neg: bit11 clear -> -12; clamp: 0.01 >= -12 -> neg = 0.01;
        // runMove = 0.01 * 2 = 0.02 (exact? 0.01f*2.0f is exact: an
        // exponent shift).
        CHECK(g_state.runMove == 0.02f, "k2c&4 with speng=1: 0.01 * 2");
        CHECK(g_state.speng == 1, "speng still 1 (no k34 bit16)");
    }

    // ── Phase 4: k2c bit 14 (clamp SKIPPED) + bit 12 (de-zero off) ────────
    {
        resetWorld();
        bindAll();
        g_key[0x2c / 4] = (1u << 14);  // bit 14 only
        g_state.runDir = 1;
        g_state.speng = 1;
        mapViewer3Step();
        // pos: 1.25 (no bit2); bit12 clear but speng=1 -> stays 1.25;
        // bit14 SET: speng = 0, the clamp is SKIPPED -> neg keeps its
        // pre-clamp value -1.25; runMove = -1.25 * 1 = -1.25
        CHECK(g_state.speng == 0, "bit14: speng = 0");
        CHECK(g_state.runMove == -1.25f, "bit14: runMove = -1.25 * 1");

        // bit 14 + bit 2: the 0.01 pair, clamp skipped -> neg = -0.01;
        // runMove = -0.01 * 3.
        resetOps();
        g_state.speng = 1;
        g_state.runDir = 3;
        g_key[0x2c / 4] = (1u << 14) | 4;
        mapViewer3Step();
        CHECK(g_state.speng == 0, "bit14+bit2: speng = 0");
        CHECK(g_state.runMove == (-0.01f * 3), "bit14+bit2: -0.01 * 3");

        // bit 12 set: the de-zero is off even with speng = 0; pos = 1.25;
        // neg: -12 clamp, 1.25 >= -12 -> neg = 1.25; runMove = 1.25 * 1.
        resetOps();
        g_state.speng = 0;
        g_state.runDir = 1;
        g_key[0x2c / 4] = (1u << 12);
        mapViewer3Step();
        CHECK(g_state.runMove == 1.25f, "bit12: runMove = 1.25 * 1");
    }

    // ── Phase 5: k34 bit 9 (the speng toggle) ─────────────────────────────
    {
        resetWorld();
        bindAll();
        g_key[0x34 / 4] = (1u << 9);
        g_state.speng = 0;
        mapViewer3Step();
        CHECK(g_state.speng == 1, "toggle 0 -> 1");
        mapViewer3Step();
        CHECK(g_state.speng == 0, "toggle 1 -> 0");
        mapViewer3Step();
        CHECK(g_state.speng == 1, "toggle 0 -> 1 again");
    }

    // ── Phase 6: key38 bit 15 / bit 13 (the no wraparound) ────────────────
    {
        resetWorld();
        bindAll();
        g_state.no = 3;
        g_key2[0x38 / 4] = (1u << 15);  // no--
        mapViewer3Step();
        CHECK(g_state.no == 2, "no-- (3 -> 2)");
        g_state.no = 0;
        mapViewer3Step();
        CHECK(g_state.no == 5, "no-- wrap (0 -> 5)");
        g_key2[0x38 / 4] = (1u << 13);  // no++
        g_state.no = 5;
        mapViewer3Step();
        CHECK(g_state.no == 0, "no++ wrap (5 -> 0)");
        g_state.no = 2;
        mapViewer3Step();
        CHECK(g_state.no == 3, "no++ (2 -> 3)");
    }

    // ── Phase 7: the kira-star key38 block ─────────────────────────────────
    {
        // (a) bit 4 only: inKiraStar(0, no, 0x1e), then re-read: bits 5/6
        // clear -> no inKiraStar(1), no out.
        resetWorld();
        bindAll();
        g_state.no = 4;
        g_key2[0x38 / 4] = (1u << 4);
        mapViewer3Step();
        CHECK(g_opsN == 20, "bit4: 19 + 1 inKiraStar(0)");
        CHECK(g_ops[2].kind == OP_INKIRA, "inKiraStar before crPrint");
        CHECK(g_ops[2].a == 0 && g_ops[2].b == 4 && g_ops[2].c == 0x1e,
              "inKiraStar(0, no, 0x1e)");
        checkStepTail(3, g_state.no);

        // (b) bit 4 + bit 5 (held): inKiraStar(0, no, 0x1e) then
        // inKiraStar(1, no, -1); re-read bit 6 clear -> no out.
        resetWorld();
        bindAll();
        g_state.no = 4;
        g_key2[0x38 / 4] = (1u << 4) | (1u << 5);
        mapViewer3Step();
        CHECK(g_opsN == 21, "bit4+5: 19 + 2 inKiraStar");
        CHECK(g_ops[2].a == 0 && g_ops[2].c == 0x1e, "inKiraStar(0, no, 0x1e)");
        CHECK(g_ops[3].a == 1 && g_ops[3].b == 4 && g_ops[3].c == -1,
              "inKiraStar(1, no, -1)");
        checkStepTail(4, g_state.no);

        // (c) bit 4 + bit 6 (held): inKiraStar(0, no, 0x1e); re-read bit
        // 5 clear; re-read bit 6 SET -> the OUT PAIR.
        resetWorld();
        bindAll();
        g_state.no = 4;
        g_key2[0x38 / 4] = (1u << 4) | (1u << 6);
        mapViewer3Step();
        CHECK(g_opsN == 22, "bit4+6: 19 + inKira(0) + out(0) + out(1)");
        CHECK(g_ops[2].a == 0 && g_ops[2].c == 0x1e, "inKiraStar(0)");
        CHECK(g_ops[3].kind == OP_OUTKIRA && g_ops[3].a == 0, "outKiraStar(0)");
        CHECK(g_ops[4].kind == OP_OUTKIRA && g_ops[4].a == 1, "outKiraStar(1)");
        checkStepTail(5, g_state.no);

        // (d) bit 5 set with bit 4 CLEAR: the 0x211a60/0x211a62 branch —
        // inKiraStar(1, no, -1) on the ORIGINAL key (bmi.w 0x211bde),
        // re-read bit 5 held, re-read bit 6 clear -> NO out pair.
        resetWorld();
        bindAll();
        g_state.no = 2;
        g_key2[0x38 / 4] = (1u << 5);
        mapViewer3Step();
        CHECK(g_opsN == 20, "bit5 only: 19 + inKira(1)");
        CHECK(g_ops[2].kind == OP_INKIRA, "bit5(b4 clear): inKiraStar FIRST");
        CHECK(g_ops[2].a == 1 && g_ops[2].b == 2 && g_ops[2].c == -1,
              "inKiraStar(1, no, -1)");
        checkStepTail(3, g_state.no);

        // (e) bit 5 set only for the FIRST read (the re-read is cleared by
        // the fixture via inKiraStar's side effect): inKira(1) but NO out
        // pair.
        resetWorld();
        bindAll();
        g_state.no = 1;
        g_key2[0x38 / 4] = (1u << 5);
        // Re-bind inKiraStar to also clear the key (simulate a re-read that
        // sees 0).
        map_viewer3_detail::mv3Seams.inKiraStar = [](int a, int b, int c) {
            logOp(OP_INKIRA, a, b, c);
            g_key2[0x38 / 4] = 0;
        };
        mapViewer3Step();
        CHECK(g_opsN == 20, "bit5 held-then-cleared: 19 + inKira(1)");
        CHECK(g_ops[2].a == 1 && g_ops[2].c == -1, "inKiraStar(1, no, -1)");
        CHECK(g_ops[3].kind == OP_CRPRINT, "no out pair (re-read key 0)");
    }

        // (f) bit 6 alone (bits 4/5 clear): straight to the OUT pair
        // (the 0x211a66 path, no inKiraStar).
        resetWorld();
        bindAll();
        g_state.no = 3;
        g_key2[0x38 / 4] = (1u << 6);
        mapViewer3Step();
        CHECK(g_opsN == 21, "bit6 only: 19 + out(0) + out(1)");
        CHECK(g_ops[2].kind == OP_OUTKIRA && g_ops[2].a == 0, "outKiraStar(0)");
        CHECK(g_ops[3].kind == OP_OUTKIRA && g_ops[3].a == 1, "outKiraStar(1)");
        checkStepTail(4, g_state.no);

    // ── Phase 8: negative controls ─────────────────────────────────────────
    {
        // (a) null inkey pointers: the key reads yield 0 (hardening).
        resetWorld();
        bindAll();
        g_state.inkeyP = nullptr;
        g_state.inkeyP2 = nullptr;
        mapViewer3Step();
        CHECK(g_opsN == 19, "null inkey: keyless step order");
        CHECK(g_state.runMove == 0.0f, "null inkey: runMove 0.0");

        // (b) unbound state: the step is a no-op.
        resetWorld();
        bindAll();
        map_viewer3_detail::mv3State = nullptr;
        mapViewer3Step();
        CHECK(g_opsN == 0, "unbound state: the step is a no-op");

        // (c) unbound seams: init fires 0 ops but the stamp still applies.
        resetWorld();
        // (no bindAll)
        const uint32_t bk = g_state.gameConditionBk;
        mapViewer3Init();
        CHECK(g_opsN == 0, "unbound seams: 0 init ops");
        CHECK(g_state.gameConditionBk == (bk | 1), "unbound: stamp still set");
        mapViewer3Step();
        CHECK(g_opsN == 0, "unbound seams: the step is a no-op");
    }

    if (failures == 0) std::printf("map_viewer3_test: all checks passed\n");
    return failures;
}
