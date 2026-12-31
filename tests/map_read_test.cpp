// Locks the Map_Read (0x1edf9d) port against the disassembly.
//
// Map_Read compares getReadStageDataAddr() to CurrentStage and runs one of
// four paths (same-stage FAST/FINAL, stage-change FAST, stage-change FULL)
// that all converge on the shared load section. The original's disassembly
// (192 instructions, 0x1edf9c-0x1ee186, literal pool 0x1ee188-0x1ee194)
// fixes, per path, the exact sequence of calls and stores:
//
// (a) same stage, param_1 != 0 (the FAST path, 0x1ee17a → 0x1ee040):
//     getReadStageDataAddr; readCheck = 0; cdBuffLoadFile slot = the FAST
//     variant (0x1ad091); ReadMapDataP = &ReadMapData_Next (0x1ee188);
//     ReadAnimDataP = &ReadAnimData_Next; then the load section with the
//     FAST variant:
//       sprintf(strr, "8 MAPDAT_%d", param_1)
//       *ReadMapDataP = (*cdBuffLoadFile)(GetStageMapDatFile(), 0x1ed9a9, strr)
//       MapDataID = CdGetQueueID(); readCheck++
//       GetStageAnimDatFile() != -1:
//         sprintf(strr, "8 animdat_%d", param_1)
//         *ReadAnimDataP = (*cdBuffLoadFile)(animFile, 0x1ed9a9, strr)
//         AnimDataID = CdGetQueueID(); readCheck++
//       CheckSpecialModel()
//     The current handle pair, MapAar, CurrentStage and the tex list are
//     all untouched.
//
// (b) same stage, param_1 == 0 (the FINAL path, 0x1ee17a → 0x1ee152):
//     identical except the cdBuffLoadFile slot = the FINAL variant
//     (0x1acf91), ReadMapDataP = &ReadMapData (0x1ee18c), ReadAnimDataP =
//     &ReadAnimData, and the cd calls go through the FINAL variant.
//
// (c) stage change, param_1 == 0 (the FULL path, 0x1edfc0-0x1ee152):
//     getReadStageDataAddr; MapAar = read; CurrentStage = stage;
//     MapAar->vtbl+8(MapAar); release MapTexList elements LAST → FIRST
//     (elem->vtbl+8); end = start; then per archive name at stage+0x4c:
//       CreateTry(name); inner = wrapper+0x30; if !inner: wrapper->vtbl+0,
//       reload inner; progress = reader->vtbl+38(reader, 0);
//       if (progress & 0xff000000) == 0x40000000 (READY): per texture idx:
//         count = reader->vtbl+40(reader) (every iteration);
//         if idx >= count: inner->vtbl+8(inner), advance, next name;
//         id = reader->vtbl+38(reader, idx) & 0x00ffffff;
//         texWrapper = ALTextureImp::CreateTry(id); tex = wrapper+0x40;
//         if !tex: texWrapper->vtbl+0, reload;
//         p = [tex+4]; p->vtbl+70(p, 1);
//         push tex (emplace when end == capacity, else *end = tex, end += 8);
//         idx++
//       else (NOT READY): MapAar = inner (the leftover-register store at
//       0x1ee008 — BEFORE the next-name fetch), advance, next name;
//     then readCheck = 0; FINAL slot setup; the load section (as in b).
//
// (d) GetStageAnimDatFile() == -1: the anim half of the load section (second
//     sprintf, second cd call, AnimDataID store, second CdGetQueueID, second
//     readCheck++) is skipped; readCheck stays 1.
//
// NEGATIVE CONTROLS:
// (n1) both cdBuffLoadFile variants UNBOUND, same-stage FINAL: the cd calls
//     AND their dependent handle stores are skipped (no call, no store,
//     nothing observable from them) while the rest of the load section runs
//     in order; the cd slot word receives the unbound (null) variant.
// (n2) MapTexList UNBOUND, stage change: no release calls, no pushes, the
//     (fixture-owned) list memory is untouched — while the archive walk and
//     the load section still run.
//
// Also locked: the two exact format strings (hexdumped in the port header)
// and the 0x1ed9a9 second-argument constant on both cd call sites.
#include "graphics/map_read.h"
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

using namespace dgf;
static int failures = 0;
#define CHECK(cond, msg) \
    do { \
        if (!(cond)) { \
            std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); \
            ++failures; \
        } \
    } while (0)

// ── The unified event log ----------------------------------------------------
enum {
    EV_STAGE = 1,     // getReadStageDataAddr()   a0 = returned table
    EV_MAPAAR_CLOSE,  // MapAar->vtbl+8           a0 = the object
    EV_TEX_RELEASE,   // elem->vtbl+8             a0 = the element
    EV_ARC_CREATE,    // ALArchiveImp::CreateTry  a0 = the name
    EV_ARC_OPEN,      // wrapper->vtbl+0          a0 = the wrapper
    EV_PROGRESS,      // reader->vtbl+38          a0 = reader, a1 = arg
    EV_TEX_COUNT,     // reader->vtbl+40          a0 = the reader
    EV_TEX_CREATE,    // ALTextureImp::CreateTry  a0 = the id
    EV_TEX_OPEN,      // texWrapper->vtbl+0       a0 = the wrapper
    EV_TEX_70,        // [tex+4]->vtbl+70         a0 = p, a1 = arg
    EV_ARC_CLOSE,     // inner->vtbl+8 (L_close)  a0 = the inner archive
    EV_EMPLACE,       // _M_emplace_back_aux      a0 = vec, a1 = element VALUE
    EV_SPRINTF,       // sprintf                  a0 = dst, a1 = arg
    EV_CD,            // (*cdBuffLoadFile)(...)   a0 = file, a1 = cb,
                     //                            a2 = variant (0 fast, 1 final)
    EV_GETID,         // CdGetQueueID             (ordered; map then anim)
    EV_MAPFILE,       // GetStageMapDatFile       a0 = returned
    EV_ANIMFILE,      // GetStageAnimDatFile      a0 = returned
    EV_CHECK,         // CheckSpecialModel
};
struct Event {
    int kind;
    intptr_t a0;
    intptr_t a1;
    intptr_t a2;
};
static Event g_ev[96];
static int g_evN = 0;
static void logEv(int kind, intptr_t a0 = 0, intptr_t a1 = 0, intptr_t a2 = 0) {
    if (g_evN < 96) g_ev[g_evN] = {kind, a0, a1, a2};
    ++g_evN;
}

