// tests/map_anim_mod_all_test.cpp — the byte-exact contract for the
// MapAnimModAll port (src/graphics/map_anim_mod_all.h, impl_MapAnimModAll —
// the port of MapAnimModAll @ 0x1ef094 in Ghidra program `dgf`). The 3
// direct seams + the indirect tail seam are bound to recording fixtures;
// the checks pin, in the original's order:
//   * GetStageMapAnimList is consulted first; a null head returns
//     immediately with NOTHING else running (the negative control),
//   * the -1-terminated walk (signed model_id guard, 0x10-byte advance)
//     and the inlined per-record advance — the exact store sequence:
//     frame_index+1 written back BEFORE the limit read; the advance stores
//     sequence_index = seq+1 then frame_index = 0 (the stmdb order); the
//     wrap sentinel ([seq_table + seq*8 + 12], SIGNED) resets
//     sequence_index = 0 with the separate strlt,
//   * MotAnimAll after the walk, then GetStageAnimFunc, and the indirect
//     tail call ONLY when GetStageAnimFunc is non-null.

#include "../src/graphics/map_anim_mod_all.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace dgf;
static int g_fails = 0;
static int g_checks = 0;

static int Check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) {
        ++g_fails;
        std::printf("FAIL: %s\n", what);
    }
    return ok;
}

// ── The recording fixtures ─────────────────────────────────────────────────
struct Recorder {
    std::vector<std::string> events;
};
static Recorder g_r;

// The list + sequence fixtures.
static MAP_OKI_ANIM_TAG g_tags[8];
static MapOkiAnimSequence g_seq[8];
static int g_tailFnNonZero = 1;  // 1 → GetStageAnimFunc returns non-null
static int g_listNull = 0;       // 1 → GetStageMapAnimList returns null

static void ev(const char* name) { g_r.events.push_back(name); }

static MAP_OKI_ANIM_TAG* fx_getList() {
    ev("GetStageMapAnimList");
    return g_listNull ? nullptr : g_tags;
}
static void fx_motAnimAll() { ev("MotAnimAll"); }
static void* fx_getAnimFunc() {
    ev("GetStageAnimFunc");
    return g_tailFnNonZero ? reinterpret_cast<void*>(0xdeadbeef) : nullptr;
}
static void fx_tail() { ev("tail"); }

static void reset() {
    g_r = Recorder();
    g_tailFnNonZero = 1;
    g_listNull = 0;
    std::memset(g_tags, 0, sizeof(g_tags));
    std::memset(g_seq, 0, sizeof(g_seq));
    namespace ma = mapanimmodall_detail;
    ma::s_getStageMapAnimList = fx_getList;
    ma::s_motAnimAll = fx_motAnimAll;
    ma::s_getStageAnimFunc = fx_getAnimFunc;
    ma::s_stageAnimTail = fx_tail;
}

static void setTag(int i, int32_t model, MapOkiAnimSequence* table, int32_t si,
                   int32_t fi) {
    g_tags[i].modelId = model;
    g_tags[i].sequenceTable = table;
    g_tags[i].sequenceIndex = si;
    g_tags[i].frameIndex = fi;
}

// (1) NEGATIVE CONTROL: a null GetStageMapAnimList result → NOTHING else
// runs: no walk, no MotAnimAll, no GetStageAnimFunc, no tail call.
static void test_nullList() {
    reset();
    g_listNull = 1;
    impl_MapAnimModAll();
    Check(g_r.events.size() == 1 && g_r.events[0] == "GetStageMapAnimList",
          "nullList: GetStageMapAnimList first and only");
    Check(g_r.events.end() == std::find(g_r.events.begin(), g_r.events.end(),
                                        "MotAnimAll"),
          "nullList: no MotAnimAll");
    Check(g_r.events.end() == std::find(g_r.events.begin(), g_r.events.end(),
                                        "GetStageAnimFunc"),
          "nullList: no GetStageAnimFunc");
    Check(g_r.events.end() == std::find(g_r.events.begin(), g_r.events.end(),
                                        "tail"),
          "nullList: no tail call");
}

// (2) The terminator-only list (model_id[0] < 0): no record processed, but
// the tail section still runs (MotAnimAll, GetStageAnimFunc, tail).
static void test_terminatorOnly() {
    reset();
    setTag(0, -1, nullptr, 0, 0);
    impl_MapAnimModAll();
    Check(g_r.events.size() == 4 && g_r.events[0] == "GetStageMapAnimList" &&
              g_r.events[1] == "MotAnimAll" &&
              g_r.events[2] == "GetStageAnimFunc" && g_r.events[3] == "tail",
          "termOnly: exact event order (Get, MotAnimAll, GetStageAnimFunc, tail)");
    Check(g_tags[0].modelId == -1 && g_tags[0].sequenceIndex == 0 &&
              g_tags[0].frameIndex == 0,
          "termOnly: the terminator record is untouched");
}

