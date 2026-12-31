// tests/init_train_mdl_table_test.cpp — Locks the initTrainMdlTable
// (0x1b5a21) port against the disassembly (120 instructions, entry
// 0x1b5a20, body to 0x1b5b5a).
//
// The port under test (src/graphics/init_train_mdl_table.h):
//   Phase 1 — walk the 26-word link-table pointer list (words [1..25]); for
//             each table: pass 1 (assetIndex = -1, count n), pass 2 (n
//             minimum-scan rounds: ordinal = rank, assetIndex = the
//             record's authored index; the best index CARRIES across
//             rounds, min is reinitialised to 99 each round), then
//             shellSort(table, n, 0x10, cmp) with the bundled comparator
//             (___sort: 1 iff recA[+0x8] > recB[+0x8], signed).
//   Phase 2 — for trainId 1..0x5c: find the 99-word trainform row (a miss
//             lands on the end sentinel); row[2] == 0 -> row[0x62] = 0;
//             else count cnt (row[3]..first zero, inclusive), then for the
//             cnt entries row[2..1+cnt]: wrap e (e > 0x205 -> e -= 0x206,
//             signed), find the trainmdl record with rec[+0x00] == e (a
//             miss reads the length at end + 0x20, out of bounds), and
//             total += 2*len (two plain vadd.f32, no FMA); row[0x62] gets
//             the running total's bits after every entry.
//   Phase 3 — for every trainmdl record: rec[+0xb0] = attrTbl[rec[+0x1c]].
//
// The shellSort SEAM is bound to a faithful reference (below) transcribed
// from the shellSort @ 0x1b1af4 disassembly (69 instructions): gap =
// (n + (n >> 31)) >> 1, halving loop; for i in 0..n-gap-1 a leftward
// gap-bubble that swaps (via a temp buffer) while cmp(A[i-k*gap],
// A[i-(k-1)*gap]) == 1 and i-k*gap >= 0. The comparator is strict, so the
// reference is stable, exactly like the original.

#include "graphics/init_train_mdl_table.h"

#include <cstdint>
#include <cstdio>
#include <cstring>

using namespace dgf;
using namespace dgf::inittrainmdltab_detail;

static int failures = 0;

static void CHECK(bool ok, const char* msg) {
    if (!ok) {
        std::printf("FAIL: %s\n", msg);
        ++failures;
    }
}