static bool eventsMatch(const Event* exp, int n) {
    if (g_evN != n) return false;
    for (int i = 0; i < n; ++i) {
        if (g_ev[i].kind != exp[i].kind || g_ev[i].a0 != exp[i].a0 ||
            g_ev[i].a1 != exp[i].a1 || g_ev[i].a2 != exp[i].a2)
            return false;
    }
    return true;
}
static void checkEvents(const Event* exp, int n, const char* phase) {
    if (eventsMatch(exp, n)) return;
    ++failures;
    std::printf("FAIL %s: event sequence mismatch (got %d want %d)\n", phase,
                g_evN, n);
    for (int i = 0; i < g_evN && i < n; ++i) {
        if (g_ev[i].kind != exp[i].kind || g_ev[i].a0 != exp[i].a0 ||
            g_ev[i].a1 != exp[i].a1 || g_ev[i].a2 != exp[i].a2) {
            std::printf(
                "  ev[%d]: got {%d,0x%lx,0x%lx,0x%lx} want "
                "{%d,0x%lx,0x%lx,0x%lx}\n",
                i, g_ev[i].kind, (unsigned long)g_ev[i].a0,
                (unsigned long)g_ev[i].a1, (unsigned long)g_ev[i].a2,
                exp[i].kind, (unsigned long)exp[i].a0,
                (unsigned long)exp[i].a1, (unsigned long)exp[i].a2);
        }
    }
}

// The object-field offsets the port reads (wrapper+0x30, inner+0x4,
// texWrapper+0x40, tex+0x4) are byte offsets in the original 32-bit world;
// the fixtures mirror them with byte padding (the vtbl words themselves are
// never dereferenced — the seams replace the vtable calls).
struct __attribute__((packed)) FakeArcInner {
    uint8_t head[4];  // +0x00 (the 32-bit vtbl word; unused)
    void* reader;  // +0x04
};
static_assert(offsetof(FakeArcInner, reader) == 0x04, "inner layout drift");

struct FakeArcWrap {
    uint8_t pad[0x30];  // +0x00..0x2f (vtbl word + fields; unused)
    void* inner;  // +0x30
};
static_assert(offsetof(FakeArcWrap, inner) == 0x30, "wrap layout drift");

struct __attribute__((packed)) FakeTex {
    uint8_t head[4];  // +0x00 (the 32-bit vtbl word; unused)
    void* p;  // +0x04 — the receiver of the vtbl+70 call
};
static_assert(offsetof(FakeTex, p) == 0x04, "tex layout drift");

struct FakeTexWrap {
    uint8_t pad[0x40];
    void* tex;  // +0x40
};
static_assert(offsetof(FakeTexWrap, tex) == 0x40, "texwrap layout drift");

// ── Archive fixtures ----------------------------------------------------------
struct ArcFx {
    const char* name;
    FakeArcWrap wrap;
    FakeArcInner inner;
    uint32_t progress[4];  // progress[arg]; arg 0 doubles as the gate value
    uint32_t count;
};
static ArcFx g_arcs[4];
static int g_arcsN = 0;
static void arcInit(const char* name, uint32_t p0, uint32_t p1, uint32_t p2,
                    uint32_t cnt, bool openNeeded) {
    ArcFx& fx = g_arcs[g_arcsN];
    fx.name = name;
    fx.wrap = FakeArcWrap{};
    fx.inner = FakeArcInner{};
    fx.inner.reader = static_cast<void*>(&fx.inner.reader);
    fx.wrap.inner = openNeeded ? nullptr : static_cast<void*>(&fx.inner);
    fx.progress[0] = p0;
    fx.progress[1] = p1;
    fx.progress[2] = p2;
    fx.progress[3] = 0;
    fx.count = cnt;
    ++g_arcsN;
}
static void* f_arcCreate(const char* name) {
    logEv(EV_ARC_CREATE, (intptr_t)name);
    for (int i = 0; i < g_arcsN; ++i)
        if (g_arcs[i].name == name) return static_cast<void*>(&g_arcs[i].wrap);
    return nullptr;
}
static void f_arcOpen(void* wrapper) {
    logEv(EV_ARC_OPEN, (intptr_t)wrapper);
    for (int i = 0; i < g_arcsN; ++i)
        if (&g_arcs[i].wrap == wrapper)
            g_arcs[i].wrap.inner = static_cast<void*>(&g_arcs[i].inner);
}
static int arcIndexForReader(void* reader) {
    for (int i = 0; i < g_arcsN; ++i)
        if (&g_arcs[i].inner.reader == reader) return i;
    return -1;
}
static uint32_t f_progress(void* reader, uint32_t arg) {
    logEv(EV_PROGRESS, (intptr_t)reader, (intptr_t)arg);
    int i = arcIndexForReader(reader);
    if (i < 0) return 0;
    return g_arcs[i].progress[arg < 4 ? arg : 0];
}
static uint32_t f_texCount(void* reader) {
    logEv(EV_TEX_COUNT, (intptr_t)reader);
    int i = arcIndexForReader(reader);
    return i < 0 ? 0 : g_arcs[i].count;
}
static void f_mapAarClose(void* obj) { logEv(EV_MAPAAR_CLOSE, (intptr_t)obj); }
static void f_texRelease(void* obj) { logEv(EV_TEX_RELEASE, (intptr_t)obj); }
static void f_arcClose(void* obj) { logEv(EV_ARC_CLOSE, (intptr_t)obj); }

