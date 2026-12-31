// Locks the Map_Free (0x1edc7d) port against the disassembly.
//
// Map_Free releases the ReadMapData / ReadAnimData slot pair selected by p
// (the CURRENT pair when p == 0, the NEXT pair when p != 0) and — only for
// p == 0 — tears down the rest of the map data. The original's disassembly
// (75 instructions, 0x1edc7c-0x1edd47) fixes:
//
//   p == 0 (the full teardown), in this exact operation order:
//     1. ReadAnimDataP = &ReadAnimData  (0x1edc9e)   [store]
//        ReadMapDataP  = &ReadMapData   (0x1edca0)   [store]
//     2. XfreeN(&ReadMapData)           (0x1edca6)   [CALL: arg = the handle]
//        XfreeN(ReadAnimDataP)          (0x1edcb0)   [CALL: arg = the handle]
//     3. the 10-field nulling, in assembly order   (0x1edcd6..0x1edcea) [stores]
//          ReadMapData(0x6d8b08) MapDataID(0x6d8b20) AnimDataID(0x6d8b24)
//          CurrentStage(0x6d8b28) RailModelDatHead(0x6f0598) TextureDatHead
//          (0x6f0570) RailModelDatTag(0x6f0594) TextureDatTag(0x6f056c)
//          MapAnimModDatTag(0x6f0510) MapAnimTexDatTag(0x6f050c)
//     4. if MapAar: MapAar->vtbl[2](MapAar) (0x1edcf2) [CALL: arg = MapAar];
//        MapAar = 0 (0x1edcf4) [store]
//     5. for i = count-1 .. 0: MapTexList[i]->vtbl[2](elem) (0x1edd12) [CALL]
//        (LAST → FIRST); MapTexList.end = start (0x1edd1a) [store]
//
//   p != 0 (release the NEXT slots only), in this exact operation order:
//     1. ReadMapDataP  = &ReadMapData_Next  (0x1edd30)  [store]  (Map first)
//        ReadAnimDataP = &ReadAnimData_Next (0x1edd32)  [store]
//     2. XfreeN(&ReadMapData_Next)          (0x1edd34)  [CALL]
//        XfreeN(ReadAnimDataP)              (0x1edd3a)  [CALL]
//     3. MapDataID = 0 (0x1edd40); AnimDataID = 0 (0x1edd42) [stores]
//        (the p != 0 branch touches NOTHING else)
//
// The two sub-calls (XfreeN, the vtable destroy) are the function SEAMS; the
// fixtures record each call's kind + argument so the CALL SEQUENCE + ARGS are
// locked. The global-data SEAMS are bound to fixture slots mirroring the
// 32-bit layout; their END STATE is locked (each store writes to a distinct
// global, so the end state pins every store). 32-bit globals: struct @0x6d8b00
// {+0x08 ReadMapData, +0x0c ReadAnimData, +0x10 ReadAnimData_Next,
// +0x14 ReadMapData_Next, +0x18 ReadAnimDataP, +0x1c ReadMapDataP, +0x20
// MapDataID, +0x24 AnimDataID, +0x28 CurrentStage, +0x2c MapAar, +0x30
// MapTexList.start, +0x34 MapTexList.end} plus the six 0x6f0xxx data fields.
//
// Both branches are driven (p == 0 and p != 0), each with a NEGATIVE CONTROL:
// a deliberately corrupted expectation (wrong call order / wrong arg / wrong
// kind) that the checker MUST reject — proving the test discriminates.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "graphics/map_free_2.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// ── Recording fixture for the two function seams (XfreeN, vtable destroy) ────
enum { CALL_XFREEN = 1, CALL_DTOR = 2 };
struct Call {
    int      kind;  // CALL_XFREEN / CALL_DTOR
    intptr_t arg;   // xfreen: the handle value freed (*slot before null);
                    // dtor: the object pointer (obj)
};
static Call g_calls[32];
static int  g_callsN = 0;

// The real XfreeN (0x1ad340) frees and nulls *slot when it was non-zero. The
// fixture records the freed value and replays the null side-effect.
static void f_xfreeN(void** slot) {
    void* val = (slot) ? *slot : nullptr;
    if (g_callsN < 32) g_calls[g_callsN] = {CALL_XFREEN, (intptr_t)val};
    ++g_callsN;
    if (slot && *slot) *slot = nullptr;
}
// The real vtable destroy does obj->vtbl[2](obj) (0x1edcee/cf0/cf2 and the
// MapTexList loop 0x1edd0e/10/12). The fixture records the object pointer.
static void f_vtableDestroy(void* obj) {
    if (g_callsN < 32) g_calls[g_callsN] = {CALL_DTOR, (intptr_t)obj};
    ++g_callsN;
}

