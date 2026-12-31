// Locks the Map_Change (0x1ee195) port against the 151-instruction
// disassembly (src/graphics/map_change.h carries the full annotated listing).
//
// Map_Change: Map_Free(0); 10x ALYield (*0x733458); getReadStageDataAddr()
// vs CurrentStage (0x6d8b28) — on a CHANGE, walk the stage row's +0x4c
// archive-name list: per name ALArchiveImp::CreateTry, (wrapper->vtbl[0] iff
// readerRec null), reader->vtbl[0x38](reader, 0) progress — the gate is the
// bitwise (progress & 0xff000000) == 0x40000000 — READY: texIdx = 0, texture
// loop (count = reader->vtbl[0x40]; while texIdx < count: texID =
// reader->vtbl[0x38](reader, texIdx) & 0x00ffffff, ALTextureImp::CreateTry,
// (texW->vtbl[0] iff tex null), imp = [tex+4], imp->vtbl[0x70](imp, 1),
// MapTexList end==cap ? emplace : (*end = tex iff end, end += 1 elem)), then
// readerRec->vtbl[0x8](rec, count); UNREADY: MapAar = rec, next name. The
// tail ALWAYS runs: trEvDeleteEventTable, trStDeleteMainStationTable,
// freeTaikouList, GetStageMapDatFile + CdGetFileSize + Xcalloc(size,
// "8 MAPDAT", 0) + ReadMapData = buf + GetStageMapDatFile + CdGetFileSize
// (RE-FETCH) + memcpy(buf, ReadMapData_Next, size); iff
// GetStageAnimDatFile() != -1: CdGetFileSize + Xcalloc(size, "8 ANIMDAT", 0)
// + ReadAnimData = buf + CdGetFileSize (RE-FETCH) + memcpy(buf,
// ReadAnimData_Next, size); ReadMapDataP = &ReadMapData_Next;
// ReadAnimDataP = &ReadAnimData_Next; XfreeN(&ReadMapData_Next) [direct];
// XfreeN(ReadAnimDataP) [via the slot]; MapDataID = AnimDataID = 0;
// setMapData().
//
// The test drives five cases and locks the FULL call sequence (tag + exact
// arguments, in the original's order) plus the end state of the 0x6d8b00
// mirror block:
//   (a) stage CHANGED — the full walk: arcA progress-NOT-ready (exercises the
//       archive init vtbl[0] + the MapAar park + next-name advance), arcB
//       READY with 2 textures (raw texID 0xFF000021 with the TOP BYTE CLEARED
//       by the bic; the first texture needs the lazy-load vtbl[0]; both take
//       the direct-store branch), arcC READY with 1 texture (end == capacity
//       → the _M_emplace_back_aux branch), then the data-copy tail with the
//       anim file present.
//   (b) stage UNCHANGED — the walk is skipped entirely (straight to the tail);
//       MapAar + the MapTexList triple are untouched.
//   (c) anim file ABSENT (GetStageAnimDatFile() == -1) — the anim CdGetFileSize
//       / Xcalloc / memcpy are skipped; ReadAnimData untouched.
//   (d) NEGATIVE CONTROL: the ALYield slot seam UNBOUND — the 10 calls are
//       skipped (0 yields), everything else identical to (b).
//   (e) NEGATIVE CONTROL: GetStageMapDatFile() returns absent (-1) — size 0,
//       Xcalloc(0) → null, memcpy size 0 (no data movement); ReadMapData =
//       null; the anim path is unaffected.
//
// The Xcalloc name strings are locked byte-for-byte ("8 MAPDAT" /
// "8 ANIMDAT" — verified hexdumps at 0x42c54c / 0x42c558), and setMapData()
// is locked as the final event of every case.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "graphics/map_change.h"
using namespace dgf;
namespace mcd = mapchange_detail;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// ── The event log (every observable call, in the original's order) ──────────
enum {
    E_MapFree = 1, E_Alyield, E_GetStageAddr, E_ArchCreate, E_ArchInit,
    E_Progress, E_Count, E_TexID, E_TexCreate, E_TexInit, E_Imp70, E_Emplace,
    E_Rec8, E_TrEv, E_TrSt, E_Taikou, E_GetMapFile, E_GetAnimFile, E_CdSize,
    E_Xcalloc, E_Memcpy, E_XfreeN, E_SetMapData
};
struct Ev {
    int         tag;
    uint32_t    a;      // MapFree arg / texIdx / texID / size / count / fileID
    uint32_t    b;      // raw texID return / align / size return / src (via q)
    const void* p;      // wrapper / reader / rec / imp / vec / slot / dst / buf
    const void* q;      // tex value (emplace) / src (memcpy)
    const char* s;      // archive name / Xcalloc format name
};
static Ev  g_log[512];
static int g_logN = 0;
static void logEv(int tag, uint32_t a = 0, uint32_t b = 0,
                  const void* p = nullptr, const void* q = nullptr,
                  const char* s = nullptr) {
    if (g_logN < 512) g_log[g_logN] = {tag, a, b, p, q, s};
    ++g_logN;
}