// ── Texture fixtures -----------------------------------------------------------
struct TexFx {
    uint32_t id;
    FakeTexWrap wrap;
    FakeTex tex;
    void* pObj;  // the p object (tex.p — receiver of the vtbl+70 call)
    bool openNeeded;
};
static TexFx g_texes[8];
static int g_texesN = 0;
static void texInit(uint32_t id, void* pObj, bool openNeeded) {
    TexFx& fx = g_texes[g_texesN];
    fx.id = id;
    fx.wrap = FakeTexWrap{};
    fx.tex = FakeTex{};
    fx.pObj = pObj;
    fx.tex.p = pObj;
    fx.wrap.tex = openNeeded ? nullptr : static_cast<void*>(&fx.tex);
    fx.openNeeded = openNeeded;
    ++g_texesN;
}
static void* f_texCreate(uint32_t id) {
    logEv(EV_TEX_CREATE, (intptr_t)id);
    for (int i = 0; i < g_texesN; ++i) {
        if (g_texes[i].id == id) {
            g_texes[i].wrap.tex =
                g_texes[i].openNeeded ? nullptr : static_cast<void*>(&g_texes[i].tex);
            return static_cast<void*>(&g_texes[i].wrap);
        }
    }
    return nullptr;
}
static void f_texOpen(void* wrapper) {
    logEv(EV_TEX_OPEN, (intptr_t)wrapper);
    for (int i = 0; i < g_texesN; ++i)
        if (&g_texes[i].wrap == wrapper)
            g_texes[i].wrap.tex = static_cast<void*>(&g_texes[i].tex);
}
static void f_tex70(void* p, uint32_t arg) { logEv(EV_TEX_70, (intptr_t)p, (intptr_t)arg); }

// ── The vector push (emplace) fixture ------------------------------------------
// Mimics std::vector::_M_emplace_back_aux: place the element at end, end += 1
// element, grow capacity (here by two slots — the fixture's own policy).
static void f_emplace(void* vec, const void* elem) {
    logEv(EV_EMPLACE, (intptr_t)vec,
          (intptr_t)*static_cast<const void* const*>(elem));
    auto* v = static_cast<mapread_detail::MapTexList*>(vec);
    *static_cast<void**>(v->end) =
        const_cast<void*>(*static_cast<const void* const*>(elem));
    // The vector's observable growth (fixture model, see the scenario C
    // comments): the emplaced element occupies the current end slot, end
    // advances by one host element (the 32-bit +4 of the original, widened
    // to sizeof(void*) like the port's manual branch), and the storage
    // grows by two slots.
    v->end = static_cast<void*>(
        static_cast<char*>(v->end) + sizeof(void*));
    v->capacity = static_cast<void*>(
        static_cast<char*>(v->capacity) + 2 * sizeof(void*));
}

// ── The sprintf fixture ---------------------------------------------------------
static const char* g_sprintfFmts[8];
static char* g_sprintfDst[8];
static int32_t g_sprintfArg[8];
static int g_sprintfN = 0;
static int f_sprintf(char* dst, const char* fmt, int32_t arg) {
    logEv(EV_SPRINTF, (intptr_t)dst, (intptr_t)arg);
    if (g_sprintfN < 8) {
        g_sprintfFmts[g_sprintfN] = fmt;
        g_sprintfDst[g_sprintfN] = dst;
        g_sprintfArg[g_sprintfN] = arg;
    }
    ++g_sprintfN;
    if (dst && fmt) std::snprintf(dst, 64, fmt, arg);
    return fmt ? (int)std::strlen(fmt) : 0;
}

// ── The cdBuffLoadFile variant fixtures -----------------------------------------
// The port calls THROUGH the 0x6d8b3c slot; the bound fixture records which
// variant answered. Return = file | 0x80000000 (distinct per file id).
static void* f_cdFast(uint32_t file, uint32_t cb, char* buf) {
    (void)buf;
    logEv(EV_CD, (intptr_t)file, (intptr_t)cb, 0);
    return (void*)((uint64_t)file | 0x80000000ULL);
}
static void* f_cdFinal(uint32_t file, uint32_t cb, char* buf) {
    (void)buf;
    logEv(EV_CD, (intptr_t)file, (intptr_t)cb, 1);
    return (void*)((uint64_t)file | 0x80000000ULL);
}

// ── The getters -------------------------------------------------------------------
static void* g_stageAddr = nullptr;
static void* f_stageAddr() {
    logEv(EV_STAGE, (intptr_t)g_stageAddr);
    return g_stageAddr;
}
static uint32_t g_mapFile = 0;
static uint32_t f_mapFile() {
    logEv(EV_MAPFILE, (intptr_t)g_mapFile);
    return g_mapFile;
}
static int32_t g_animFile = 0;
static int32_t f_animFile() {
    logEv(EV_ANIMFILE, (intptr_t)g_animFile);
    return g_animFile;
}
static uint32_t g_getidRet[4] = {0, 0, 0, 0};
static int g_getidIdx = 0;
static uint32_t f_getid() {
    logEv(EV_GETID);
    uint32_t r = (g_getidIdx < 4) ? g_getidRet[g_getidIdx] : 0;
    ++g_getidIdx;
    return r;
}
static void f_check() { logEv(EV_CHECK); }