namespace {

// ── link-table fixtures (phase 1) ───────────────────────────────────────────
struct RecT {
    int32_t typeTag;  // +0x00
    int32_t flags;    // +0x04
    int32_t ordinal;  // +0x08 (written by the port)
    int32_t asset;    // +0x0c (written by the port)
};

RecT g_t1[6];  // 5 records {3,1,2,5,4} + terminator (-1)
RecT g_t2[4];  // 3 records {2,7,2} + terminator (-1)
RecT g_t4[1];  // 1 record {-1} — the first.typeTag < 0 (empty) path
RecT g_t5[2];  // 1 record {0} + terminator (-1)

uintptr_t g_linkList[27];  // words [0..26]; the port walks [1..25]

void linkFixtures() {
    const int32_t t1tags[5] = {3, 1, 2, 5, 4};
    for (int i = 0; i < 5; ++i) {
        g_t1[i].typeTag = t1tags[i];
        g_t1[i].flags = 0x1111 + i;
        g_t1[i].ordinal = 0;
        g_t1[i].asset = 0xCCCC;  // sentinel: proves pass 1 + 2 wrote it
    }
    g_t1[5].typeTag = -1;  // the terminator record (pass 1 stops on it)
    const int32_t t2tags[3] = {2, 7, 2};
    for (int i = 0; i < 3; ++i) {
        g_t2[i].typeTag = t2tags[i];
        g_t2[i].flags = 0x2222 + i;
        g_t2[i].ordinal = 0;
        g_t2[i].asset = 0xCCCC;
    }
    g_t2[3].typeTag = -1;
    g_t4[0] = RecT{-1, 0x4444, 0xEEEE, 0xDDDD};  // must stay untouched
    g_t5[0] = RecT{0, 0x5555, 0, 0xCCCC};
    g_t5[1].typeTag = -1;

    std::memset(g_linkList, 0, sizeof(g_linkList));
    g_linkList[0] = 0x1b530d;  // the moveF[7] word — never read by the walk
    g_linkList[1] = reinterpret_cast<uintptr_t>(g_t1);
    g_linkList[2] = reinterpret_cast<uintptr_t>(g_t2);
    g_linkList[3] = 0;         // null entry (skipped)
    g_linkList[4] = reinterpret_cast<uintptr_t>(g_t4);
    g_linkList[5] = reinterpret_cast<uintptr_t>(g_t5);
    g_linkList[26] = 0x587f5c;  // the terminator word (walk end)
}

// ── shellSort reference (0x1b1af4, 69 instructions) + call recorder ────────
int g_sortCalls = 0;
int g_sortN[8] = {0, 0, 0, 0, 0, 0, 0, 0};
unsigned g_sortStride[8] = {0, 0, 0, 0, 0, 0, 0, 0};

void fxShellSort(void* base, int n, unsigned stride,
                 int (*cmp)(unsigned*, unsigned*)) {
    if (g_sortCalls < 8) {
        g_sortN[g_sortCalls] = n;
        g_sortStride[g_sortCalls] = stride;
    }
    ++g_sortCalls;
    // 0x1b1b16/1a: gap = (n + (n >> 31)) >> 1
    int gap = (n + (n >> 31)) >> 1;
    while (gap > 0) {
        if (n > gap) {
            // 0x1b1b3a: i_end = n - gap (rsb r3, r11, r2 = r2 - r11)
            for (int i = 0; i != n - gap; ++i) {
                char* p = static_cast<char*>(base) +
                          static_cast<long>(i) * static_cast<long>(stride);
                int pos = i;  // the in-register i (r7)
                for (;;) {
                    unsigned* a = reinterpret_cast<unsigned*>(p);
                    unsigned* b = reinterpret_cast<unsigned*>(
                        p + static_cast<long>(gap) * static_cast<long>(stride));
                    if (cmp(a, b) != 1) break;  // 0x1b1b70/74/7c
                    unsigned char tmp[256];      // the alloc'd temp buffer
                    std::memcpy(tmp, a, stride);  // 0x1b1b4a/4c
                    std::memcpy(a, b, stride);    // 0x1b1b50..58
                    std::memcpy(b, tmp, stride);  // 0x1b1b5c..62
                    pos -= gap;                   // 0x1b1b66
                    if (pos < 0) break;           // 0x1b1b6a: bmi
                    p = static_cast<char*>(base) +
                        static_cast<long>(pos) * static_cast<long>(stride);
                }
            }
        }
        gap >>= 1;  // 0x1b1b92/96
    }
}

// ── trainmdl + trainform fixtures (phases 2 + 3) — ONE adjacent buffer ─────
// The original layout (verified): 0x568618 + 93*0x18c == 0x5715f4 — the
// trainform ends EXACTLY where trainmdl begins (the decompiler names the
// form-end sentinel `&trainmdl`). A row-search miss walks to that end, so
// the fixture must mirror the adjacency or the walk runs out of bounds
// (exactly what the original guarantees by the arrays being adjacent).
constexpr int kFormRows = 93;
constexpr int kFormWords = 99;
constexpr int kMdlRecs = 514;
constexpr int kMdlWords = 0x2d;  // 0xb4 / 4 words per record
int32_t g_formMdl[kFormRows * kFormWords + kMdlRecs * kMdlWords + 32];
int32_t* g_form = g_formMdl;
const int32_t* g_formEnd = g_formMdl + kFormRows * kFormWords;  // == g_mdl
int32_t* g_mdl = g_formMdl + kFormRows * kFormWords;
const int32_t* g_mdlEnd = g_mdl + kMdlRecs * kMdlWords;

uint32_t fbits(float f) {
    uint32_t u;
    std::memcpy(&u, &f, 4);
    return u;
}
void mdlLenSet(int id, float v) {
    // rec id-1's length float is the word at byte offset 0x20 = word 8
    reinterpret_cast<uint32_t*>(g_mdl + (id - 1) * kMdlWords)[8] = fbits(v);
}

void mdlFixtures() {
    std::memset(g_mdl, 0,
                (kMdlRecs * kMdlWords + 32) * sizeof(int32_t));
    for (int i = 0; i < kMdlRecs; ++i) {
        int32_t* r = g_mdl + i * kMdlWords;
        r[0] = i + 1;          // the mdl id (rec[+0x00]); ids 1..514
        r[8] = fbits(0.125f);  // default length (word 8 = +0x20)
        r[7] = i % 8;          // the attr index (rec[+0x1c])
        r[44] = 0x5A5A5A5A;    // the attr pointer slot (rec[+0xb0]) sentinel
    }
    mdlLenSet(256, 0.25f);
    mdlLenSet(257, 0.5f);
    mdlLenSet(258, 0.75f);
    mdlLenSet(259, 1.25f);
    mdlLenSet(270, 1.0f);
    mdlLenSet(271, 2.0f);
    mdlLenSet(272, 4.0f);
    mdlLenSet(300, 3.25f);
    mdlLenSet(301, 1.5f);
    mdlLenSet(82, 0.5f);
    // The guard word the original READS on a missing mdl id: the length at
    // end + 0x20 (word 8 past the end).
    g_mdl[kMdlRecs * kMdlWords + 8] = fbits(2.5f);
    // Sentinel for the row-miss write: trainId 60 is absent, so the search
    // lands on formEnd (== g_mdl) and the row[2] == 0 path writes
    // formEnd[0x62] (== g_mdl[0x62], record 2's length word — an id never
    // read by any fixture row). Pre-set it so the write is observable.
    g_mdl[0x62] = 0x7777;
}

void formFixtures() {
    std::memset(g_form, 0, kFormRows * kFormWords * sizeof(int32_t));
    // (g_formEnd is the head of the g_mdl region — zeroed by mdlFixtures)
    int32_t* row0 = g_form;
    row0[0] = 0x7FFFFFFF;  // the spare row (never searched for)
    for (int i = 1; i < kFormRows; ++i) {
        int32_t* row = g_form + i * kFormWords;
        row[0] = (i == 60) ? 9999 : i;  // id 60 is ABSENT (miss path)
        row[2] = 0;  // the 0-list (the row[2] == 0 path)
    }
    int32_t* r2 = g_form + 2 * kFormWords;
    r2[2] = 300; r2[3] = 301; r2[4] = 0;
    int32_t* r3 = g_form + 3 * kFormWords;
    r3[2] = 270; r3[3] = 271; r3[4] = 272; r3[5] = 0;
    int32_t* r4 = g_form + 4 * kFormWords;
    r4[2] = 518; r4[3] = 0;  // 518 > 0x205 -> wraps to 0 -> missing id
    int32_t* r5 = g_form + 5 * kFormWords;
    r5[2] = 256; r5[3] = 257; r5[4] = 258; r5[5] = 259; r5[6] = 0;
}

// ── attribute pointer table (phase 3; 0x425048) ─────────────────────────────
uint32_t g_attrTbl[8];

void attrFixtures() {
    for (int i = 0; i < 8; ++i)
        g_attrTbl[i] = 0x0A000000u + 0x100u * static_cast<unsigned>(i);
}

void unbindAll() {
    bindShellSort(nullptr);
    bindMdlRecTblList(nullptr);
    bindTrainMdlBase(nullptr);
    bindTrainMdlEnd(nullptr);
    bindTrainFormBase(nullptr);
    bindTrainFormEnd(nullptr);
    bindTrainMdlAttr(nullptr);
}
void resetSortCalls() {
    g_sortCalls = 0;
    std::memset(g_sortN, 0, sizeof(g_sortN));
    std::memset(g_sortStride, 0, sizeof(g_sortStride));
}

}  // namespace