struct Exp {
    int         tag;
    uint32_t    a = 0, b = 0;
    const void* p = nullptr, *q = nullptr;
    const char* s = nullptr;
};
static void checkSeq(const char* phase, const Exp* exp, int nExp) {
    if (g_logN != nExp) {
        std::printf("FAIL %s: event count %d != %d\n", phase, g_logN, nExp);
        ++failures;
        return;
    }
    for (int i = 0; i < nExp; ++i) {
        const Ev& g = g_log[i];
        const Exp& e = exp[i];
        const bool ok = (g.tag == e.tag) && (g.a == e.a) && (g.b == e.b) &&
                        (g.p == e.p) && (g.q == e.q) &&
                        (std::strcmp(g.s ? g.s : "", e.s ? e.s : "") == 0);
        if (!ok) {
            std::printf("FAIL %s event %d:\n"
                        "  got  [%d a=0x%x b=0x%x p=%p q=%p s=%s]\n"
                        "  want [%d a=0x%x b=0x%x p=%p q=%p s=%s]\n",
                        phase, i, g.tag, g.a, g.b, g.p, g.q,
                        g.s ? g.s : "(null)", e.tag, e.a, e.b, e.p, e.q,
                        e.s ? e.s : "(null)");
            ++failures;
            return;
        }
    }
}

// ── The 0x6d8b00 mirror block (fixture storage for the global seams) ────────
static void*    g_readMapData      = nullptr;  // 0x6d8b08
static void*    g_readAnimData     = nullptr;  // 0x6d8b0c
static void*    g_readAnimDataNext = nullptr;  // 0x6d8b10
static void*    g_readMapDataNext  = nullptr;  // 0x6d8b14
static void*    g_readAnimDataP    = nullptr;  // 0x6d8b18
static void*    g_readMapDataP     = nullptr;  // 0x6d8b1c
static uint32_t g_mapDataID        = 0;        // 0x6d8b20
static uint32_t g_animDataID       = 0;        // 0x6d8b24
static void*    g_currentStage     = nullptr;  // 0x6d8b28 (stage row pointer)
static void*    g_mapAar           = nullptr;  // 0x6d8b2c (parked readerRec)
static mcd::MapTexList g_mapTexList = {nullptr, nullptr, nullptr};  // 0x6d8b30

// The ALYield global fn-ptr slot (the 0x733458 mirror).
static void (*g_alyieldSlot)() = nullptr;
static int  g_yieldN = 0;

// The MapTexList element storage (host void* elements; the original's
// 4-byte element advance is one host element).
static void* g_texSlotArr[4];

// The data buffers (the _Next sources carry a pattern; the fresh buffers are
// zeroed by the Xcalloc fixture and verified equal to the sources after).
static uint8_t g_mapNextBuf[0x111], g_animNextBuf[0x222];
static uint8_t g_mapFreshBuf[0x111], g_animFreshBuf[0x222];
static uint8_t g_oldMapBuf[4], g_oldAnimBuf[4];  // pre-call sentinels
static void fillPattern(uint8_t* buf, size_t n, uint8_t salt) {
    for (size_t i = 0; i < n; ++i) buf[i] = static_cast<uint8_t>(i + salt);
}
static bool matchesPattern(const uint8_t* buf, size_t n, uint8_t salt) {
    for (size_t i = 0; i < n; ++i)
        if (buf[i] != static_cast<uint8_t>(i + salt)) return false;
    return true;
}

// ── The stage rows (getReadStageDataAddr / CurrentStage) ────────────────────
static const char* g_names[4] = {"arcA", "arcB", "arcC", nullptr};
static mcd::ReadStageData g_stageNew = {g_names};
static mcd::ReadStageData g_stageCur = {nullptr};
static mcd::ReadStageData* g_stageRet = nullptr;
static mcd::ReadStageData* f_stageAddr() {
    logEv(E_GetStageAddr, 0, 0, g_stageRet);
    return g_stageRet;
}

// ── The archive fixtures (3: arcA not-ready, arcB ready 2 tex, arcC ready 1) ─
struct ArchFix {
    const char*                       name;
    mcd::ALArchiveWrapper             wrapper;
    mcd::ALArchiveReaderRec           rec;
    mcd::ALArchiveReader              reader;
    uint32_t progress;   // reader->vtbl[0x38](reader, 0) return (first call)
    uint32_t texCount;   // reader->vtbl[0x40](reader) return
    uint32_t texIDs[4];  // reader->vtbl[0x38](reader, i) raw returns
    bool     sawProgress;  // vtbl[0x38] is ONE slot: the first (reader, 0)
                           // call is the progress poll, later (reader, 0)
                           // calls are texID 0 (the original disambiguates
                           // by phase, not by argument)
};
static ArchFix g_arch[3];

static ArchFix* archOfWrapper(const void* w) {
    for (auto& f : g_arch) if (&f.wrapper == w) return &f;
    return nullptr;
}
static ArchFix* archOfRec(const void* r) {
    for (auto& f : g_arch) if (&f.rec == r) return &f;
    return nullptr;
}
static ArchFix* archOfReader(const void* r) {
    for (auto& f : g_arch) if (&f.reader == r) return &f;
    return nullptr;
}