// ── State-block fixture words (bound to every slot seam) ---------------------------
static uint32_t g_readCheck = 0;            // 0x6d8b00
static void* g_readMapData = nullptr;       // 0x6d8b08
static void* g_readAnimData = nullptr;      // 0x6d8b0c
static void* g_readAnimDataNext = nullptr;  // 0x6d8b10
static void* g_readMapDataNext = nullptr;   // 0x6d8b14
static void* g_readAnimDataP = nullptr;     // 0x6d8b18
static void* g_readMapDataP = nullptr;      // 0x6d8b1c
static uint32_t g_mapDataID = 0;            // 0x6d8b20
static uint32_t g_animDataID = 0;           // 0x6d8b24
static void* g_currentStage = nullptr;      // 0x6d8b28
static uint8_t g_mapAarObj[8];              // the MapAar sentinel object
static void* g_mapAar = nullptr;            // 0x6d8b2c
static mapread_detail::MapTexList g_texList;  // 0x6d8b30
static void* g_texArr[8];                   // the list storage
static mapread_detail::CdBuffLoadFileFn g_cdSlot;  // 0x6d8b3c
static uint8_t g_relObj[3][8];              // pre-populated release targets
static char g_strrBuf[64];
static char* g_strr = g_strrBuf;            // 0x6f25b0

// ── The stage tables (+0x4c = the archive-name list) --------------------------------
// Raw byte blobs: the port reads the name-list pointer at the raw byte offset
// +0x4c (0x1edff0), so the fixtures place the pointer word there directly —
// no struct-layout dependence.
static uint8_t g_stageA[0x60];
static uint8_t g_stageB[0x60];
static void setStageNames(uint8_t* stage, const char* const* names) {
    *reinterpret_cast<void**>(stage + 0x4c) =
        const_cast<void*>(static_cast<const void*>(names));
}
static const char* kNamesC[4] = {"arcA", "arcB", "arcC", nullptr};
static const char* kNamesD[2] = {"arcB", nullptr};
static void* g_orphanArr[2];  // the NEG2 orphan list (fixture-owned)

// ── Per-scenario reset ---------------------------------------------------------------
static void reset() {
    g_evN = 0;
    g_sprintfN = 0;
    g_getidIdx = 0;
    g_readMapData = g_readAnimData = nullptr;
    g_readAnimDataNext = g_readMapDataNext = nullptr;
    g_readMapDataP = g_readAnimDataP = nullptr;
    g_mapDataID = g_animDataID = 0;
    g_readCheck = 0;
    g_currentStage = static_cast<void*>(&g_stageA);
    g_mapAar = static_cast<void*>(&g_mapAarObj);
    g_texList = {nullptr, nullptr, nullptr};
    g_cdSlot = nullptr;
    for (int i = 0; i < 8; ++i) g_texArr[i] = nullptr;
    std::memset(g_strrBuf, 0, sizeof(g_strrBuf));
    g_arcsN = 0;
    g_texesN = 0;
    g_mapFile = 0;
    g_animFile = 0;
}

// ── (a) same stage, param_1 != 0 — the FAST path -------------------------------------
static void scenarioFast() {
    reset();
    int before = failures;
    g_stageAddr = static_cast<void*>(&g_stageA);
    g_currentStage = static_cast<void*>(&g_stageA);
    g_mapFile = 0x1111;
    g_animFile = 0x2222;
    g_getidRet[0] = 0x5001;
    g_getidRet[1] = 0x5002;
    g_mapDataID = g_animDataID = 0x9999;  // detectable if clobbered wrongly

    impl_Map_Read(5);

    static const Event exp[] = {
        {EV_STAGE, (intptr_t)&g_stageA, 0, 0},
        {EV_SPRINTF, (intptr_t)g_strrBuf, 5, 0},
        {EV_MAPFILE, 0x1111, 0, 0},
        {EV_CD, 0x1111, 0x1ed9a9, 0},  // FAST variant, cb verbatim
        {EV_GETID, 0, 0, 0},
        {EV_ANIMFILE, 0x2222, 0, 0},
        {EV_SPRINTF, (intptr_t)g_strrBuf, 5, 0},
        {EV_CD, 0x2222, 0x1ed9a9, 0},
        {EV_GETID, 0, 0, 0},
        {EV_CHECK, 0, 0, 0},
    };
    checkEvents(exp, 10, "fast: event order");
    // The FAST slot stores (0x1ee04a/4e/50), in order:
    CHECK(g_cdSlot == f_cdFast, "fast: cd slot = FAST variant");
    CHECK(g_readMapDataP == &g_readMapDataNext, "fast: ReadMapDataP = &ReadMapData_Next");
    CHECK(g_readAnimDataP == &g_readAnimDataNext, "fast: ReadAnimDataP = &ReadAnimData_Next");
    // The cd results stored THROUGH the P slots (0x1ee08a/d0):
    CHECK(g_readMapDataNext == (void*)(0x1111u | 0x80000000ULL),
          "fast: *ReadMapDataP = the fast cd result");
    CHECK(g_readAnimDataNext == (void*)(0x2222u | 0x80000000ULL),
          "fast: *ReadAnimDataP = the fast cd result");
    CHECK(g_readMapData == nullptr && g_readAnimData == nullptr,
          "fast: the CURRENT pair untouched");
    CHECK(g_mapDataID == 0x5001 && g_animDataID == 0x5002, "fast: the data IDs");
    CHECK(g_readCheck == 2, "fast: readCheck = 2");
    CHECK(g_currentStage == static_cast<void*>(&g_stageA),
          "fast: CurrentStage untouched");
    CHECK(g_mapAar == static_cast<void*>(&g_mapAarObj), "fast: MapAar untouched");
    // The exact format strings (hexdump-verified ground truth):
    CHECK(g_sprintfFmts[0] && std::strcmp(g_sprintfFmts[0], "8 MAPDAT_%d") == 0,
          "fast: map format string");
    CHECK(g_sprintfFmts[1] && std::strcmp(g_sprintfFmts[1], "8 animdat_%d") == 0,
          "fast: anim format string");
    CHECK(g_sprintfDst[0] == g_strrBuf && g_sprintfDst[1] == g_strrBuf,
          "fast: sprintf dst = strr");
    CHECK(g_sprintfArg[0] == 5 && g_sprintfArg[1] == 5, "fast: sprintf arg = param_1");
    std::printf("%s fast\n", failures == before ? "PASS" : "FAIL");
}

