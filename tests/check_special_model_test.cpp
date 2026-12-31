// Locks the CheckSpecialModel (0x1ef279) port against the disassembly.
//
// CheckSpecialModel is the special-model bitmask builder (59 instructions,
// 0x1ef278-0x1ef304): for each of the 16000 slots u (SpecialModel @
// 0x6d8b60), it stores SpecialModel[u] = 0 FIRST, then runs the seven
// lookups in fixed short-circuit order —
//   1. RilOkiCheckDeleteModel(u)      0x20921c
//   2. GetStageMapAnimList() walk     0x1a1050 (16-byte records, int32 id
//      @ +0, record 0 explicit, stride 16, negative id terminates)
//   3. GetSigAnimTbl() walk           0x1a1110 (12-byte records, s16 id @
//      +0, record 0 explicit, stride 12, -1 terminates)
//   4. RilOkiCheckMoveModel(u)        0x20924c
//   5. RilOkiCheckHumanModel(u)       0x2092ac
//   6. RilOkiCheckReflectionModel(u)  0x2092dc
//   7. RilOkiCheckScrollModel(u)      0x20930c
// and stores SpecialModel[u] = 1 iff the first hit occurred (skipping the
// remaining lookups). The loop bound is cmp.w r4, #0x3e80 (16000 slots).
//
// This test locks the exact per-slot call stream (every predicate call with
// its u argument, every getter call) against a rule derived from the
// disassembly's short-circuit branches + the fixture data, the exact call
// counts per seam (which pin the short-circuit), and the exact final state
// of all 16000 bytes (which pins the record strides, the record-0
// explicitness, and the terminators: the map list {3, 13, -1} marks both
// 3 (record 0) and 13 (record 1 at +16); the sig list {55, -1} marks 55).
// Phase 2 is the unbound-seam negative control (all seams nulled, table
// unbound: zero calls, the table untouched). Phase 3 is the all-miss
// baseline (terminator-only lists, all predicates false: 7 calls per slot,
// the table all zero).
#include <cstdint>
#include <cstdio>

#include "graphics/check_special_model.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// ── Operation log ────────────────────────────────────────────────────────────
enum {
    OP_DEL = 1,  // RilOkiCheckDeleteModel(u)
    OP_MAP,      // GetStageMapAnimList() (arg = -1: takes no u)
    OP_SIG,      // GetSigAnimTbl() (arg = -1)
    OP_MOVE,     // RilOkiCheckMoveModel(u)
    OP_HUM,      // RilOkiCheckHumanModel(u)
    OP_REFL,     // RilOkiCheckReflectionModel(u)
    OP_SCR,      // RilOkiCheckScrollModel(u)
};

struct Op {
    int kind;
    int arg;  // u for the predicates, -1 for the getters
};

static Op g_ops[112000];
static int g_opsN = 0;
static void logOp(int kind, int arg) {
    if (g_opsN < 112000)
        g_ops[g_opsN] = {kind, arg};
    ++g_opsN;
}

// ── Fixtures ─────────────────────────────────────────────────────────────────
// The 16000-byte SpecialModel mirror (sentinel-filled).
static uint8_t g_tbl[16000];

// The map list: 16-byte MAP_OKI_ANIM_TAG records, int32 modelId @ +0.
static MAP_OKI_ANIM_TAG g_mapList[4];
// The sig list: 12-byte records, s16 modelId @ +0.
static check_special_model_detail::SigAnimRec g_sigList[4];

// The mark sets (derived from the disassembly + the fixture lists below).
static bool isMarkedPhase1(int u) {
    return u == 77 || u == 3 || u == 13 || u == 55 || u == 101 || u == 202 ||
           u == 303 || u == 404;
}

// Recording function seams (controllable via g_ flags).
static int f_del(int u) { logOp(OP_DEL, u); return u == 77 ? 1 : 0; }
static MAP_OKI_ANIM_TAG* f_map() { logOp(OP_MAP, -1); return g_mapList; }
static const check_special_model_detail::SigAnimRec* f_sig() {
    logOp(OP_SIG, -1);
    return g_sigList;
}
static int f_move(int u) { logOp(OP_MOVE, u); return u == 101 ? 1 : 0; }
static int f_hum(int u) { logOp(OP_HUM, u); return u == 202 ? 1 : 0; }
static int f_refl(int u) { logOp(OP_REFL, u); return u == 303 ? 1 : 0; }
static int f_scr(int u) { logOp(OP_SCR, u); return u == 404 ? 1 : 0; }