// The fixture vtables (shared across archives; the dispatch is by `this`
// identity). The slots: wrapper vtbl[0]; rec vtbl[0x8/4=2]; reader vtbl[0x38/4=14]
// (progress/texID) and vtbl[0x40/4=16] (count).
static const void* g_vtblWrapper[1] = {nullptr};
static const void* g_vtblRec[3]     = {nullptr, nullptr, nullptr};
static const void* g_vtblReader[17] = {};

static void f_archInit(void* w) {
    ArchFix* f = archOfWrapper(w);
    logEv(E_ArchInit, 0, 0, w);
    if (f && f->wrapper.readerRec == nullptr) f->wrapper.readerRec = &f->rec;
}
static uint32_t f_reader14(mcd::ALArchiveReader* r, uint32_t arg) {
    ArchFix* f = archOfReader(r);
    if (f == nullptr) return 0;
    if (arg == 0 && !f->sawProgress) {
        // The FIRST (reader, 0) call is the progress poll (0x1ee1ec/1f2).
        f->sawProgress = true;
        logEv(E_Progress, 0, 0, r);
        return f->progress;
    }
    // Later calls: texture ids, texID 0 included (0x1ee23c/244, r1 = texIdx).
    logEv(E_TexID, arg, f->texIDs[arg], r);
    return f->texIDs[arg];
}
static uint32_t f_reader16(mcd::ALArchiveReader* r) {
    ArchFix* f = archOfReader(r);
    logEv(E_Count, 0, 0, r);
    return f ? f->texCount : 0;
}
static void f_rec8(mcd::ALArchiveReaderRec* rc, uint32_t count) {
    logEv(E_Rec8, count, 0, rc);
}
static mcd::ALArchiveWrapper* f_archCreateTry(const char* name) {
    logEv(E_ArchCreate, 0, 0, nullptr, nullptr, name);
    for (auto& f : g_arch)
        if (f.name && std::strcmp(f.name, name) == 0) return &f.wrapper;
    return nullptr;
}

// ── The texture fixtures (TexResult / ALTexture / ALTextureImp, al_texture.h) ─
struct TexFix {
    gfx::al::TexResult   result;  // vtable + texture (the +0x40 T0)
    gfx::al::ALTexture   tex;     // vtable + imp (the +4 imp)
    gfx::al::ALTextureImp imp;    // vtable + id + flagByte
    uint32_t id;
};
static TexFix g_tex[3];

static const void* g_vtblTexResult[1] = {nullptr};
static const void* g_vtblImp[29]      = {};

static void f_texInit(void* w) {
    for (auto& t : g_tex) {
        if (&t.result == w) {
            logEv(E_TexInit, 0, 0, w);
            t.result.texture = &t.tex;  // the lazy load completes
            return;
        }
    }
    logEv(E_TexInit, 0, 0, w);
}
static void f_imp70(gfx::al::ALTextureImp* imp, uint32_t v) {
    logEv(E_Imp70, v, 0, imp);
}
static gfx::al::TexResult* f_texCreateTry(uint32_t id) {
    logEv(E_TexCreate, id);
    for (auto& t : g_tex)
        if (t.id == id) return &t.result;
    return nullptr;
}
static gfx::al::TexResult* texResultFor(uint32_t id) {
    for (auto& t : g_tex)
        if (t.id == id) return &t.result;
    return nullptr;
}

// ── The tail fixtures ────────────────────────────────────────────────────────
static int32_t g_mapFileRet = 0, g_animFileRet = 0;
static uint32_t g_sizeMap = 0, g_sizeAnim = 0;

static int32_t f_getMapFile() { logEv(E_GetMapFile, (uint32_t)g_mapFileRet); return g_mapFileRet; }
static int32_t f_getAnimFile() { logEv(E_GetAnimFile, (uint32_t)g_animFileRet); return g_animFileRet; }
static uint32_t f_cdSize(int32_t id) {
    uint32_t sz = 0;
    if (id >= 0) {
        if (id == g_mapFileRet) sz = g_sizeMap;
        else if (id == g_animFileRet) sz = g_sizeAnim;
    }
    logEv(E_CdSize, (uint32_t)id, sz);
    return sz;
}
static void* f_xcalloc(uint32_t size, const char* name, int32_t align) {
    void* buf = nullptr;
    if (size != 0) {
        if (name && std::strcmp(name, "8 MAPDAT") == 0) buf = g_mapFreshBuf;
        else if (name && std::strcmp(name, "8 ANIMDAT") == 0)
            buf = g_animFreshBuf;
    }
    logEv(E_Xcalloc, size, (uint32_t)align, buf, nullptr, name);
    return buf;
}
static void* f_memcpy(void* d, const void* s, uint32_t n) {
    logEv(E_Memcpy, n, 0, d, s);
    if (d && s && n != 0) std::memcpy(d, s, n);
    return d;
}
static void f_xfreeN(void** p) {
    logEv(E_XfreeN, 0, 0, p);
    if (p && *p) *p = nullptr;  // the real XfreeN frees + nulls (map_free.h)
}
static void f_trEv()     { logEv(E_TrEv); }
static void f_trSt()     { logEv(E_TrSt); }
static void f_taikou()   { logEv(E_Taikou); }
static void f_setMapData() { logEv(E_SetMapData); }
static void f_mapFree(int p) { logEv(E_MapFree, (uint32_t)p); }
static void f_yield() { logEv(E_Alyield); ++g_yieldN; }