// ── (b) same stage, param_1 == 0 — the FINAL path -------------------------------------
static void scenarioFinal() {
    reset();
    int before = failures;
    g_stageAddr = static_cast<void*>(&g_stageA);
    g_currentStage = static_cast<void*>(&g_stageA);
    g_mapFile = 0x1111;
    g_animFile = 0x2222;
    g_getidRet[0] = 0x5101;
    g_getidRet[1] = 0x5102;
    g_mapDataID = g_animDataID = 0x9999;

    impl_Map_Read(0);

    static const Event exp[] = {
        {EV_STAGE, (intptr_t)&g_stageA, 0, 0},
        {EV_SPRINTF, (intptr_t)g_strrBuf, 0, 0},
        {EV_MAPFILE, 0x1111, 0, 0},
        {EV_CD, 0x1111, 0x1ed9a9, 1},  // FINAL variant
        {EV_GETID, 0, 0, 0},
        {EV_ANIMFILE, 0x2222, 0, 0},
        {EV_SPRINTF, (intptr_t)g_strrBuf, 0, 0},
        {EV_CD, 0x2222, 0x1ed9a9, 1},
        {EV_GETID, 0, 0, 0},
        {EV_CHECK, 0, 0, 0},
    };
    checkEvents(exp, 10, "final: event order");
    CHECK(g_cdSlot == f_cdFinal, "final: cd slot = FINAL variant");
    CHECK(g_readMapDataP == &g_readMapData, "final: ReadMapDataP = &ReadMapData");
    CHECK(g_readAnimDataP == &g_readAnimData, "final: ReadAnimDataP = &ReadAnimData");
    CHECK(g_readMapData == (void*)(0x1111u | 0x80000000ULL), "final: *ReadMapDataP");
    CHECK(g_readAnimData == (void*)(0x2222u | 0x80000000ULL), "final: *ReadAnimDataP");
    CHECK(g_readMapDataNext == nullptr && g_readAnimDataNext == nullptr,
          "final: the NEXT pair untouched");
    CHECK(g_mapDataID == 0x5101 && g_animDataID == 0x5102, "final: the data IDs");
    CHECK(g_readCheck == 2, "final: readCheck = 2");
    CHECK(g_currentStage == static_cast<void*>(&g_stageA),
          "final: CurrentStage untouched");
    std::printf("%s final\n", failures == before ? "PASS" : "FAIL");
}