// Verbose sequence check: true iff g_calls[0..g_callsN) equals exp[0..n);
// prints a diff on mismatch (for the real checks).
static bool checkCalls(const Call* exp, int n, const char* phase) {
    if (g_callsN != n) {
        std::printf("FAIL %s: call count %d != %d\n", phase, g_callsN, n);
        return false;
    }
    for (int i = 0; i < n; ++i)
        if (g_calls[i].kind != exp[i].kind || g_calls[i].arg != exp[i].arg) {
            std::printf("FAIL %s call %d: got (%d,%p) want (%d,%p)\n", phase,
                        i, g_calls[i].kind, (void*)g_calls[i].arg,
                        exp[i].kind, (void*)exp[i].arg);
            return false;
        }
    return true;
}
// Silent equivalent for the negative control (a mismatch is EXPECTED).
static bool callsMatchSilent(const Call* exp, int n) {
    if (g_callsN != n) return false;
    for (int i = 0; i < n; ++i)
        if (g_calls[i].kind != exp[i].kind || g_calls[i].arg != exp[i].arg)
            return false;
    return true;
}

// ── Fixtures (bound to the seams), mirroring the 32-bit layout ───────────────
static uint8_t g_mapBuf[8], g_animBuf[8];   // the data handles point here
static uint8_t g_mapAarObj[16];             // the MapAar object
static uint8_t g_texObj[3][16];             // the 3 MapTexList element objects
static void*   g_texArr[3];                 // the MapTexList element ptr array

static void*    g_readMapData      = nullptr;  // 0x6d8b08
static void*    g_readAnimData     = nullptr;  // 0x6d8b0c
static void*    g_readMapDataNext  = nullptr;  // 0x6d8b14
static void*    g_readAnimDataNext = nullptr;  // 0x6d8b10
static void*    g_readMapDataP     = nullptr;  // 0x6d8b1c (pointer slot)
static void*    g_readAnimDataP    = nullptr;  // 0x6d8b18 (pointer slot)
static uint32_t g_mapDataID        = 0;        // 0x6d8b20
static uint32_t g_animDataID       = 0;        // 0x6d8b24
static int32_t  g_currentStage     = 0;        // 0x6d8b28
static void*    g_mapAar           = nullptr;  // 0x6d8b2c
static int32_t  g_mapAnimTexDatTag = 0;        // 0x6f050c
static int32_t  g_mapAnimModDatTag = 0;        // 0x6f0510
static int32_t  g_textureDatTag    = 0;        // 0x6f056c
static int32_t  g_textureDatHead   = 0;        // 0x6f0570
static int32_t  g_railModelDatTag  = 0;        // 0x6f0594
static int32_t  g_railModelDatHead = 0;        // 0x6f0598
static mapfree2_detail::MapTexList g_mapTexList;   // 0x6d8b30

// Fixture for the bonus vtableDestroy2 idiom check (file scope: C++ forbids
// local function definitions).
static int   g_vtbl2Calls = 0;
static void* g_vtbl2Arg   = nullptr;
static void  f_vtbl2(void* obj) { ++g_vtbl2Calls; g_vtbl2Arg = obj; }
static void* g_fakeVtbl[3] = {nullptr, nullptr, (void*)f_vtbl2};