// The emplace_back seam fixture (r0 = the vector address, r1 = &local_tex).
struct EmplaceRec { mcd::MapTexList* vec; void* texAddr; void* texVal; };
static EmplaceRec g_em[4];
static int g_emN = 0;
static void f_emplace(mcd::MapTexList* vec, void* texAddr) {
    void* val = texAddr ? *static_cast<void**>(texAddr) : nullptr;
    logEv(E_Emplace, 0, 0, vec, val);
    if (g_emN < 4) g_em[g_emN] = {vec, texAddr, val};
    ++g_emN;
}

// ── Bind / reset machinery ──────────────────────────────────────────────────
static void bindAll() {
    mcd::bindMapFree(f_mapFree);
    mcd::bindAlyield(&g_alyieldSlot);
    g_alyieldSlot = f_yield;
    mcd::bindGetReadStageDataAddr(f_stageAddr);
    mcd::bindALArchiveCreateTry(f_archCreateTry);
    mcd::bindALTextureCreateTry(f_texCreateTry);
    mcd::bindEmplaceBack(f_emplace);
    mcd::bindTrEvDeleteEventTable(f_trEv);
    mcd::bindTrStDeleteMainStationTable(f_trSt);
    mcd::bindFreeTaikouList(f_taikou);
    mcd::bindGetStageMapDatFile(f_getMapFile);
    mcd::bindGetStageAnimDatFile(f_getAnimFile);
    mcd::bindCdGetFileSize(f_cdSize);
    mcd::bindXcalloc(f_xcalloc);
    mcd::bindMemCpy(f_memcpy);
    mcd::bindXfreeN(f_xfreeN);
    mcd::bindSetMapData(f_setMapData);
    mcd::p_readMapData      = &g_readMapData;
    mcd::p_readAnimData     = &g_readAnimData;
    mcd::p_readAnimDataNext = &g_readAnimDataNext;
    mcd::p_readMapDataNext  = &g_readMapDataNext;
    mcd::p_readAnimDataP    = &g_readAnimDataP;
    mcd::p_readMapDataP     = &g_readMapDataP;
    mcd::p_mapDataID        = &g_mapDataID;
    mcd::p_animDataID       = &g_animDataID;
    mcd::p_currentStage     = &g_currentStage;
    mcd::p_mapAar           = &g_mapAar;
    mcd::p_mapTexList       = &g_mapTexList;
}

static void initFixtures() {
    for (int i = 0; i < 3; ++i) {
        ArchFix& f = g_arch[i];
        f.name = g_names[i];
        f.wrapper.vtable = g_vtblWrapper;
        f.wrapper.readerRec = nullptr;   // per-case below
        f.rec.vtable = g_vtblRec;
        f.rec.reader = &f.reader;
        f.reader.vtable = g_vtblReader;
    }
    g_vtblWrapper[0] = reinterpret_cast<const void*>(&f_archInit);
    g_vtblRec[2]     = reinterpret_cast<const void*>(&f_rec8);
    g_vtblReader[14] = reinterpret_cast<const void*>(&f_reader14);
    g_vtblReader[16] = reinterpret_cast<const void*>(&f_reader16);
    for (int i = 0; i < 3; ++i) {
        TexFix& t = g_tex[i];
        t.result.vtable = g_vtblTexResult;
        t.result.texture = nullptr;      // per-case below (ready/not)
        t.tex.vtable = nullptr;          // the port never calls the T0's vtable
        t.tex.imp = &t.imp;
        t.imp.vtable = g_vtblImp;
        t.imp.id = 0;
        t.imp.flagByte = 0;
    }
    g_tex[0].id = 0x21;  // arcB tex 0 — needs the lazy load (texture null)
    g_tex[1].id = 0x42;  // arcB tex 1 — ready
    g_tex[2].id = 0x63;  // arcC tex 0 — ready
    g_vtblTexResult[0] = reinterpret_cast<const void*>(&f_texInit);
    g_vtblImp[28]      = reinterpret_cast<const void*>(&f_imp70);
}