// ── (c) stage change, param_1 == 0 — teardown + reverse release + archive walk ----------
static void scenarioStageChange() {
    reset();
    int before = failures;
    g_stageAddr = static_cast<void*>(&g_stageB);
    g_currentStage = static_cast<void*>(&g_stageA);  // != → stage change
    setStageNames(g_stageB, kNamesC);
    // arcA: NOT READY (top byte 0x3F8 != 0x400), exercises the archive OPEN
    // path (inner starts null; the open fixture sets it).
    arcInit("arcA", 0x3F800001u, 0, 0, 0, true);
    // arcB: READY, 3 textures: tex0 (the OPEN path), tex1 (push via
    // emplace — end == capacity after tex0's manual push), tex2 (manual).
    arcInit("arcB", 0x40000101u, 0x40000202u, 0x40000303u, 3, false);
    // arcC: READY, 0 textures (immediate close).
    arcInit("arcC", 0x40000005u, 0, 0, 0, false);
    static uint8_t g_p0[8], g_p1[8], g_p2[8];
    texInit(0x101u, static_cast<void*>(g_p0), true);
    texInit(0x202u, static_cast<void*>(g_p1), false);
    texInit(0x303u, static_cast<void*>(g_p2), false);
    // Pre-populate the list: 3 elements to release (LAST → FIRST);
    // capacity == start, so after the port's collapse (end = start) the
    // first push takes the emplace path, the second is manual, the third
    // emplaces again (the fixture grows capacity by two slots).
    g_texArr[0] = static_cast<void*>(&g_relObj[0]);
    g_texArr[1] = static_cast<void*>(&g_relObj[1]);
    g_texArr[2] = static_cast<void*>(&g_relObj[2]);
    g_texList = {g_texArr, g_texArr + 3, g_texArr};
    g_mapFile = 0x1111;
    g_animFile = 0x2222;
    g_getidRet[0] = 0x6001;
    g_getidRet[1] = 0x6002;

    impl_Map_Read(0);

    const void* readerA = static_cast<void*>(&g_arcs[0].inner.reader);
    const void* readerB = static_cast<void*>(&g_arcs[1].inner.reader);
    const void* readerC = static_cast<void*>(&g_arcs[2].inner.reader);
    static const Event exp[] = {
        {EV_STAGE, (intptr_t)&g_stageB, 0, 0},
        {EV_MAPAAR_CLOSE, (intptr_t)&g_mapAarObj, 0, 0},
        // The reverse-order release loop (0x1edfe0..fee): LAST → FIRST.
        {EV_TEX_RELEASE, (intptr_t)&g_relObj[2], 0, 0},
        {EV_TEX_RELEASE, (intptr_t)&g_relObj[1], 0, 0},
        {EV_TEX_RELEASE, (intptr_t)&g_relObj[0], 0, 0},
        // arcA: CreateTry → OPEN (inner was null) → not-ready poll →
        // the leftover MapAar store (not an event) → advance.
        {EV_ARC_CREATE, (intptr_t)kNamesC[0], 0, 0},
        {EV_ARC_OPEN, (intptr_t)&g_arcs[0].wrap, 0, 0},
        {EV_PROGRESS, (intptr_t)readerA, 0, 0},
        // arcB: CreateTry → READY → the texture loop.
        {EV_ARC_CREATE, (intptr_t)kNamesC[1], 0, 0},
        {EV_PROGRESS, (intptr_t)readerB, 0, 0},  // the gate
        {EV_TEX_COUNT, (intptr_t)readerB, 0, 0},  // idx 0
        {EV_PROGRESS, (intptr_t)readerB, 0, 0},  // id0 (same (reader,0) call)
        {EV_TEX_CREATE, 0x101, 0, 0},
        {EV_TEX_OPEN, (intptr_t)&g_texes[0].wrap, 0, 0},  // the tex OPEN path
        {EV_TEX_70, (intptr_t)g_p0, 1, 0},
        // tex0: emplace (end == capacity after the collapse).
        {EV_EMPLACE, (intptr_t)&g_texList, (intptr_t)&g_texes[0].tex, 0},
        {EV_TEX_COUNT, (intptr_t)readerB, 0, 0},  // idx 1
        {EV_PROGRESS, (intptr_t)readerB, 1, 0},  // id1
        {EV_TEX_CREATE, 0x202, 0, 0},
        {EV_TEX_70, (intptr_t)g_p1, 1, 0},
        // tex1: manual push (end != capacity) — not an event.
        {EV_TEX_COUNT, (intptr_t)readerB, 0, 0},  // idx 2
        {EV_PROGRESS, (intptr_t)readerB, 2, 0},  // id2
        {EV_TEX_CREATE, 0x303, 0, 0},
        {EV_TEX_70, (intptr_t)g_p2, 1, 0},
        // tex2: emplace again (end == capacity after the manual push).
        {EV_EMPLACE, (intptr_t)&g_texList, (intptr_t)&g_texes[2].tex, 0},
        {EV_TEX_COUNT, (intptr_t)readerB, 0, 0},  // idx 3 >= count → close
        {EV_ARC_CLOSE, (intptr_t)&g_arcs[1].inner, 0, 0},
        {EV_ARC_CREATE, (intptr_t)kNamesC[2], 0, 0},
        {EV_PROGRESS, (intptr_t)readerC, 0, 0},
        {EV_TEX_COUNT, (intptr_t)readerC, 0, 0},  // count 0 → immediate close
        {EV_ARC_CLOSE, (intptr_t)&g_arcs[2].inner, 0, 0},
        // null name → L_final_entry → the FINAL slot setup → load section.
        {EV_SPRINTF, (intptr_t)g_strrBuf, 0, 0},
        {EV_MAPFILE, 0x1111, 0, 0},
        {EV_CD, 0x1111, 0x1ed9a9, 1},
        {EV_GETID, 0, 0, 0},
        {EV_ANIMFILE, 0x2222, 0, 0},
        {EV_SPRINTF, (intptr_t)g_strrBuf, 0, 0},
        {EV_CD, 0x2222, 0x1ed9a9, 1},
        {EV_GETID, 0, 0, 0},
        {EV_CHECK, 0, 0, 0},
    };
    checkEvents(exp, 40, "stagechange: event order");
    CHECK(g_currentStage == static_cast<void*>(&g_stageB),
          "stagechange: CurrentStage = the new stage");
    // The leftover store (0x1ee008): MapAar = the NOT-READY archive's inner.
    CHECK(g_mapAar == static_cast<void*>(&g_arcs[0].inner),
          "stagechange: MapAar = arcA's inner (leftover store)");
    // The list: collapsed then re-filled {tex0, tex1, tex2}.
    CHECK(g_texList.start == g_texArr, "stagechange: list start");
    CHECK(g_texList.end == g_texArr + 3, "stagechange: list end");
    CHECK(g_texList.capacity == g_texArr + 4, "stagechange: list capacity");
    CHECK(g_texArr[0] == static_cast<void*>(&g_texes[0].tex), "stagechange: arr[0] = tex0");
    CHECK(g_texArr[1] == static_cast<void*>(&g_texes[1].tex), "stagechange: arr[1] = tex1");
    CHECK(g_texArr[2] == static_cast<void*>(&g_texes[2].tex), "stagechange: arr[2] = tex2");
    // The FINAL slot setup + load section ran:
    CHECK(g_cdSlot == f_cdFinal, "stagechange: cd slot = FINAL variant");
    CHECK(g_readMapDataP == &g_readMapData, "stagechange: ReadMapDataP = &ReadMapData");
    CHECK(g_readAnimDataP == &g_readAnimData, "stagechange: ReadAnimDataP = &ReadAnimData");
    CHECK(g_readMapData == (void*)(0x1111u | 0x80000000ULL), "stagechange: *ReadMapDataP");
    CHECK(g_readAnimData == (void*)(0x2222u | 0x80000000ULL), "stagechange: *ReadAnimDataP");
    CHECK(g_mapDataID == 0x6001 && g_animDataID == 0x6002, "stagechange: the data IDs");
    CHECK(g_readCheck == 2, "stagechange: readCheck = 2");
    std::printf("%s stagechange\n", failures == before ? "PASS" : "FAIL");
}