// Drive one branch (p) and lock the full contract (call sequence + args + the
// end state of every store).
static void runCase(int p, const char* phase) {
    namespace mf = mapfree2_detail;

    // Reset every global to a distinct non-zero sentinel, so a MISSING store
    // is detectable (a correct store overwrites the sentinel). The data handles
    // point at the sentinel buffers so the XfreeN freed-value is auditable.
    g_readMapData      = (void*)&g_mapBuf[0];
    g_readAnimData     = (void*)&g_animBuf[0];
    g_readMapDataNext  = (void*)&g_mapBuf[0];
    g_readAnimDataNext = (void*)&g_animBuf[0];
    g_readMapDataP     = (void*)0xDEAD0001;   // slot sentinel (always overwritten)
    g_readAnimDataP    = (void*)0xDEAD0002;
    g_mapDataID        = 0x1111;
    g_animDataID       = 0x2222;
    g_currentStage     = 0x3333;
    g_mapAar           = (void*)&g_mapAarObj;
    g_mapAnimTexDatTag = 0x4444;
    g_mapAnimModDatTag = 0x5555;
    g_textureDatTag    = 0x6666;
    g_textureDatHead   = 0x7777;
    g_railModelDatTag  = 0x8888;
    g_railModelDatHead = 0x9999;
    g_texArr[0] = (void*)&g_texObj[0];
    g_texArr[1] = (void*)&g_texObj[1];
    g_texArr[2] = (void*)&g_texObj[2];
    g_mapTexList.start = (void*)g_texArr;
    g_mapTexList.end   = (void*)(g_texArr + 3);
    g_callsN = 0;

    impl_Map_Free(p);

    if (p == 0) {
        // (1) the slot pointers are set to the CURRENT handles (Anim, then Map).
        CHECK(g_readAnimDataP == &g_readAnimData, "p0: ReadAnimDataP=&ReadAnimData");
        CHECK(g_readMapDataP  == &g_readMapData,  "p0: ReadMapDataP=&ReadMapData");

        // (2) the exact CALL SEQUENCE + ARGS: 2 XfreeN (current handles) +
        //     MapAar dtor + 3 tex dtors (LAST -> FIRST).
        static Call exp[6] = {
            {CALL_XFREEN, (intptr_t)&g_mapBuf[0]},    // XfreeN(&ReadMapData)
            {CALL_XFREEN, (intptr_t)&g_animBuf[0]},   // XfreeN(ReadAnimDataP)
            {CALL_DTOR,   (intptr_t)&g_mapAarObj},    // MapAar->vtbl[2]
            {CALL_DTOR,   (intptr_t)&g_texObj[2]},    // tex[2] (last)
            {CALL_DTOR,   (intptr_t)&g_texObj[1]},
            {CALL_DTOR,   (intptr_t)&g_texObj[0]},
        };
        CHECK(checkCalls(exp, 6, phase), "p0: call sequence + args");

        // (3) end state: the 10 fields null, MapAar null, list collapsed.
        CHECK(g_readMapData == nullptr,        "p0: ReadMapData null");
        CHECK(g_readAnimData == nullptr,       "p0: ReadAnimData null");
        CHECK(g_mapDataID == 0,                "p0: MapDataID null");
        CHECK(g_animDataID == 0,               "p0: AnimDataID null");
        CHECK(g_currentStage == 0,             "p0: CurrentStage null");
        CHECK(g_mapAnimTexDatTag == 0,         "p0: MapAnimTexDatTag null");
        CHECK(g_mapAnimModDatTag == 0,         "p0: MapAnimModDatTag null");
        CHECK(g_textureDatTag == 0,            "p0: TextureDatTag null");
        CHECK(g_textureDatHead == 0,           "p0: TextureDatHead null");
        CHECK(g_railModelDatTag == 0,          "p0: RailModelDatTag null");
        CHECK(g_railModelDatHead == 0,         "p0: RailModelDatHead null");
        CHECK(g_mapAar == nullptr,             "p0: MapAar null");
        CHECK(g_mapTexList.start == (void*)g_texArr, "p0: MapTexList.start intact");
        CHECK(g_mapTexList.end == g_mapTexList.start, "p0: MapTexList collapsed");

        // (4) NEGATIVE CONTROL — the checker must REJECT a corrupted
        //     expectation (proving the test discriminates, not just passes).
        Call badOrder[6];
        memcpy(badOrder, exp, sizeof(exp));
        Call t = badOrder[0]; badOrder[0] = badOrder[1]; badOrder[1] = t;  // swap
        CHECK(!callsMatchSilent(badOrder, 6),
              "p0 NEG: corrupted call ORDER must be rejected");
        Call badArg[6];
        memcpy(badArg, exp, sizeof(exp));
        badArg[2].arg = (intptr_t)&g_texObj[0];  // wrong MapAar dtor arg
        CHECK(!callsMatchSilent(badArg, 6),
              "p0 NEG: corrupted dtor ARG must be rejected");
        Call badCount[6];
        memcpy(badCount, exp, sizeof(exp));
        CHECK(!callsMatchSilent(badCount, 7),
              "p0 NEG: wrong call COUNT must be rejected");
    } else {
        // (1) the slot pointers are set to the NEXT handles (Map, then Anim).
        CHECK(g_readMapDataP  == &g_readMapDataNext,  "p1: ReadMapDataP=&Next");
        CHECK(g_readAnimDataP == &g_readAnimDataNext, "p1: ReadAnimDataP=&Next");

        // (2) the exact CALL SEQUENCE + ARGS: 2 XfreeN (next handles) only.
        static Call exp[2] = {
            {CALL_XFREEN, (intptr_t)&g_mapBuf[0]},   // XfreeN(&ReadMapData_Next)
            {CALL_XFREEN, (intptr_t)&g_animBuf[0]},  // XfreeN(ReadAnimDataP)
        };
        CHECK(checkCalls(exp, 2, phase), "p1: call sequence + args");

        // (3) end state: next handles null, the two IDs zero.
        CHECK(g_readMapDataNext == nullptr, "p1: ReadMapDataNext null");
        CHECK(g_readAnimDataNext == nullptr,"p1: ReadAnimDataNext null");
        CHECK(g_mapDataID == 0,             "p1: MapDataID null");
        CHECK(g_animDataID == 0,            "p1: AnimDataID null");

        // (4) the p != 0 branch must NOT touch the current handles, the six
        //     0x6f0xxx data fields, CurrentStage, MapAar, or the MapTexList.
        CHECK(g_readMapData  == (void*)&g_mapBuf[0], "p1: ReadMapData untouched");
        CHECK(g_readAnimData == (void*)&g_animBuf[0],"p1: ReadAnimData untouched");
        CHECK(g_currentStage == 0x3333,              "p1: CurrentStage untouched");
        CHECK(g_mapAar == (void*)&g_mapAarObj,       "p1: MapAar untouched");
        CHECK(g_mapAnimTexDatTag == 0x4444,          "p1: MapAnimTexDatTag untouched");
        CHECK(g_mapAnimModDatTag == 0x5555,          "p1: MapAnimModDatTag untouched");
        CHECK(g_textureDatTag == 0x6666,             "p1: TextureDatTag untouched");
        CHECK(g_textureDatHead == 0x7777,            "p1: TextureDatHead untouched");
        CHECK(g_railModelDatTag == 0x8888,           "p1: RailModelDatTag untouched");
        CHECK(g_railModelDatHead == 0x9999,          "p1: RailModelDatHead untouched");
        CHECK(g_mapTexList.end == (void*)(g_texArr + 3),
              "p1: MapTexList NOT collapsed");

        // (5) NEGATIVE CONTROL — corrupted expectation must be rejected.
        Call badKind[2];
        memcpy(badKind, exp, sizeof(exp));
        badKind[0].kind = CALL_DTOR;  // wrong kind (xfreen -> dtor)
        CHECK(!callsMatchSilent(badKind, 2),
              "p1 NEG: corrupted call KIND must be rejected");
    }
}