static void resetState() {
    g_logN = 0;
    g_yieldN = 0;
    g_emN = 0;
    std::memset(g_texSlotArr, 0, sizeof(g_texSlotArr));
    std::memset(g_mapFreshBuf, 0, sizeof(g_mapFreshBuf));
    std::memset(g_animFreshBuf, 0, sizeof(g_animFreshBuf));
    fillPattern(g_mapNextBuf, sizeof(g_mapNextBuf), 0x11);
    fillPattern(g_animNextBuf, sizeof(g_animNextBuf), 0x22);
    g_readMapData      = g_oldMapBuf;
    g_readAnimData     = g_oldAnimBuf;
    g_readAnimDataNext = g_animNextBuf;
    g_readMapDataNext  = g_mapNextBuf;
    g_readAnimDataP    = nullptr;
    g_readMapDataP     = nullptr;
    g_mapDataID        = 0x77;
    g_animDataID       = 0x88;
    g_currentStage     = &g_stageCur;
    g_mapAar           = nullptr;
    g_mapTexList = {g_texSlotArr, g_texSlotArr, g_texSlotArr + 2};  // cap 2
    g_stageRet         = &g_stageNew;
    g_mapFileRet       = 0xA0;
    g_animFileRet      = 0xB0;
    g_sizeMap          = 0x111;
    g_sizeAnim         = 0x222;
    for (int i = 0; i < 3; ++i) g_arch[i].sawProgress = false;
    // arcA: progress NOT ready (0x3F800000 < the 0x40000000 exponent gate) and
    // readerRec null (exercises the archive init vtbl[0]).
    g_arch[0].progress = 0x3F800000u;
    g_arch[0].texCount = 0;
    g_arch[0].wrapper.readerRec = nullptr;
    // arcB: READY, 2 textures (the first raw texID carries the top byte —
    // the bic must clear it before CreateTry).
    g_arch[1].progress = 0x40000000u;
    g_arch[1].texCount = 2;
    g_arch[1].texIDs[0] = 0xFF000021u;
    g_arch[1].texIDs[1] = 0x00000042u;
    g_arch[1].wrapper.readerRec = &g_arch[1].rec;
    // arcC: READY, 1 texture (lands on end == capacity → the emplace branch).
    g_arch[2].progress = 0x40000000u;
    g_arch[2].texCount = 1;
    g_arch[2].texIDs[0] = 0x00000063u;
    g_arch[2].wrapper.readerRec = &g_arch[2].rec;
    // tex0 starts NOT ready (the +0x40 texture null → the vtbl[0] lazy load);
    // tex1/tex2 ready.
    g_tex[0].result.texture = nullptr;
    g_tex[1].result.texture = &g_tex[1].tex;
    g_tex[2].result.texture = &g_tex[2].tex;
}