// ── (d) the anim-file-absent branch (GetStageAnimDatFile() == -1) ------------------------
static void scenarioAnimAbsent() {
    reset();
    int before = failures;
    g_stageAddr = static_cast<void*>(&g_stageA);
    g_currentStage = static_cast<void*>(&g_stageA);
    g_mapFile = 0x1111;
    g_animFile = -1;  // the -1 sentinel (0x1ee09c/a0: adds r3, r0, #1; beq)
    g_getidRet[0] = 0x7001;
    g_mapDataID = g_animDataID = 0x9999;
    static void* g_animSentinel;
    g_readAnimData = &g_animSentinel;  // detectable if the store fires

    impl_Map_Read(0);

    static const Event exp[] = {
        {EV_STAGE, (intptr_t)&g_stageA, 0, 0},
        {EV_SPRINTF, (intptr_t)g_strrBuf, 0, 0},
        {EV_MAPFILE, 0x1111, 0, 0},
        {EV_CD, 0x1111, 0x1ed9a9, 1},
        {EV_GETID, 0, 0, 0},
        {EV_ANIMFILE, (intptr_t)(int32_t)-1, 0, 0},
        {EV_CHECK, 0, 0, 0},  // straight to L_chk — the anim half skipped
    };
    checkEvents(exp, 7, "animabsent: event order");
    CHECK(g_readCheck == 1, "animabsent: readCheck = 1 (map load only)");
    CHECK(g_animDataID == 0x9999, "animabsent: AnimDataID untouched");
    CHECK(g_readAnimData == &g_animSentinel, "animabsent: *ReadAnimDataP untouched");
    CHECK(g_mapDataID == 0x7001, "animabsent: MapDataID");
    CHECK(g_readMapData == (void*)(0x1111u | 0x80000000ULL), "animabsent: *ReadMapDataP");
    CHECK(g_sprintfN == 1, "animabsent: exactly one sprintf (the map)");
    std::printf("%s animabsent\n", failures == before ? "PASS" : "FAIL");
}

// ── NEGATIVE (n1): both cdBuffLoadFile variants UNBOUND -----------------------------------
static void negCdUnbound() {
    reset();
    int before = failures;
    mapread_detail::bindCdBuffLoadFileFast(nullptr);
    mapread_detail::bindCdBuffLoadFileFinal(nullptr);
    g_stageAddr = static_cast<void*>(&g_stageA);
    g_currentStage = static_cast<void*>(&g_stageA);
    g_mapFile = 0x1111;
    g_animFile = 0x2222;
    g_getidRet[0] = 0x8001;
    g_getidRet[1] = 0x8002;
    g_mapDataID = g_animDataID = 0x9999;
    static void* g_mapSentinel;
    static void* g_animSentinel;
    g_readMapData = &g_mapSentinel;
    g_readAnimData = &g_animSentinel;

    impl_Map_Read(0);

    // No cd call; the dependent handle stores do NOT happen either.
    static const Event exp[] = {
        {EV_STAGE, (intptr_t)&g_stageA, 0, 0},
        {EV_SPRINTF, (intptr_t)g_strrBuf, 0, 0},
        {EV_MAPFILE, 0x1111, 0, 0},
        {EV_GETID, 0, 0, 0},
        {EV_ANIMFILE, 0x2222, 0, 0},
        {EV_SPRINTF, (intptr_t)g_strrBuf, 0, 0},
        {EV_GETID, 0, 0, 0},
        {EV_CHECK, 0, 0, 0},
    };
    checkEvents(exp, 8, "neg1: event order (no cd calls)");
    CHECK(g_cdSlot == nullptr, "neg1: the cd slot stored the unbound variant");
    CHECK(g_readMapData == &g_mapSentinel, "neg1: the map handle store skipped");
    CHECK(g_readAnimData == &g_animSentinel, "neg1: the anim handle store skipped");
    // The rest of the load section still ran, in order:
    CHECK(g_readMapDataP == &g_readMapData, "neg1: ReadMapDataP set");
    CHECK(g_readAnimDataP == &g_readAnimData, "neg1: ReadAnimDataP set");
    CHECK(g_mapDataID == 0x8001 && g_animDataID == 0x8002, "neg1: the data IDs");
    CHECK(g_readCheck == 2, "neg1: readCheck = 2");
    mapread_detail::bindCdBuffLoadFileFast(f_cdFast);
    mapread_detail::bindCdBuffLoadFileFinal(f_cdFinal);
    std::printf("%s neg-cd-unbound\n", failures == before ? "PASS" : "FAIL");
}