int main() {
    namespace mf = mapfree2_detail;

    // Bind every seam: the function seams to the recording fixtures, the
    // global-data seams to the fixture slots (mirroring the 32-bit layout).
    mf::bindXfreeN(f_xfreeN);
    mf::bindVtableDestroy(f_vtableDestroy);
    mf::p_readMapData      = &g_readMapData;
    mf::p_readAnimData     = &g_readAnimData;
    mf::p_readMapDataNext  = &g_readMapDataNext;
    mf::p_readAnimDataNext = &g_readAnimDataNext;
    mf::p_readMapDataP     = &g_readMapDataP;
    mf::p_readAnimDataP    = &g_readAnimDataP;
    mf::p_mapDataID        = &g_mapDataID;
    mf::p_animDataID       = &g_animDataID;
    mf::p_currentStage     = &g_currentStage;
    mf::p_mapAar           = &g_mapAar;
    mf::p_mapAnimTexDatTag = &g_mapAnimTexDatTag;
    mf::p_mapAnimModDatTag = &g_mapAnimModDatTag;
    mf::p_textureDatTag    = &g_textureDatTag;
    mf::p_textureDatHead   = &g_textureDatHead;
    mf::p_railModelDatTag  = &g_railModelDatTag;
    mf::p_railModelDatHead = &g_railModelDatHead;
    mf::p_mapTexList       = &g_mapTexList;

    // Both branches.
    runCase(0, "p0");
    runCase(1, "p1");

    // Bonus: the real vtableDestroy2 idiom reads the object's vtable (first
    // word) and calls slot 2 with the object as 'this' — obj->vtbl[2](obj).
    {
        uint8_t objBytes[16];
        *reinterpret_cast<void**>(objBytes) = g_fakeVtbl;  // obj's first word
        g_vtbl2Calls = 0; g_vtbl2Arg = nullptr;
        mf::vtableDestroy2(objBytes);
        CHECK(g_vtbl2Calls == 1 && g_vtbl2Arg == objBytes,
              "vtableDestroy2 idiom (obj->vtbl[2](obj))");
    }

    if (failures == 0)
        std::printf("map_free_2: all checks passed\n");
    return failures ? 1 : 0;
}