// ── Case (a): stage CHANGED — the full walk + the full tail ─────────────────
static void caseStageChanged() {
    const char* phase = "stage-changed";
    resetState();
    impl_Map_Change();

    static const Exp exp[] = {
        {E_MapFree, 0},
        {E_Alyield}, {E_Alyield}, {E_Alyield}, {E_Alyield}, {E_Alyield},
        {E_Alyield}, {E_Alyield}, {E_Alyield}, {E_Alyield}, {E_Alyield},
        {E_GetStageAddr, 0, 0, &g_stageNew},
        {E_ArchCreate, 0, 0, nullptr, nullptr, "arcA"},
        {E_ArchInit, 0, 0, &g_arch[0].wrapper},
        {E_Progress, 0, 0, &g_arch[0].reader},
        {E_ArchCreate, 0, 0, nullptr, nullptr, "arcB"},
        {E_Progress, 0, 0, &g_arch[1].reader},
        {E_Count,    0, 0, &g_arch[1].reader},
        {E_TexID,    0, 0xFF000021u, &g_arch[1].reader},
        {E_TexCreate, 0x21},
        {E_TexInit,  0, 0, &g_tex[0].result},
        {E_Imp70,    1, 0, &g_tex[0].imp},
        {E_Count,    0, 0, &g_arch[1].reader},
        {E_TexID,    1, 0x00000042u, &g_arch[1].reader},
        {E_TexCreate, 0x42},
        {E_Imp70,    1, 0, &g_tex[1].imp},
        {E_Count,    0, 0, &g_arch[1].reader},
        {E_Rec8,     2, 0, &g_arch[1].rec},
        {E_ArchCreate, 0, 0, nullptr, nullptr, "arcC"},
        {E_Progress, 0, 0, &g_arch[2].reader},
        {E_Count,    0, 0, &g_arch[2].reader},
        {E_TexID,    0, 0x00000063u, &g_arch[2].reader},
        {E_TexCreate, 0x63},
        {E_Imp70,    1, 0, &g_tex[2].imp},
        {E_Emplace,  0, 0, &g_mapTexList, &g_tex[2].tex},
        {E_Count,    0, 0, &g_arch[2].reader},
        {E_Rec8,     1, 0, &g_arch[2].rec},
        {E_TrEv}, {E_TrSt}, {E_Taikou},
        {E_GetMapFile, 0xA0},
        {E_CdSize,     0xA0, 0x111},
        {E_Xcalloc,    0x111, 0, g_mapFreshBuf, nullptr, "8 MAPDAT"},
        {E_GetMapFile, 0xA0},
        {E_CdSize,     0xA0, 0x111},
        {E_Memcpy,     0x111, 0, g_mapFreshBuf, g_mapNextBuf},
        {E_GetAnimFile, 0xB0},
        {E_CdSize,      0xB0, 0x222},
        {E_Xcalloc,     0x222, 0, g_animFreshBuf, nullptr, "8 ANIMDAT"},
        {E_CdSize,      0xB0, 0x222},
        {E_Memcpy,      0x222, 0, g_animFreshBuf, g_animNextBuf},
        {E_XfreeN, 0, 0, &g_readMapDataNext},
        {E_XfreeN, 0, 0, &g_readAnimDataNext},
        {E_SetMapData},
    };
    checkSeq(phase, exp, (int)(sizeof(exp) / sizeof(exp[0])));

    // The 10 yields happened in a row at the top (events 1..10).
    CHECK(g_yieldN == 10, "stage-changed: 10 ALYield calls");
    // The walk's end state: MapAar parked on the NOT-ready record; the two
    // direct-store elements in place; end advanced to capacity; the emplace
    // carried the third texture (with the vector address + tex value).
    CHECK(g_mapAar == &g_arch[0].rec, "stage-changed: MapAar = parked rec");
    CHECK(g_texSlotArr[0] == &g_tex[0].tex, "stage-changed: elem0 = tex0");
    CHECK(g_texSlotArr[1] == &g_tex[1].tex, "stage-changed: elem1 = tex1");
    CHECK(g_mapTexList.end == g_texSlotArr + 2,
          "stage-changed: end advanced to capacity");
    CHECK(g_emN == 1, "stage-changed: one emplace");
    CHECK(g_em[0].vec == &g_mapTexList, "stage-changed: emplace vec arg");
    CHECK(g_em[0].texVal == &g_tex[2].tex, "stage-changed: emplace tex value");
    // The tail's end state: fresh buffers installed, the _Next handles
    // XfreeN'd (nulled by the fixture), the *P slots at the _Next words,
    // both IDs cleared, and the copies exact (pattern, full size).
    CHECK(g_readMapData == g_mapFreshBuf, "stage-changed: ReadMapData = map buf");
    CHECK(g_readAnimData == g_animFreshBuf, "stage-changed: ReadAnimData = anim buf");
    CHECK(g_readMapDataP == &g_readMapDataNext, "stage-changed: ReadMapDataP");
    CHECK(g_readAnimDataP == &g_readAnimDataNext, "stage-changed: ReadAnimDataP");
    CHECK(g_readMapDataNext == nullptr, "stage-changed: ReadMapData_Next freed");
    CHECK(g_readAnimDataNext == nullptr, "stage-changed: ReadAnimData_Next freed");
    CHECK(g_mapDataID == 0, "stage-changed: MapDataID cleared");
    CHECK(g_animDataID == 0, "stage-changed: AnimDataID cleared");
    CHECK(matchesPattern(g_mapFreshBuf, sizeof(g_mapFreshBuf), 0x11),
          "stage-changed: map copy exact (0x111 bytes)");
    CHECK(matchesPattern(g_animFreshBuf, sizeof(g_animFreshBuf), 0x22),
          "stage-changed: anim copy exact (0x222 bytes)");
}

// ── Case (b): stage UNCHANGED — straight to the tail ────────────────────────
static void caseStageUnchanged() {
    const char* phase = "stage-unchanged";
    resetState();
    g_currentStage = &g_stageNew;   // == g_stageRet → beq 0x1ee268 (the tail)
    g_mapAar = (void*)0x55555555u;  // sentinels the walk must NOT touch
    g_mapTexList = {(void*)0x1, (void*)0x2, (void*)0x3};
    impl_Map_Change();

    static const Exp exp[] = {
        {E_MapFree, 0},
        {E_Alyield}, {E_Alyield}, {E_Alyield}, {E_Alyield}, {E_Alyield},
        {E_Alyield}, {E_Alyield}, {E_Alyield}, {E_Alyield}, {E_Alyield},
        {E_GetStageAddr, 0, 0, &g_stageNew},
        {E_TrEv}, {E_TrSt}, {E_Taikou},
        {E_GetMapFile, 0xA0},
        {E_CdSize,     0xA0, 0x111},
        {E_Xcalloc,    0x111, 0, g_mapFreshBuf, nullptr, "8 MAPDAT"},
        {E_GetMapFile, 0xA0},
        {E_CdSize,     0xA0, 0x111},
        {E_Memcpy,     0x111, 0, g_mapFreshBuf, g_mapNextBuf},
        {E_GetAnimFile, 0xB0},
        {E_CdSize,      0xB0, 0x222},
        {E_Xcalloc,     0x222, 0, g_animFreshBuf, nullptr, "8 ANIMDAT"},
        {E_CdSize,      0xB0, 0x222},
        {E_Memcpy,      0x222, 0, g_animFreshBuf, g_animNextBuf},
        {E_XfreeN, 0, 0, &g_readMapDataNext},
        {E_XfreeN, 0, 0, &g_readAnimDataNext},
        {E_SetMapData},
    };
    checkSeq(phase, exp, (int)(sizeof(exp) / sizeof(exp[0])));

    CHECK(g_yieldN == 10, "stage-unchanged: 10 ALYield calls");
    CHECK(g_mapAar == (void*)0x55555555u, "stage-unchanged: MapAar untouched");
    CHECK(g_mapTexList.start == (void*)0x1 && g_mapTexList.end == (void*)0x2 &&
              g_mapTexList.cap == (void*)0x3,
          "stage-unchanged: MapTexList untouched");
    CHECK(g_emN == 0, "stage-unchanged: no emplace");
    CHECK(g_readMapData == g_mapFreshBuf, "stage-unchanged: ReadMapData set");
    CHECK(g_readAnimData == g_animFreshBuf, "stage-unchanged: ReadAnimData set");
}