// ── NEGATIVE (n2): the MapTexList seam UNBOUND, stage change --------------------------------
static void negListUnbound() {
    reset();
    int before = failures;
    mapread_detail::p_mapTexList = nullptr;  // unbind the list seam
    g_stageAddr = static_cast<void*>(&g_stageB);
    g_currentStage = static_cast<void*>(&g_stageA);
    setStageNames(g_stageB, kNamesD);
    arcInit("arcB", 0x40000101u, 0, 0, 1, false);  // ready, 1 texture
    static uint8_t g_p0[8];
    texInit(0x101u, static_cast<void*>(g_p0), false);
    // The orphan list: pre-populated DIRECTLY (no seam in between); it must
    // be untouched (no release calls, no collapse store, no pushes).
    g_orphanArr[0] = static_cast<void*>(&g_relObj[0]);
    g_orphanArr[1] = static_cast<void*>(&g_relObj[1]);
    g_mapFile = 0x1111;
    g_animFile = 0x2222;
    g_getidRet[0] = 0x9001;
    g_getidRet[1] = 0x9002;

    impl_Map_Read(0);

    const void* readerB = static_cast<void*>(&g_arcs[0].inner.reader);
    static const Event exp[] = {
        {EV_STAGE, (intptr_t)&g_stageB, 0, 0},
        {EV_MAPAAR_CLOSE, (intptr_t)&g_mapAarObj, 0, 0},
        // NO EV_TEX_RELEASE entries (the list seam is unbound).
        {EV_ARC_CREATE, (intptr_t)kNamesD[0], 0, 0},
        {EV_PROGRESS, (intptr_t)readerB, 0, 0},  // ready
        {EV_TEX_COUNT, (intptr_t)readerB, 0, 0},
        {EV_PROGRESS, (intptr_t)readerB, 0, 0},
        {EV_TEX_CREATE, 0x101, 0, 0},
        {EV_TEX_70, (intptr_t)g_p0, 1, 0},
        // NO push (no emplace; no *end store — the list seam is unbound).
        {EV_TEX_COUNT, (intptr_t)readerB, 0, 0},  // idx 1 >= count 1
        {EV_ARC_CLOSE, (intptr_t)&g_arcs[0].inner, 0, 0},  // inner close
        // null name → FINAL slots → the load section runs normally.
        {EV_SPRINTF, (intptr_t)g_strrBuf, 0, 0},
        {EV_MAPFILE, 0x1111, 0, 0},
        {EV_CD, 0x1111, 0x1ed9a9, 1},
        {EV_GETID, 0, 0, 0},
        {EV_ANIMFILE, 0x2222, 0, 0},
        {EV_SPRINTF, (intptr_t)g_strrBuf, 0, 0},
        {EV_CD, 0x2222, 0x1ed9a9, 1},
        {EV_GETID, 0, 0, 0},
        {EV_CHECK, 0, 0, 0},
    };
    checkEvents(exp, 19, "neg2: event order (no release / no push)");
    CHECK(g_orphanArr[0] == static_cast<void*>(&g_relObj[0]) &&
              g_orphanArr[1] == static_cast<void*>(&g_relObj[1]),
          "neg2: the orphan list memory untouched");
    CHECK(g_currentStage == static_cast<void*>(&g_stageB),
          "neg2: CurrentStage still stored");
    CHECK(g_mapAar == static_cast<void*>(&g_mapAarObj),
          "neg2: MapAar (the ready archive does not trigger the leftover store)");
    CHECK(g_readCheck == 2, "neg2: the load section completed");
    mapread_detail::p_mapTexList = &g_texList;  // rebind
    std::printf("%s neg-list-unbound\n", failures == before ? "PASS" : "FAIL");
}

int main() {
    namespace mr = mapread_detail;
    // Bind EVERY function seam to a recording fixture:
    mr::bindGetReadStageDataAddr(f_stageAddr);
    mr::bindMapAarClose(f_mapAarClose);
    mr::bindTexRelease(f_texRelease);
    mr::bindALArchiveCreateTry(f_arcCreate);
    mr::bindArchiveOpen(f_arcOpen);
    mr::bindArchiveClose(f_arcClose);
    mr::bindReaderGetProgress(f_progress);
    mr::bindReaderTexCount(f_texCount);
    mr::bindALTextureCreateTry(f_texCreate);
    mr::bindTexWrapperOpen(f_texOpen);
    mr::bindTexInner0x70(f_tex70);
    mr::bindEmplaceBackAux(f_emplace);
    mr::bindSprintf(f_sprintf);
    mr::bindCdBuffLoadFileFast(f_cdFast);
    mr::bindCdBuffLoadFileFinal(f_cdFinal);
    mr::bindGetStageMapDatFile(f_mapFile);
    mr::bindGetStageAnimDatFile(f_animFile);
    mr::bindCdGetQueueID(f_getid);
    mr::bindCheckSpecialModel(f_check);
    // Bind every state-block slot seam to a fixture word:
    mr::p_readCheck = &g_readCheck;
    mr::p_readMapData = &g_readMapData;
    mr::p_readAnimData = &g_readAnimData;
    mr::p_readAnimDataNext = &g_readAnimDataNext;
    mr::p_readMapDataNext = &g_readMapDataNext;
    mr::p_readAnimDataP = &g_readAnimDataP;
    mr::p_readMapDataP = &g_readMapDataP;
    mr::p_mapDataID = &g_mapDataID;
    mr::p_animDataID = &g_animDataID;
    mr::p_currentStage = &g_currentStage;
    mr::p_mapAar = &g_mapAar;
    mr::p_mapTexList = &g_texList;
    mr::p_cdBuffLoadFile = &g_cdSlot;
    mr::p_strr = &g_strr;

    // The checker must discriminate: a corrupted expectation fails.
    g_evN = 2;
    g_ev[0] = {EV_STAGE, 0, 0, 0};
    g_ev[1] = {EV_CHECK, 0, 0, 0};
    static const Event bad[] = {{EV_STAGE, 0, 0, 0}, {EV_CHECK, 0, 0, 5}};
    CHECK(!eventsMatch(bad, 2), "checker: corrupted expectation rejected");
    g_evN = 0;

    scenarioFast();
    scenarioFinal();
    scenarioStageChange();
    scenarioAnimAbsent();
    negCdUnbound();
    negListUnbound();

    if (failures == 0) std::printf("PASS map_read: all checks\n");
    else std::printf("map_read: %d FAILURES\n", failures);
    return failures == 0 ? 0 : 1;
}