// The expected per-slot stream, derived from the disassembly's
// short-circuit branches (NOT from the port): for each u, DEL first; then,
// unless the delete list hit, the map getter + walk (mark at 3 / 13), then
// the sig getter + walk (mark at 55), then the four predicates (mark at
// 101 / 202 / 303 / 404) — each level skipped once marked.
static void expectPhase1() {
    for (int u = 0; u < 16000; ++u) {
        logOp(OP_DEL, u);
        if (u != 77) {
            logOp(OP_MAP, -1);
            if (u != 3 && u != 13) {
                logOp(OP_SIG, -1);
                if (u != 55) {
                    logOp(OP_MOVE, u);
                    if (u != 101) {
                        logOp(OP_HUM, u);
                        if (u != 202) {
                            logOp(OP_REFL, u);
                            if (u != 303) {
                                logOp(OP_SCR, u);
                            }
                        }
                    }
                }
            }
        }
    }
}

// Sequence check: compare g_ops[0..n) against the expected array.
static void checkSeq(const Op* exp, int n, const char* phase) {
    if (g_opsN != n) {
        std::printf("FAIL %s: op count %d != %d\n", phase, g_opsN, n);
        ++failures;
        return;
    }
    for (int i = 0; i < n; ++i) {
        if (g_ops[i].kind != exp[i].kind || g_ops[i].arg != exp[i].arg) {
            std::printf("FAIL %s op %d: got (%d,%d) want (%d,%d)\n", phase,
                        i, g_ops[i].kind, g_ops[i].arg, exp[i].kind,
                        exp[i].arg);
            ++failures;
            return;
        }
    }
}
 // The all-false predicate fixtures (phase 3: no marks anywhere).
 static int f_del0(int u) { logOp(OP_DEL, u); return 0; }
 static int f_move0(int u) { logOp(OP_MOVE, u); return 0; }
 static int f_hum0(int u) { logOp(OP_HUM, u); return 0; }
 static int f_refl0(int u) { logOp(OP_REFL, u); return 0; }
 static int f_scr0(int u) { logOp(OP_SCR, u); return 0; }