// ── Case (c): anim file ABSENT — the anim block is skipped ──────────────────
static void caseAnimAbsent() {
    const char* phase = "anim-absent";
    resetState();
    g_animFileRet = -1;   // 0x1ee2ae/2b2: adds r3, r0, #1; beq → skip
    impl_Map_Change();

    static const Exp exp[] = {
        {E_MapFree, 0},
        {E_Alyield}, {E_Alyield}, {E_Alyield}, {E_Alyield}, {E_Alyield},
        {E_Alyield}, {E_Alyield}, {E_Alyield}, {E_Alyield}, {E_Alyield},
        {E_GetStageAddr, 0, 0, &g_stageNew},
        {E_ArchCreate, 0, 0, nullptr, nullptr, "arcA"},
        {E_ArchInit, 0, 0, &g_arch[0].wrapper},
        {E_Progress, 0, 0, &g_arch[0].reader},
        {E_ArchCreate, 0, 0, nullptr, nullptr, "arcB"},
        {E_Progress, 0, 0, &g_arch[1].reader},
        {E_Count,    0, 0, &g_arch[1].reader},
        {E_TexID,    0, 0xFF000021u, &g_arch[1].reader},
        {E_TexCreate, 0x21},
        {E_TexInit,  0, 0, &g_tex[0].result},
        {E_Imp70,    1, 0, &g_tex[0].imp},
        {E_Count,    0, 0, &g_arch[1].reader},
        {E_TexID,    1, 0x00000042u, &g_arch[1].reader},
        {E_TexCreate, 0x42},
        {E_Imp70,    1, 0, &g_tex[1].imp},
        {E_Count,    0, 0, &g_arch[1].reader},
        {E_Rec8,     2, 0, &g_arch[1].rec},
        {E_ArchCreate, 0, 0, nullptr, nullptr, "arcC"},
        {E_Progress, 0, 0, &g_arch[2].reader},
        {E_Count,    0, 0, &g_arch[2].reader},
        {E_TexID,    0, 0x00000063u, &g_arch[2].reader},
        {E_TexCreate, 0x63},
        {E_Imp70,    1, 0, &g_tex[2].imp},
        {E_Emplace,  0, 0, &g_mapTexList, &g_tex[2].tex},
        {E_Count,    0, 0, &g_arch[2].reader},
        {E_Rec8,     1, 0, &g_arch[2].rec},
        {E_TrEv}, {E_TrSt}, {E_Taikou},
        {E_GetMapFile, 0xA0},
        {E_CdSize,     0xA0, 0x111},
        {E_Xcalloc,    0x111, 0, g_mapFreshBuf, nullptr, "8 MAPDAT"},
        {E_GetMapFile, 0xA0},
        {E_CdSize,     0xA0, 0x111},
        {E_Memcpy,     0x111, 0, g_mapFreshBuf, g_mapNextBuf},
        {E_GetAnimFile, 0xFFFFFFFFu},
        {E_XfreeN, 0, 0, &g_readMapDataNext},
        {E_XfreeN, 0, 0, &g_readAnimDataNext},
        {E_SetMapData},
    };
    checkSeq(phase, exp, (int)(sizeof(exp) / sizeof(exp[0])));

    // The anim file id was fetched (the gate reads it) but the anim
    // CdGetFileSize / Xcalloc / memcpy never ran: ReadAnimData keeps its
    // sentinel, the anim fresh buffer stays zeroed, and the _Next anim source
    // is intact until XfreeN.
    CHECK(g_readAnimData == g_oldAnimBuf, "anim-absent: ReadAnimData untouched");
    bool animFreshAllZero = true;
    for (size_t i = 0; i < sizeof(g_animFreshBuf); ++i)
        if (g_animFreshBuf[i] != 0) { animFreshAllZero = false; break; }
    CHECK(animFreshAllZero, "anim-absent: anim fresh buffer unallocated");
    CHECK(g_readAnimDataNext == nullptr, "anim-absent: anim _Next still freed");
    CHECK(g_readMapData == g_mapFreshBuf, "anim-absent: map path ran");
    CHECK(matchesPattern(g_mapFreshBuf, sizeof(g_mapFreshBuf), 0x11),
          "anim-absent: map copy exact");
}