// (3) One record, no advance: frame_index + 1 <= limit → only the
// frame_index write-back happens.
static void test_simpleAdvance() {
    reset();
    g_seq[0] = {9, 5};  // seq 0: authored payload 9, frame limit 5
    g_seq[1] = {7, 9};  // seq 1 (the sentinel slot): positive
    setTag(0, 3, g_seq, 0, 2);
    setTag(1, -1, nullptr, 0, 0);
    impl_MapAnimModAll();
    Check(g_tags[0].frameIndex == 3, "simple: frame_index == 2+1");
    Check(g_tags[0].sequenceIndex == 0, "simple: sequence_index unchanged (no advance)");
    Check(g_tags[1].frameIndex == 0, "simple: terminator untouched");
    Check(g_r.events.size() == 4, "simple: tail section ran");
}

// (4) One record with an advance (frame_index + 1 > limit, SIGNED strict)
// and a POSITIVE sentinel: sequence_index = seq+1, frame_index = 0, no wrap
// reset.
static void test_advanceNoWrap() {
    reset();
    g_seq[0] = {9, 5};
    g_seq[1] = {7, 9};  // the sentinel (+0xc of seq record 0) is positive
    setTag(0, 3, g_seq, 0, 5);
    setTag(1, -1, nullptr, 0, 0);
    impl_MapAnimModAll();
    Check(g_tags[0].frameIndex == 0, "advNoWrap: frame_index reset to 0");
    Check(g_tags[0].sequenceIndex == 1, "advNoWrap: sequence_index == 0+1");
}

// (5) The same advance with a NEGATIVE sentinel → the wrap reset (the
// separate strlt): sequence_index back to 0.
static void test_advanceWithWrap() {
    reset();
    g_seq[0] = {9, 5};
    g_seq[1] = {7, -3};  // the sentinel is negative
    setTag(0, 3, g_seq, 0, 5);
    setTag(1, -1, nullptr, 0, 0);
    impl_MapAnimModAll();
    Check(g_tags[0].frameIndex == 0, "wrap: frame_index reset to 0");
    Check(g_tags[0].sequenceIndex == 0, "wrap: sequence_index reset to 0 (sentinel < 0)");
}

// (6) A record with sequence_table == 0: untouched (the cbz skip).
static void test_nullSeqTable() {
    reset();
    setTag(0, 3, nullptr, 2, 5);
    setTag(1, -1, nullptr, 0, 0);
    impl_MapAnimModAll();
    Check(g_tags[0].sequenceTable == nullptr && g_tags[0].sequenceIndex == 2 &&
              g_tags[0].frameIndex == 5,
          "nullSeq: record untouched (sequence_table == 0)");
}

// (7) A record with a negative frame_index: untouched (the blt skip, SIGNED).
static void test_negativeFrame() {
    reset();
    g_seq[0] = {9, 5};
    g_seq[1] = {7, 9};
    setTag(0, 3, g_seq, 0, -1);
    setTag(1, -1, nullptr, 0, 0);
    impl_MapAnimModAll();
    Check(g_tags[0].frameIndex == -1 && g_tags[0].sequenceIndex == 0,
          "negFrame: record untouched (frame_index < 0)");
}

// (8) The multi-record walk: both records advance their own frame, the
// loop stops at the terminator.
static void test_multiRecord() {
    reset();
    g_seq[0] = {9, 2};
    g_seq[1] = {7, 2};
    setTag(0, 1, g_seq, 0, 0);
    setTag(1, 2, g_seq, 1, 0);
    setTag(2, -1, nullptr, 0, 0);
    impl_MapAnimModAll();
    Check(g_tags[0].frameIndex == 1, "multi: record 0 frame_index == 0+1");
    Check(g_tags[0].sequenceIndex == 0, "multi: record 0 sequence unchanged");
    Check(g_tags[1].frameIndex == 1, "multi: record 1 frame_index == 0+1");
    Check(g_tags[1].sequenceIndex == 1, "multi: record 1 sequence unchanged");
    Check(g_tags[2].frameIndex == 0 && g_tags[2].modelId == -1,
          "multi: terminator untouched");
}

// (9) NEGATIVE CONTROL: a null GetStageAnimFunc → no tail call.
static void test_nullAnimFunc() {
    reset();
    g_tailFnNonZero = 0;
    setTag(0, -1, nullptr, 0, 0);
    impl_MapAnimModAll();
    Check(g_r.events.size() == 3 && g_r.events[0] == "GetStageMapAnimList" &&
              g_r.events[1] == "MotAnimAll" &&
              g_r.events[2] == "GetStageAnimFunc",
          "nullFunc: no tail call when GetStageAnimFunc is null");
}

int main() {
    test_nullList();
    test_terminatorOnly();
    test_simpleAdvance();
    test_advanceNoWrap();
    test_advanceWithWrap();
    test_nullSeqTable();
    test_negativeFrame();
    test_multiRecord();
    test_nullAnimFunc();
    std::printf("%d checks, %d failed\n", g_checks, g_fails);
    return g_fails == 0 ? 0 : 1;
}