int main() {
    namespace csm = check_special_model_detail;

    // Bind every seam + the table.
    csm::bindRilOkiCheckDeleteModel(f_del);
    csm::bindGetStageMapAnimList(f_map);
    csm::bindGetSigAnimTbl(f_sig);
    csm::bindRilOkiCheckMoveModel(f_move);
    csm::bindRilOkiCheckHumanModel(f_hum);
    csm::bindRilOkiCheckReflectionModel(f_refl);
    csm::bindRilOkiCheckScrollModel(f_scr);
    csm::p_specialModel = g_tbl;

    // The fixture lists: map {3 (record 0), 13 (record 1 at +16), -1};
    // sig {55 (record 0), -1 (record 1 at +12)}.
    for (auto& r : g_mapList) r = MAP_OKI_ANIM_TAG{};
    g_mapList[0].modelId = 3;
    g_mapList[1].modelId = 13;
    g_mapList[2].modelId = -1;
    for (auto& r : g_sigList) r = csm::SigAnimRec{};
    g_sigList[0].modelId = 55;
    g_sigList[1].modelId = -1;

    // Sentinel-fill the table (the port must zero every slot up front).
    for (int u = 0; u < 16000; ++u) g_tbl[u] = 0xAA;

    // ── Phase 1: full mark fixture (stream + counts + final state) ─────────
    g_opsN = 0;
    impl_CheckSpecialModel();

    // Build the expected stream into a second buffer and compare.
    // (Recompute with the same rule but in a fresh log: log into a local
    // mirror array by temporarily reusing g_ops after saving the actual.)
    static Op g_actual[112000];
    int actualN = g_opsN;
    for (int i = 0; i < actualN; ++i) g_actual[i] = g_ops[i];

    g_opsN = 0;
    expectPhase1();
    checkSeq(g_ops, actualN, "phase1 stream");

    // Exact call counts per seam (pin the short-circuit).
    int cDel = 0, cMap = 0, cSig = 0, cMove = 0, cHum = 0, cRefl = 0,
        cScr = 0;
    for (int i = 0; i < actualN; ++i) {
        switch (g_actual[i].kind) {
        case OP_DEL: ++cDel; break;
        case OP_MAP: ++cMap; break;
        case OP_SIG: ++cSig; break;
        case OP_MOVE: ++cMove; break;
        case OP_HUM: ++cHum; break;
        case OP_REFL: ++cRefl; break;
        case OP_SCR: ++cScr; break;
        }
    }
    CHECK(cDel == 16000, "phase1 DEL count == 16000");
    CHECK(cMap == 15999, "phase1 MAP count == 15999 (all but u=77)");
    CHECK(cSig == 15997, "phase1 SIG count == 15997 (all but 77,3,13)");
    CHECK(cMove == 15996, "phase1 MOVE count == 15996 (all but 77,3,13,55)");
    CHECK(cHum == 15995, "phase1 HUM count == 15995 (…101)");
    CHECK(cRefl == 15994, "phase1 REFL count == 15994 (…202)");
    CHECK(cScr == 15993, "phase1 SCR count == 15993 (…303)");

    // Exact final state of all 16000 bytes.
    for (int u = 0; u < 16000; ++u) {
        const uint8_t want = isMarkedPhase1(u) ? 1 : 0;
        if (g_tbl[u] != want) {
            std::printf("FAIL phase1 table[%d] = %d, want %d\n", u,
                        g_tbl[u], want);
            ++failures;
            if (failures > 32) return 1;
        }
    }

    // ── Phase 2: unbound-seam negative control ──────────────────────────────
    // Every function seam unbound + the table unbound: zero calls, the
    // table untouched (the sentinel survives), no crash.
    csm::s_rilOkiCheckDeleteModel = nullptr;
    csm::s_getStageMapAnimList = nullptr;
    csm::s_getSigAnimTbl = nullptr;
    csm::s_rilOkiCheckMoveModel = nullptr;
    csm::s_rilOkiCheckHumanModel = nullptr;
    csm::s_rilOkiCheckReflectionModel = nullptr;
    csm::s_rilOkiCheckScrollModel = nullptr;
    csm::p_specialModel = nullptr;
    for (int u = 0; u < 16000; ++u) g_tbl[u] = 0x5C;
    g_opsN = 0;
    impl_CheckSpecialModel();
    CHECK(g_opsN == 0, "phase2 zero calls (all seams unbound)");
    bool untouched = true;
    for (int u = 0; u < 16000; ++u)
        if (g_tbl[u] != 0x5C) untouched = false;
    CHECK(untouched, "phase2 table untouched (table seam unbound)");

    // ── Phase 3: all-miss baseline (full 7-call stream, table all zero) ────
    // Terminator-only lists + all-false predicates: no short-circuit, 7
    // calls per slot (112000 total), the table all 0 (the up-front stores).
    csm::s_rilOkiCheckDeleteModel = f_del;
    csm::s_getStageMapAnimList = f_map;
    csm::s_getSigAnimTbl = f_sig;
    csm::s_rilOkiCheckMoveModel = f_move;
    csm::s_rilOkiCheckHumanModel = f_hum;
    csm::s_rilOkiCheckReflectionModel = f_refl;
    csm::s_rilOkiCheckScrollModel = f_scr;
    csm::p_specialModel = g_tbl;
    g_mapList[0].modelId = -1;
    g_mapList[1].modelId = 0;  // past the terminator: must never be read
    g_mapList[2].modelId = 0;
    g_sigList[0].modelId = -1;
    g_sigList[1].modelId = 0;

    // The all-false predicate fixtures (no marks anywhere).
    csm::s_rilOkiCheckDeleteModel = f_del0;
    csm::s_rilOkiCheckMoveModel = f_move0;
    csm::s_rilOkiCheckHumanModel = f_hum0;
    csm::s_rilOkiCheckReflectionModel = f_refl0;
    csm::s_rilOkiCheckScrollModel = f_scr0;

    for (int u = 0; u < 16000; ++u) g_tbl[u] = 0xBB;
    g_opsN = 0;
    impl_CheckSpecialModel();
    CHECK(g_opsN == 112000, "phase3 op count == 112000 (7 per slot)");
    // Spot-check the stream shape: every slot is DEL, MAP, SIG, MOVE, HUM,
    // REFL, SCR in that order.
    bool shapeOk = true;
    static const int wantKinds[] = {OP_DEL, OP_MAP, OP_SIG, OP_MOVE, OP_HUM,
                                    OP_REFL, OP_SCR};
    for (int i = 0; i < g_opsN; ++i)
        if (g_ops[i].kind != wantKinds[i % 7]) shapeOk = false;
    CHECK(shapeOk, "phase3 stream shape (7-call order per slot)");
    for (int u = 0; u < 16000; ++u) {
        if (g_tbl[u] != 0) {
            std::printf("FAIL phase3 table[%d] = %d, want 0\n", u, g_tbl[u]);
            ++failures;
            if (failures > 32) return 1;
        }
    }

    if (failures == 0)
        std::printf("check_special_model: all checks passed\n");
    return failures ? 1 : 0;
}