int main() {
    // ══ Scenario 1 — all three phases, every seam bound ════════════════════
    unbindAll();
    resetSortCalls();
    linkFixtures();
    mdlFixtures();
    formFixtures();
    attrFixtures();
    bindShellSort(fxShellSort);
    bindMdlRecTblList(g_linkList);
    bindTrainMdlBase(g_mdl);
    bindTrainMdlEnd(g_mdl + kMdlRecs * kMdlWords);
    bindTrainFormBase(g_form);
    bindTrainFormEnd(g_formEnd);
    bindTrainMdlAttr(g_attrTbl);

    impl_initTrainMdlTable();

    // ── Phase 1: the four sort calls, in walk order, with exact n ─────────
    CHECK(g_sortCalls == 4, "P1: 4 shellSort calls (T1,T2,T4-empty,T5)");
    CHECK(g_sortN[0] == 5 && g_sortStride[0] == 0x10, "P1: sort(T1, 5, 0x10)");
    CHECK(g_sortN[1] == 3 && g_sortStride[1] == 0x10, "P1: sort(T2, 3, 0x10)");
    CHECK(g_sortN[2] == 0 && g_sortStride[2] == 0x10,
          "P1: sort(T4, 0, 0x10) (empty path)");
    CHECK(g_sortN[3] == 1 && g_sortStride[3] == 0x10, "P1: sort(T5, 1, 0x10)");

    // T1 — typeTags {3,1,2,5,4}; ranks 1->2->3->4->5 map to records
    // idx 1,2,0,4,3: ordinal = rank, asset = the authored index.
    {
        const RecT expect[5] = {
            {1, 0x1111 + 1, 0, 1},
            {2, 0x1111 + 2, 1, 2},
            {3, 0x1111 + 0, 2, 0},
            {4, 0x1111 + 4, 3, 4},
            {5, 0x1111 + 3, 4, 3},
        };
        for (int i = 0; i < 5; ++i) {
            CHECK(g_t1[i].typeTag == expect[i].typeTag, "P1: T1 sorted tag");
            CHECK(g_t1[i].flags == expect[i].flags, "P1: T1 flags untouched");
            CHECK(g_t1[i].ordinal == expect[i].ordinal, "P1: T1 ordinal");
            CHECK(g_t1[i].asset == expect[i].asset, "P1: T1 assetIndex");
        }
    }
    // T2 — {2,7,2}: the FIRST 2 wins the tie (strict < scan), ranks
    // 0,1,2 -> records 0,2,1.
    {
        const RecT expect[3] = {
            {2, 0x2222 + 0, 0, 0},
            {2, 0x2222 + 2, 1, 2},
            {7, 0x2222 + 1, 2, 1},
        };
        for (int i = 0; i < 3; ++i) {
            CHECK(g_t2[i].typeTag == expect[i].typeTag, "P1: T2 sorted tag");
            CHECK(g_t2[i].flags == expect[i].flags, "P1: T2 flags untouched");
            CHECK(g_t2[i].ordinal == expect[i].ordinal, "P1: T2 ordinal");
            CHECK(g_t2[i].asset == expect[i].asset, "P1: T2 assetIndex");
        }
    }
    // T4 — the empty path: no writes at all (ordinal/asset sentinels kept).
    CHECK(g_t4[0].typeTag == -1, "P1: T4 tag untouched");
    CHECK(g_t4[0].ordinal == 0xEEEE, "P1: T4 ordinal untouched");
    CHECK(g_t4[0].asset == 0xDDDD, "P1: T4 asset untouched");
    // T5 — the single-record table: ordinal 0, asset 0.
    CHECK(g_t5[0].ordinal == 0, "P1: T5 ordinal");
    CHECK(g_t5[0].asset == 0, "P1: T5 asset");

    // ── Phase 2: the row[0x62] totals (bit-exact float) ────────────────────
    // Row 1: row[2] == 0 -> 0.
    CHECK(g_form[1 * kFormWords + 0x62] == 0, "P2: row1 zero-list -> 0");
    // Row 2: 300(3.25f) + 301(1.5f) -> 2*3.25 + 2*1.5 = 9.5f.
    CHECK(g_form[2 * kFormWords + 0x62] == 0x41180000,
          "P2: row2 total = 9.5f (0x41180000)");
    // Row 3: 270(1.0) + 271(2.0) + 272(4.0) -> 14.0f.
    CHECK(g_form[3 * kFormWords + 0x62] == 0x41600000,
          "P2: row3 total = 14.0f (0x41600000)");
    // Row 4: e = 518 wraps (518 > 0x205) to 0 -> no mdl record id 0 -> the
    // out-of-bounds length read at end + 0x20 (guard 2.5f) -> total 5.0f.
    CHECK(g_form[4 * kFormWords + 0x62] == 0x40A00000,
          "P2: row4 wrap->miss total = 5.0f (0x40A00000)");
    // Row 5: 256(0.25) + 257(0.5) + 258(0.75) + 259(1.25) -> 5.5f. The
    // zero terminator (row[6]) is NOT summed.
    CHECK(g_form[5 * kFormWords + 0x62] == 0x40B00000,
          "P2: row5 total = 5.5f (0x40B00000)");
    // All the plain rows (6..0x5c, id 60's row is the decoy 9999): 0.
    {
        bool allZero = true;
        for (int i = 6; i <= 0x5c; ++i)
            if (g_form[i * kFormWords + 0x62] != 0) allZero = false;
        CHECK(allZero, "P2: rows 6..0x5c totals = 0");
    }
    // Id 60 is ABSENT: the search lands on the trainform END sentinel and
    // the (row[2] == 0) path writes there.
    CHECK(g_formEnd[0x62] == 0, "P2: missing id 60 -> end-sentinel write");
    CHECK(g_formEnd[0] == 1,
          "P2: end-sentinel row[0] never read (record 0 id intact)");
    // The guard word was READ (row 4 miss), not written.
    CHECK(g_mdl[kMdlRecs * kMdlWords + 8] == 0x40200000,
          "P2: guard length word untouched");

    // ── Phase 3: every record's +0xb0 attr pointer = attrTbl[rec[+0x1c]] ───
    {
        bool allFilled = true;
        for (int i = 0; i < kMdlRecs; ++i)
            if (static_cast<uint32_t>(g_mdl[i * kMdlWords + 44]) !=
                g_attrTbl[i % 8])
                allFilled = false;
        CHECK(allFilled, "P3: all 514 records' +0xb0 = attrTbl[i%8]");
    }
    CHECK(static_cast<uint32_t>(g_mdl[0 * kMdlWords + 44]) == 0x0A000000,
          "P3: rec0 attr pointer");
    CHECK(static_cast<uint32_t>(g_mdl[7 * kMdlWords + 44]) == 0x0A000700,
          "P3: rec7 attr pointer");
    CHECK(static_cast<uint32_t>(g_mdl[513 * kMdlWords + 44]) == 0x0A000100,
          "P3: rec513 attr pointer");

    // ══ Scenario 2 — phase 1 seams unbound: no table writes, 2+3 still run ═
    unbindAll();
    resetSortCalls();
    linkFixtures();
    mdlFixtures();
    formFixtures();
    attrFixtures();
    bindTrainMdlBase(g_mdl);
    bindTrainMdlEnd(g_mdl + kMdlRecs * kMdlWords);
    bindTrainFormBase(g_form);
    bindTrainFormEnd(g_formEnd);
    bindTrainMdlAttr(g_attrTbl);
    // NOTE: no shellSort, no link list — phase 1 must be skipped entirely.

    impl_initTrainMdlTable();

    CHECK(g_sortCalls == 0, "S2: no shellSort calls");
    CHECK(g_t1[0].asset == 0xCCCC, "S2: T1 asset untouched");
    CHECK(g_t1[0].ordinal == 0, "S2: T1 ordinal untouched");
    CHECK(g_t4[0].ordinal == 0xEEEE, "S2: T4 untouched");
    CHECK(g_form[2 * kFormWords + 0x62] == 0x41180000,
          "S2: phase 2 still ran");
    CHECK(static_cast<uint32_t>(g_mdl[0 * kMdlWords + 44]) == 0x0A000000,
          "S2: phase 3 still ran");

    // ══ Scenario 3 — everything unbound: no side effects at all ════════════
    unbindAll();
    resetSortCalls();
    linkFixtures();
    mdlFixtures();
    formFixtures();
    attrFixtures();

    impl_initTrainMdlTable();

    CHECK(g_sortCalls == 0, "S3: no shellSort calls");
    CHECK(g_t1[0].asset == 0xCCCC, "S3: no table writes");
    CHECK(g_mdl[0 * kMdlWords + 44] == 0x5A5A5A5A, "S3: no attr writes");
    CHECK(g_formEnd[0x62] == 0x7777, "S3: end sentinel untouched");

    if (failures) {
        std::printf("init_train_mdl_table_test: %d FAIL\n", failures);
    } else {
        std::printf("init_train_mdl_table_test: all PASS\n");
    }
    return failures ? 1 : 0;
}