// ── Case (d): NEGATIVE — the ALYield slot seam UNBOUND ──────────────────────
static void caseAlyieldUnbound() {
    const char* phase = "alyield-unbound";
    resetState();
    g_currentStage = &g_stageNew;   // stage unchanged (the shorter tail)
    mcd::p_alyield = nullptr;       // the 0x733458 seam unbound → 0 yields
    impl_Map_Change();

    static const Exp exp[] = {
        {E_MapFree, 0},
        {E_GetStageAddr, 0, 0, &g_stageNew},
        {E_TrEv}, {E_TrSt}, {E_Taikou},
        {E_GetMapFile, 0xA0},
        {E_CdSize,     0xA0, 0x111},
        {E_Xcalloc,    0x111, 0, g_mapFreshBuf, nullptr, "8 MAPDAT"},
        {E_GetMapFile, 0xA0},
        {E_CdSize,     0xA0, 0x111},
        {E_Memcpy,     0x111, 0, g_mapFreshBuf, g_mapNextBuf},
        {E_GetAnimFile, 0xB0},
        {E_CdSize,      0xB0, 0x222},
        {E_Xcalloc,     0x222, 0, g_animFreshBuf, nullptr, "8 ANIMDAT"},
        {E_CdSize,      0xB0, 0x222},
        {E_Memcpy,      0x222, 0, g_animFreshBuf, g_animNextBuf},
        {E_XfreeN, 0, 0, &g_readMapDataNext},
        {E_XfreeN, 0, 0, &g_readAnimDataNext},
        {E_SetMapData},
    };
    checkSeq(phase, exp, (int)(sizeof(exp) / sizeof(exp[0])));
    CHECK(g_yieldN == 0, "alyield-unbound: zero ALYield calls");
    CHECK(g_alyieldSlot == f_yield, "alyield-unbound: slot still set");
    // The rest of the function is unaffected by the unbound yields.
    CHECK(g_readMapData == g_mapFreshBuf, "alyield-unbound: tail ran");
    CHECK(g_readAnimData == g_animFreshBuf, "alyield-unbound: anim ran");
    mcd::p_alyield = &g_alyieldSlot;  // rebind for the next case
}

// ── Case (e): NEGATIVE — GetStageMapDatFile() returns absent (-1) ───────────
static void caseMapFileAbsent() {
    const char* phase = "mapfile-absent";
    resetState();
    g_currentStage = &g_stageNew;   // stage unchanged (the shorter tail)
    g_mapFileRet = -1;              // absent → size 0 → Xcalloc null, no copy
    impl_Map_Change();

    static const Exp exp[] = {
        {E_MapFree, 0},
        {E_Alyield}, {E_Alyield}, {E_Alyield}, {E_Alyield}, {E_Alyield},
        {E_Alyield}, {E_Alyield}, {E_Alyield}, {E_Alyield}, {E_Alyield},
        {E_GetStageAddr, 0, 0, &g_stageNew},
        {E_TrEv}, {E_TrSt}, {E_Taikou},
        {E_GetMapFile, 0xFFFFFFFFu},
        {E_CdSize,     0xFFFFFFFFu, 0},
        {E_Xcalloc,    0, 0, nullptr, nullptr, "8 MAPDAT"},
        {E_GetMapFile, 0xFFFFFFFFu},
        {E_CdSize,     0xFFFFFFFFu, 0},
        {E_Memcpy,     0, 0, nullptr, g_mapNextBuf},
        {E_GetAnimFile, 0xB0},
        {E_CdSize,      0xB0, 0x222},
        {E_Xcalloc,     0x222, 0, g_animFreshBuf, nullptr, "8 ANIMDAT"},
        {E_CdSize,      0xB0, 0x222},
        {E_Memcpy,      0x222, 0, g_animFreshBuf, g_animNextBuf},
        {E_XfreeN, 0, 0, &g_readMapDataNext},
        {E_XfreeN, 0, 0, &g_readAnimDataNext},
        {E_SetMapData},
    };
    checkSeq(phase, exp, (int)(sizeof(exp) / sizeof(exp[0])));

    // Nothing observable on the map side: no allocation (null stored), no
    // data movement (the source pattern is intact); the anim side is
    // unaffected.
    CHECK(g_readMapData == nullptr, "mapfile-absent: ReadMapData = null");
    CHECK(matchesPattern(g_mapNextBuf, sizeof(g_mapNextBuf), 0x11),
          "mapfile-absent: map source intact");
    bool mapFreshAllZero = true;
    for (size_t i = 0; i < sizeof(g_mapFreshBuf); ++i)
        if (g_mapFreshBuf[i] != 0) { mapFreshAllZero = false; break; }
    CHECK(mapFreshAllZero, "mapfile-absent: map fresh buffer unallocated");
    CHECK(g_readAnimData == g_animFreshBuf, "mapfile-absent: anim path ran");
    CHECK(matchesPattern(g_animFreshBuf, sizeof(g_animFreshBuf), 0x22),
          "mapfile-absent: anim copy exact");
}

int main() {
    initFixtures();
    bindAll();

    caseStageChanged();
    caseStageUnchanged();
    caseAnimAbsent();
    caseAlyieldUnbound();
    caseMapFileAbsent();

    if (failures == 0)
        std::printf("map_change: all checks passed\n");
    return failures ? 1 : 0;
}
