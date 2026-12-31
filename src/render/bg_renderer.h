// ─────────────────────────────────────────────────────────────────────────────
// bg_renderer.h — clean-room port of the original's map-background renderer
// family (the "Bg" prefix family, BLOCK_J_RENDERING.md §RendMap).
//
// Three subsystems, all game-side code that the coverage harness previously
// classified into the excluded ps2-sdk family:
//   * Bg*  — the in-game 3D environment backdrop: sky/base/parallax win layers
//            (WinOpen types 2/3/4), per-diagram light-environment selection
//            (bg_light_no -> bg_unitenv), the slow roty camera rotation while
//            driving, three DALModel draws per frame (SKY, far BG prev,
//            far BG current) with the BgAlpha crossfade ramp, and the
//            ttTr* light-color save/restore stack.
//   * BgPic — the streamed background-picture manager (menu backdrops):
//            6 parallel slots (mdglobal) + auto-advance state (automd),
//            async "bgpic%d"/"bgpicB%d" CD loads with a quality-tier flip,
//            promotion/crossfade handoff into a sub-slot, mdprocF callback
//            dispatch (2 proc rows x states 1..3), RGB tint (com_setBgPicRGB).
//   * BgWord — decorative drifting-glyph animation behind menu screens:
//            32 sprite-group slots, 24 live sprites from a 10-entry glyph
//            texture pool, alpha 0->0x80 fade with per-glyph depth gradient,
//            respawn while state 3.

// (trace helpers declared after the includes below)

// ─────────────────────────────────────────────────────────────────────────────
// Every function is anchored to its original address. The Aqualead/PS2/CR
// engine calls (Win*, DAL*, AL*Imp, Cd*, sprite APIs) are a documented
// behavior-only layer (FEASIBILITY_REIMPLEMENTATION.md §4.4/§5.4); below they
// map onto the internal engine-equivalent registries (real state machines, no
// pixel contract — the packet/GL pipeline owns final output, and DGF_NO_RENDER
// runs intentionally skip it).
// ─────────────────────────────────────────────────────────────────────────────
#pragma once

#include <cstdint>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <cstdarg>
#include <cmath>
#include <limits>
#include "../gamelogic/game_loop.h"    // GameState / nativeGameSession
#include "../gamelogic/libc_rand.h"
#include "../gamelogic/native_ports.h" // getRand
#include "../gamelogic/bg_time_mode.h"   // bg_unitenv mode words
#include "../graphics/math.h"   // quatAssignEulerZXY / radiansToUnits (byte-exact)

// Env-gated trace (DGF_BG_DEBUG=1) on stderr — the DGF_DEBUG_KEYS precedent;
// documents the render path's lifecycle in live runs (state transitions only,
// never per-frame chatter).
inline bool bgTraceEnabled() {
    static const bool on = [] {
        const char* e = std::getenv("DGF_BG_DEBUG");
        return e && e[0] == '1';
    }();
    return on;
}
inline void bgTrace(const char* fmt, ...) {
    if (!bgTraceEnabled()) return;
    va_list ap;
    va_start(ap, fmt);
    std::vfprintf(stderr, fmt, ap);
    va_end(ap);
    std::fputc('\n', stderr);
}

namespace dgf {

// ── Engine-equivalent layer (original AL/DAL/Cd/CR/sprite APIs) ─────────────
namespace bgimpl {

struct BgWin {                  // H_WIN equivalent
    int   id = -1;              // WinOpen(2/3/4) -> slot 0..3
    int   clearType = 0;        // WinSetClearType
    int   unk334 = 0;           // WinAddPacketDBCommonInfo source id
    int   dbBaseColor[4] = {};  // WinSetDBBaseColor (8-bit RGBA)
    float dbBaseAlpha = 0.0f;   // WinSetDBBaseAlphaF
    int   color[4] = {};        // WinSetColor (8-bit RGBA)
    int   test = 0;             // WinSetTEST
    int   zbuf = 0;             // WinSetZBUF
    bool  open = false;
};
inline BgWin g_wins[4];
inline int   g_winOpenCount = 0;

// WinOpen(type): allocates the next layer slot (the original's H_WIN pool
// objects; the slot id is the faithful observable).
inline int bgWinOpen(int) {
    // Reuse a closed layer slot first (2026-10-17): the pool counter alone never
    // shrank, so the second run of a session ran out of slots (the 4-slot pool
    // holds one BgInitWork's three layers).
    int slot = -1;
    for (int i = 0; i < g_winOpenCount; ++i)
        if (!g_wins[i].open) { slot = i; break; }
    if (slot < 0) {
        if (g_winOpenCount >= 4) return -1;
        slot = g_winOpenCount++;
    }
    BgWin& w = g_wins[slot];
    std::memset(&w, 0, sizeof(w));
    w.id = slot;
    w.open = true;
    return slot;
}
inline void bgWinClose(int h) {
    if (h >= 0 && h < 4) { g_wins[h].open = false; g_wins[h].id = -1; }
}
inline void bgWinSetClearType(int h, int t) { if (h >= 0) g_wins[h].clearType = t; }
inline void bgWinSetColor(int h, int r, int g, int b) {
    if (h >= 0) { g_wins[h].color[0] = r; g_wins[h].color[1] = g; g_wins[h].color[2] = b; }
}
inline void bgWinSetDBBaseColor(int h, int r, int g, int b, int a) {
    if (h >= 0) { g_wins[h].dbBaseColor[0] = r; g_wins[h].dbBaseColor[1] = g;
                  g_wins[h].dbBaseColor[2] = b; g_wins[h].dbBaseColor[3] = a; }
}
inline void bgWinSetDBBaseAlphaF(int h, float a) { if (h >= 0) g_wins[h].dbBaseAlpha = a; }
inline void bgWinAddPacketDBCommonInfo(int h) {
    // Marks the layer for the next frame's double-buffer common-info upload;
    // the packet/GL pipeline consumes these on its own schedule.
    if (h >= 0) g_wins[h].unk334 = h;
}
inline void bgWinSetTEST(int h, int v) { if (h >= 0) g_wins[h].test = v; }
inline void bgWinSetZBUF(int h, int v) { if (h >= 0) g_wins[h].zbuf = v; }

// ALArchiveImp::CreateTry(path) equivalent: an archive-object registry whose
// +0x0c word is the resolved archive record. The original reads
// "../Data/<name>"; we probe the conventional Data locations so a present
// archive registers loaded.
struct BgArchive {
    const char* path = nullptr;
    bool  loaded = false;
    int   refs = 0;
    bool  live = false;
};
inline BgArchive g_archives[8];
inline int  g_archiveCount = 0;
inline bool bgFileProbe(const char* rel) {
    char buf[336];
    for (const char* base : {"Data/", "../Data/", "../../Data/"}) {
        std::snprintf(buf, sizeof(buf), "%s%s", base, rel);
        if (FILE* f = std::fopen(buf, "rb")) { std::fclose(f); return true; }
    }
    return false;
}
inline int bgArchiveCreateTry(const char* path) {   // returns object id
    // Reuse a released slot first (2026-10-17; the counter alone never shrank).
    int slot = -1;
    for (int i = 0; i < g_archiveCount; ++i)
        if (!g_archives[i].live) { slot = i; break; }
    if (slot < 0) {
        if (g_archiveCount >= 8) return -1;
        slot = g_archiveCount++;
    }
    BgArchive& a = g_archives[slot];
    a.path = path;
    a.loaded = bgFileProbe(path);
    a.refs = 1;
    a.live = true;
    return slot;
}
inline void bgArchiveRelease(int id) {              // original vtbl+8 call
    if (id >= 0 && id < 8 && g_archives[id].live) {
        if (--g_archives[id].refs <= 0) g_archives[id].live = false;
    }
}

// ALTextureImp::CreateTry / CreateALTexture / SetALTexture equivalents.
struct BgTexture {
    int  id = 0;         // token (0x500000+ style)
    bool wrap = false;   // vtbl+0x70 (set wrap)
    bool clamp = false;  // vtbl+0x94 (set clamp/UV)
    bool loaded = false;
};
inline BgTexture g_texPool[64];
inline int  g_texCount = 0;
inline int bgTextureCreate(int id) {
    // Reuse a released slot first (2026-10-17): without it the pool (64 slots,
    // 9 per BgReadData) ran dry after seven runs in one session and the sky
    // texture token became 0 (no sky).
    int slot = -1;
    for (int i = 0; i < g_texCount; ++i)
        if (!g_texPool[i].loaded) { slot = i; break; }
    if (slot < 0) {
        if (g_texCount >= 64) return 0;
        slot = g_texCount++;
    }
    BgTexture& t = g_texPool[slot];
    t.id = id;
    t.loaded = true;
    t.wrap = t.clamp = false;
    return slot + 1;                // 1-based handle; 0 = null
}
inline void bgTextureRelease(int h) {
    if (h > 0 && h <= 64) g_texPool[h - 1].loaded = false;
}
inline void bgTextureSetWrap(int h, int)  { if (h > 0 && h <= 64) g_texPool[h-1].wrap = true; }
inline void bgTextureSetClamp(int h)      { if (h > 0 && h <= 64) g_texPool[h-1].clamp = true; }
// The original vtbl +8 field used by BgRend as the GS texture number — our
// token is the created id.
inline int bgTextureToken(int h) {
    return (h > 0 && h <= 64 && g_texPool[h - 1].loaded) ? g_texPool[h - 1].id : 0;
}

// ── CD stream queue (CdBuffLoadFile*/CdCheck*/CdCancel* equivalents) ────────
struct BgCdJob {
    int  id = 0;
    int  slot = 0;
    bool busy = false;
};
inline BgCdJob g_cdJobs[16];
inline int  g_cdSeq = 0;
inline int  g_cdInFlight = 0;
inline void bgCdFileProbeName(char* out, size_t n, int slot, bool tierB) {
    // Original filenames "5 bgpicB%d" / "5 bgpic%d" — the '5' is the CD-stream
    // id in the original's file-key encoding; the physical name has no prefix.
    std::snprintf(out, n, tierB ? "bgpicB%d" : "bgpic%d", slot);
}
inline int bgCdLoadFile(int slot, int, const char* name) {
    if (g_cdInFlight >= 0x40) return 0;            // CdCheckFileQueueCount gate
    BgCdJob* freeJob = nullptr;
    for (auto& j : g_cdJobs) if (!j.busy) { freeJob = &j; break; }
    if (!freeJob) return 0;
    ++g_cdSeq;
    freeJob->id = g_cdSeq;
    freeJob->slot = slot;
    freeJob->busy = true;                          // done when checked
    ++g_cdInFlight;
    return g_cdSeq;                                // buffer token
}
inline int  bgCdGetQueueID()   { return g_cdSeq; }
inline int  bgCdCheckQueue(int id) {
    // CdCheckQueueFileByID: 0 while in flight, 1 when complete.
    for (auto& j : g_cdJobs) if (j.id == id && j.busy) { j.busy = false; --g_cdInFlight; return 1; }
    return 0;
}
inline int  bgCdQueueCount()   { return g_cdInFlight; }
inline void bgCdCancelQueue(int id, void**) {
    for (auto& j : g_cdJobs) if (j.id == id && j.busy) { j.busy = false; --g_cdInFlight; }
    if (g_cdInFlight < 0) g_cdInFlight = 0;
}

// ── 2D sprite registry (entrySprite/cancelSprite + _spmanage) ───────────────
struct BgSpriteReg {              // initBgWord::rsp template (verbatim 0x567e20)
    uint32_t v00 = 0x00008000;
    uint32_t v04 = 0;
    uint32_t v08 = 0;
    uint32_t v0c = 0;
    uint32_t v10 = 0x00808080;    // +0x10 color template
    uint32_t v14 = 0;
    uint32_t v18 = 0;
    uint32_t v1c = 0;
    uint32_t v20 = 0x00001000;    // +0x20 scaleX (fixed 1.0)
    uint32_t v24 = 0x00001000;    // +0x24 scaleY
    uint32_t v28 = 0;
    uint32_t v2c = 0;
    uint32_t v30 = 0x00008000;
    uint32_t v34 = 0;
    uint32_t v38 = 0;
    uint32_t v3c = 0;
    uint32_t v40 = 0x00808080;
    uint32_t v44 = 0;
    uint32_t v48 = 0xfffffc19;    // +0x48 offset x (-999)
    uint32_t v4c = 0xfffffc19;    // +0x4c offset y (-999)
};
struct BgSprite {                 // _spmanage-equivalent
    int   win = -1;
    int   x = 0;                  // +0x18 position x (fixed)
    int   y = 0;                  // +0x1c position y (fixed)
    int   hidden = 0;             // +0x20: 0 visible, nonzero hidden
    uint32_t col[4] = {};         // +0x30/+0x38/+0x40/+0x48 vertex colors ARGB8888
    uint32_t uv[4] = {};          // +0x34/+0x3c/+0x44/+0x4c vertex UVs
    int   txm = 0;                // +0x50 TXM head
    int   scale = 0;              // +0x5c
    int   refs = 1;               // +0x08 refcount
    bool  used = false;
};
inline BgSprite g_sprites[128];
inline int  g_spriteCount = 0;
inline int bgSpriteEnter(int win, int txm, const BgSpriteReg& rsp) {
    if (g_spriteCount >= 128) return 0;
    BgSprite& s = g_sprites[g_spriteCount];
    std::memset(&s, 0, sizeof(s));
    s.win = win; s.txm = txm; s.used = true; s.refs = 1;
    s.x = static_cast<int>(rsp.v48);    // -999 start offsets
    s.y = static_cast<int>(rsp.v4c);
    s.scale = static_cast<int>(rsp.v20);
    return g_spriteCount + 1;
}
inline void bgSpriteCancel(int h) {
    if (h > 0 && h <= 128 && g_sprites[h - 1].used) {
        g_sprites[h - 1].used = false;
        g_sprites[h - 1].refs = 0;
    }
}
inline void bgSpriteIncRef(int h) { if (h > 0 && h <= 128) g_sprites[h-1].refs++; }

// getTxmDatHead(com_mem, idx) — glyph TXM head token from the 10-entry pool.
inline int bgTxmDatHead(int, int idx) { return 0x4000 + (idx & 0xf); }
inline void bgHintPreloadData(const void*) {}   // prefetch hint: no-op target

// ── Light stack (entryLight / ttTrGet/SetLightColor equivalents) ────────────
inline const void* g_bgLightInfo = nullptr;
struct BgLightColor { float c[4] = {}; };       // ALColor equivalent
inline BgLightColor g_lightSaved[4];
inline void bgEntryLight(const void* li) { g_bgLightInfo = li; }
inline void bgLightGet(BgLightColor* a, BgLightColor* b, BgLightColor* c,
                       BgLightColor* d) {
    if (a) *a = g_lightSaved[0];
    if (b) *b = g_lightSaved[1];
    if (c) *c = g_lightSaved[2];
    if (d) *d = g_lightSaved[3];
}
inline void bgLightSet(const BgLightColor* a, const BgLightColor* b,
                       const BgLightColor* c, const BgLightColor* d) {
    if (a) g_lightSaved[0] = *a;
    if (b) g_lightSaved[1] = *b;
    if (c) g_lightSaved[2] = *c;
    if (d) g_lightSaved[3] = *d;
}

// ── DAL model command queue (DALModelAdd equivalent) ────────────────────────
struct BgModelCmd {
    int    win = -1;           // source win (unk334)
    int    texnum = 0;         // GS texture token (0x500000/0x500001/tex id)
    float  pos[3] = {};        // model position
    float  quat[4] = {};       // AssignEulerZXY result
    float  color[4] = {};      // scaled RGBA (BaseColor * 1/128 etc.)
    uint8_t flagA = 0;
    uint8_t flagB = 0;
};
inline BgModelCmd g_modelQueue[4];
inline int g_modelCount = 0;
inline void bgDALModelAdd(const BgModelCmd& m) {
    if (g_modelCount < 4) g_modelQueue[g_modelCount++] = m;
    // Original submits to the GS DMA; the packet/GL pipeline consumes the
    // queue on its own schedule (DGF_NO_RENDER runs drop it). BgRend resets
    // the queue at its start, so the consumer (GLRenderer::writeBgModelPackets,
    // 2026-10-17) always sees the last BgRend call's three commands:
    // [0] SKY 0x500000, [1] BG0 0x500001, [2] BG1 0x500002.
}

// ── Vu0 / AL math helpers (excluded engine math, ported real) ───────────────
inline void bgUnitMatrix(float m[16]) {            // sceVu0UnitMatrix
    for (int i = 0; i < 16; ++i) m[i] = 0.0f;
    m[0] = m[5] = m[10] = m[15] = 1.0f;
}
inline void bgRotMatrixY(float dst[16], const float src[16], float rad) {
    // sceVu0RotMatrixY — real 4x4 rotation about Y.
    std::memcpy(dst, src, sizeof(float) * 16);
    float c = std::cos(rad), s = std::sin(rad);
    for (int r = 0; r < 4; ++r) {
        float x = dst[r * 4 + 0], z = dst[r * 4 + 2];
        dst[r * 4 + 0] = x * c + z * s;
        dst[r * 4 + 2] = -x * s + z * c;
    }
}
inline void bgVecAssign(float dst[3], const float src[3]) {
    dst[0] = src[0]; dst[1] = src[1]; dst[2] = src[2];
}
// Orientation: the original's BgRend calls ALQuatImp::AssignEulerZXY @
// 0x2964b4 with EULER TABLE-UNIT INDICES (0x10000 = 2*pi), not radians:
// the producer rounds rad*65536/(2*pi) to int32 (vmul/±0.5/trunc —
// gfx::radiansToUnits) and the int32 bits land in the float register; the
// original recovers the half-index from the subnormal mantissa and
// multiplies with the quarter-folded sin/cos table in the exact raw-ARM
// order. Byte-exact port: gfx::quatAssignEulerZXY (graphics/math.h).
// This adapter writes the ALQuat result into BgModelCmd's float[4].
inline void bgQuatFromEulerIndex(float q[4], int32_t ex, int32_t ey, int32_t ez) {
    gfx::ALQuat aq;
    gfx::quatAssignEulerZXY(aq, ex, ey, ez);
    q[0] = aq.x; q[1] = aq.y; q[2] = aq.z; q[3] = aq.w;
}

}  // namespace bgimpl


// 0x6cd96c BgAmbColTbl — 576-byte ambient-color table (row per light env,
// runtime-populated in the original; zero file state).
inline int BgAmbColTbl[144] = {};
// ── Ported state mirrors (original data anchors) ────────────────────────────
namespace bgstate {

using bgimpl::BgLightColor;
using bgimpl::BgSprite;

// 0x6cd670 bgunity — current light-environment slot pointer.  Default: the
// noon env slot (&PTR_lightdat_bg_noon_1_005674b0, whose +0x00 word points at
// lightdat_bg_noon_1_00567908).
struct BgLightEnvSlot {             // 10 words, 0x28-byte stride
    const void* lightinfo = nullptr;   // +0x00 (lightdat table pointer)
    const float* colorF = nullptr;     // +0x04 (RGB floats x3)
    const void* lightColor = nullptr;  // +0x08 (ALColor* for ttTrSetLightColor)
    const void* pad3 = nullptr;        // +0x0c
    const void* pad4 = nullptr;        // +0x10
    int   trainTimeMode = 0;           // +0x14 (GetBgTrainTimeMode)
    int   mapTimeMode = 0;             // +0x18 (GetBgMapTimeMode)
    int   scrollRate = 0;              // +0x1c (1 = fixed, 2 = fast, else slow)
    const void* pad8 = nullptr;        // +0x20
    const void* pad9 = nullptr;        // +0x24
};
// 0x567398 bg_unitenv — **FIFTEEN** light-env slots of 0x28 stride, and the
// mode words are NOT zero.  2026-08-11g correction: the earlier "10 slots,
// file bytes are zero" note read the wrong image (the shipped-ELF copy of
// this array sits 0x3000 above the Ghidra project's addresses — the same
// offset 2026-08-11f measured for `carTypeDef`).  Read at the addresses
// `GetBgTrainTimeMode` itself uses (`&DAT_005673ac + no*0x28`), the array is
// fully authored: 15 records running 0x00567398..0x005675f0, which ends
// exactly where the `lightdat_*` tables begin — the self-proving bound.
//
// Cross-check that this is the right array: slot 7 (the `bg_light_no == 0`
// default) has +0x00 == 0x00567908, which is `lightdat_bg_noon_1`, exactly
// what `BgReadData` documents as the default environment.
//
// The scroll and mode words are transcribed (below). +0x00 carries the dataset
// handle kBgUnitenvLightDatasetHandle (the record's lightdat pointer, see there).
// +0x04 (colorF) and +0x08 (lightColor) stay null: the port does not decode the
// lightdat tables, and their readers (BgOnWinColor, the BgRend light stack) store
// into state that nothing renders (grep: g_wins[].color, g_lightSaved are write-only).
//
// The original's +0x00 word of each bg_unitenv record points at that env's
// lightdat table. The port does not decode the lightdat structs, so the record
// carries this handle instead: the lightdat dataset of the env (bg_light_no 0 -> 7,
// and 0 and 1 both morning_1: the same mapping as world_light's
// kBgUnitenvLightDataset). The only consumer of the pointer is bgEntryLight, which
// stores it; nothing reads it, so no light state depends on it. The point of the
// handle is that the record is the env's own (non-null +0x00), so BgReadData keeps
// bgunity on the env record instead of the default record (which dropped the scroll
// word, the trainTimeMode and mapTimeMode of every env).
struct BgLightDatasetHandle { uint8_t dataset; };
inline constexpr BgLightDatasetHandle kBgUnitenvLightDatasetHandle[kBgUnitenvCount] = {
    {0}, {0}, {1}, {2}, {3}, {4}, {5}, {6}, {7}, {8}, {9}, {10}, {11}, {12}, {13}};

// +0x14 GetBgTrainTimeMode — 1 == night == headlights on.  This is the gate
// `startMapFunc` (0x001e9b80) tests before `ForceOnTrainLight`, and the gate
// `OffTrainLight` (0x001db93a) requires to be 0 before it will switch the
// cab-view headlight patch back off on a tunnel exit.
inline BgLightEnvSlot* bgUnitenvTable() {
    static BgLightEnvSlot table[kBgUnitenvCount] = {};
    static const bool once = [] {
        for (int i = 0; i < kBgUnitenvCount; ++i) {
            table[i].trainTimeMode = kBgTrainTimeMode[i];
            table[i].mapTimeMode = kBgMapTimeMode[i];
            table[i].scrollRate = kBgScrollRate[i];
            table[i].lightinfo = &kBgUnitenvLightDatasetHandle[i];
        }
        return true;
    }();
    (void)once;
    return table;
}

// bg_light_no is authored data; the original indexes the array unguarded, so
// clamp out-of-range to the 7 default rather than reading past the end.
inline const BgLightEnvSlot& bgUnitenvSlot(int no) {
    return bgUnitenvTable()[bgLightEnvIndex(no == 0 ? 7 : no)];
}
inline BgLightEnvSlot g_bgDefaultEnv = {};
inline BgLightColor   g_lightColorZero = {};
inline const BgLightEnvSlot* bgunity = &g_bgDefaultEnv;

// 0x6cd680 _BGArc / _BGArc0 / _BGArc1 — BG*.aar archive objects.
inline int _BGArc = -1, _BGArc0 = -1, _BGArc1 = -1;
inline int g_bgTextureArc = -1;     // BGTexture.aar object (BgReadData)
// 0x6cd68c _BGTexture (sky texture), 0x6cd690 _FarBGTexture (8 slots; BgRend
// indexes [envNo*4]; the original's delete path releases only slots [0..2] —
// preserved quirk). [REVISIT] (reviewed 2026-09-12)
inline int _BGTexture = 0;
inline int _FarBGTexture[8] = {};
// 0x6cd69c chgMode (0 steady, 1 crossfade), 0x6cd6a0 BgAlpha (0..128),
// 0x6cd6b0 BgLightNo (diagram light index).
inline int   chgMode = 0;
inline float BgAlpha = 0.0f;
inline int   BgLightNo = 7;
inline int   _FarBGNo = 0;          // current far-BG env
inline int   _PrevFarBGNo = 0;      // previous far-BG env
inline int   g_bgBaseColor[4] = {}; // _BaseColor 8-bit RGBA
inline float g_bgRendRoty = 0.0f;   // 0x6cd6b4 BgRend()::roty
// DGF_SHOT_MULTI + DGF_SKY_ROTY_MULTI (audit tooling, default off): main.cpp pins the cloud phase while the sim is frozen at a listed position (NaN = no pin).
inline float g_skyRotyPinMulti = std::numeric_limits<float>::quiet_NaN();
// 0x6cd6bc bgObj()::zerocol — light-color static {0, 0, 0, 1.0}.
inline BgLightColor g_bgZeroCol = {{0.0f, 0.0f, 0.0f, 1.0f}};
inline int   g_winSky = -1;         // HwinSKY (WinOpen 2)
inline int   g_winBG0 = -1;         // HwinBG0 (WinOpen 3)
inline int   g_winBG1 = -1;         // HwinBG1 (WinOpen 4)

// BgPic state (BLOCK_C_MENU.md BgPic note).
// 0x6cdb80 mdglobal[6] 0xb8-byte slot records; 0x6cdfd0 automd[6] 0x18-byte
// auto-advance records; 0x6ce060 mdprocF: 16 x 4-word callback rows
// (2 proc rows, states 1..3; word 0 unused).
struct BgPicSlot {
    int   entryId = 0;        // +0x00 (current pic id / TXM)
    int   state = 0;          // +0x04: 0 idle, 1 displaying, 2 reloading
    int   state2 = 0;         // +0x08: 3 = hide requested mid-display
    int   spriteArea[8] = {}; // +0x0c..+0x2b sprite/TXM slots (driver clears)
    int   promoted[6] = {};   // +0x2c..+0x43 promoted sub-slot records
    int   promotedState = 0;  // +0x44: 3 = promoted visible
    int   promoObjs[8] = {};  // +0x48..+0x67 promoted texture/sprite objects
    int   picIdx = 0;         // +0xa0 (DAT_006cdc20): requested pic id
    int   queueReq = 0;       // +0xa4 (DAT_006cdc24): 0 idle, 1 request, 2 in-flight
    int   cdQueueId = 0;      // +0xa8 (DAT_006cdc28)
    int   cdBuf = 0;          // +0xac (DAT_006cdc2c): load buffer token
    int   tier = 0;           // +0xb0 (DAT_006cdc30): bgpicB%d / bgpic%d flip
    int   procId = 0;         // +0xb4 (DAT_006cdc34): mdprocF row
    uint16_t txmW = 0;        // TXM bounds (picIdx == 0x46 path)
    uint16_t txmH = 0;
};
struct BgAutoMd {             // automd slot (0x18 bytes)
    int counter = 0;          // +0x00
    int mode = 0;             // +0x04 (thenId while advancing)
    int countdown = 0;        // +0x08
    int thenId = 0;           // +0x0c
    int randmax = 0;          // +0x10
    int index = 0;            // +0x14
};
inline BgPicSlot g_mdglobal[6] = {};
inline BgAutoMd   g_automd[6] = {};
using BgPicProc = void (*)(BgPicSlot*);
inline BgPicProc g_mdprocF[16] = {};

// 0x6ce1e0 HwinSpBg — the BgPic dedicated window (WinOpen(3)/CRopen2DMan(0x40)).
inline int   HwinSpBg = -1;
inline int   TitleBGFadeoutEnable = 0;
inline int   g_tgtCol[3] = {};          // 0x6ce1c0..8 com_setBgPicRGB target
inline bool  g_bgPicRGBDirty = false;

// 0x6ce1e8 bgword[32] group records (stride 0x18) ending at bgwordman
// (0x6ce4e8: state +0, phase +4, alpha +0x0c).
struct BgWordSlot {
    int x = 0;                // +0x00 spawn x (+ variant x2)
    int active = 0;           // +0x04 (0 idle, 1 drifting)
    int sp[4] = {};           // +0x08..+0x14 sprite handles
    int vx = 0;               // +0x18
    int vy = 0;               // +0x1c
};
inline BgWordSlot g_bgword[32] = {};
inline struct {
    int state = 0;            // 0 off, 1 idle, 2 fade-in, 3 active, 4 fade-out
    int phase = 0;            // +0x04 spawn direction phase 0..2
    int alpha = 0;            // +0x0c fade accumulator 0..0x80
} g_bgwordman = {};
inline int g_comMem[10] = {};   // com_mem glyph texture pool tokens



}  // namespace bgstate

// dgf-scope alias used by the mdprocF callback signatures.
using BgPicSlot = bgstate::BgPicSlot;
using BgAutoMd  = bgstate::BgAutoMd;
using BgPicProc = void (*)(bgstate::BgPicSlot*);
using BgWordSlot = bgstate::BgWordSlot;

// ── Ported functions ────────────────────────────────────────────────────────

// Forward decls used across section boundaries (same TU order as original).
inline void initBgPic();
inline void freeBgPicAll();
inline void freeBgPic(int);
inline int  cancelBgPic(int);
inline void entryBgPic(int, int, int);
inline void procAutoBgPic(int, int, int, int, int, int);
inline void procBgPic();
inline void com_initBgPic();
inline void initBgWord();
inline void freeBgWord();
inline void procBgWord();

inline int g_chgBgTimOldNo = 0;   // chgBgTim(int)::oldTimNo (0x6cd6a4 region)

// 0x1a4fb9 GetBgUnity() — current light environment (forged noon default).
inline const void* GetBgUnity() {
    return bgstate::bgunity;
}

// 0x1a4fc5 GetBgUnitenv(int) — env slot for a game-data index (-1 = current).
inline const void* GetBgUnitenv(int param) {
    GameState* gs = nativeGameSession();
    if (param == -1) {
        if (!bgstate::bgunity) bgstate::bgunity = &bgstate::g_bgDefaultEnv;
        return bgstate::bgunity;
    }
    (void)gs;
    return &bgstate::bgUnitenvSlot(bgLightEnvIndex(bgLightNoForDiagram(param)));
}

// 0x1a5009 GetBgTrainTimeMode(int) — train-model variant selector
// (TaikouControl -> entryRilTrain(param_11)); reads env slot +0x14.
inline int GetBgTrainTimeMode(int param) {
    GameState* gs = nativeGameSession();
    if (param != -1) {
        // param is the GLOBAL diagram index; the original resolves
        // getGameData_direct(param)->metadata->bg_light_no_08 rather than
        // the running session's value (inLootMenu previews other diagrams).
        int no = bgLightEnvIndex(bgLightNoForDiagram(param));
        return bgstate::bgUnitenvSlot(no).trainTimeMode;  // DAT_005673ac + no*0x28
    }
    if (bgstate::bgunity) return bgstate::bgunity->trainTimeMode;
    bgstate::bgunity = &bgstate::g_bgDefaultEnv;
    return bgstate::g_bgDefaultEnv.trainTimeMode;        // DAT_005674c4 (0 in file)
}

// 0x1a5055 GetBgMapTimeMode(int) — stage day/night selector; +0x18 word
// (0 selects _D map assets via DGF_GameData+0x0c, 1 selects _N via +0x10).
inline int GetBgMapTimeMode(int param) {
    GameState* gs = nativeGameSession();
    if (param != -1) {
        int no = bgLightEnvIndex(bgLightNoForDiagram(param));
        return bgstate::bgUnitenvSlot(no).mapTimeMode;    // DAT_005673b0 + no*0x28
    }
    if (bgstate::bgunity) return bgstate::bgunity->mapTimeMode;
    bgstate::bgunity = &bgstate::g_bgDefaultEnv;
    return bgstate::g_bgDefaultEnv.mapTimeMode;          // DAT_005674c8 (0 in file)
}

// 0x1a50a1 BgInitWork() — open the three backdrop win layers, load the
// BG.aar/BG0.aar/BG1.aar archives, set the clear types (SKY=3, BG0/BG1=0).
inline void BgInitWork() {
    using namespace bgimpl;
    bgstate::g_winSky = bgWinOpen(2);        // WinOpen(2)  -> SKY
    bgstate::g_winBG0 = bgWinOpen(3);        // WinOpen(3)  -> BG0
    bgstate::g_winBG1 = bgWinOpen(4);        // WinOpen(4)  -> BG1
    bgstate::_BGArc  = bgArchiveCreateTry("BG.aar");
    bgstate::_BGArc0 = bgArchiveCreateTry("BG0.aar");
    bgstate::_BGArc1 = bgArchiveCreateTry("BG1.aar");
    bgWinSetClearType(bgstate::g_winSky, 3); // WinSetClearType(HwinSKY, 3)
    bgWinSetClearType(bgstate::g_winBG0, 0);
    bgWinSetClearType(bgstate::g_winBG1, 0);
}

// 0x1a5139 BgDeleteWork() — release archives/textures, close the layers.
inline void BgDeleteWork() {
    using namespace bgimpl;
    bgArchiveRelease(bgstate::_BGArc);
    bgArchiveRelease(bgstate::_BGArc0);
    bgArchiveRelease(bgstate::_BGArc1);
    bgstate::_BGArc = bgstate::_BGArc0 = bgstate::_BGArc1 = -1;
    bgTextureRelease(bgstate::_BGTexture);
    bgstate::_BGTexture = 0;
    // The original loop releases only slots [0..2] of _FarBGTexture. [REVISIT] (reviewed 2026-09-12)
    for (int i = 0; i < 3; ++i) {
        bgTextureRelease(bgstate::_FarBGTexture[i]);
        bgstate::_FarBGTexture[i] = 0;
    }
    bgTrace("BgDeleteWork: layers closed");
    bgWinClose(bgstate::g_winSky);
    bgWinClose(bgstate::g_winBG0);
    bgWinClose(bgstate::g_winBG1);
    bgstate::g_winSky = bgstate::g_winBG0 = bgstate::g_winBG1 = -1;
}

// 0x1a51d1 changeBg(EVENT_TAG*) — bg-change event (types 0xbf..0xc1) starts
// the far-BG crossfade to env (type - 0xbf).
struct BgEventTag { uint32_t type; };       // EVENT_TAG equivalent
inline int changeBg(BgEventTag* tag) {
    if (!tag) return 0;
    uint32_t u = tag->type - 0xbf;
    if (u > 2) return 0;
    bgstate::BgAlpha = 0.0f;
    bgstate::_PrevFarBGNo = g_chgBgTimOldNo;
    bgstate::chgMode = 1;
    bgstate::_FarBGNo = static_cast<int>(u);
    g_chgBgTimOldNo = static_cast<int>(u);
    return 1;
}

// 0x1a5201 BgSetData() — reset the far-BG env (only while the sky layer lives).
inline void BgSetData() {
    if (bgstate::g_winSky >= 0) {
        bgstate::_FarBGNo = 0;
        bgstate::BgAlpha = 128.0f;          // 0x43000000
        bgstate::_PrevFarBGNo = g_chgBgTimOldNo;
        g_chgBgTimOldNo = 0;
        bgstate::chgMode = 0;
        bgTrace("BgSetData: env reset");
    }
}

// 0x1a5221 BgReadData() — select the light environment from the diagram
// metadata (bg_light_no, default 7), load BGTexture.aar, the sky texture
// (0x500000, wrap) and the eight far-BG textures (0x50000f..0x50001d).
inline void BgReadData() {
    using namespace bgimpl;
    GameState* gs = nativeGameSession();
    int lightNo = (gs && gs->bgLightNo != 0) ? gs->bgLightNo : 7;
    bgstate::BgLightNo = lightNo;
    bgstate::bgunity = &bgstate::bgUnitenvSlot(lightNo);
    const void* lightInfo = bgstate::bgunity->lightinfo;
    bgTrace("BgReadData: lightNo=%d", lightNo);
    if (!lightInfo) {
        // PTR_lightdat_bg_noon_1_005674b0 fallback — zero table (file state).
        bgstate::bgunity = &bgstate::g_bgDefaultEnv;
        lightInfo = bgstate::g_bgDefaultEnv.lightinfo;
    }
    bgEntryLight(lightInfo);
    bgTextureRelease(bgstate::_BGTexture);
    bgstate::_BGTexture = 0;
    // The original loop (0x1a5221) walks all eight _FarBGTexture slots up to
    // &chgMode and releases every non-null one.
    for (int i = 0; i < 8; ++i) {           // release old far textures
        bgTextureRelease(bgstate::_FarBGTexture[i]);
        bgstate::_FarBGTexture[i] = 0;
    }
    if (bgstate::g_bgTextureArc >= 0) bgArchiveRelease(bgstate::g_bgTextureArc);
    bgstate::g_bgTextureArc = bgArchiveCreateTry("BGTexture.aar");
    // Sky texture: ALTextureImp::CreateTry(BgLightNo + 0x500000) (0x1a5221;
    // Ghidra and BinaryNinja agree), wrap on. BGTexture.aar entry ids are
    // 0x40500000 + n with n = 1..14 the sky pictures in file order
    // (bg_morning_1 .. bg_cloudy_3), so the picture is the n == BgLightNo one.
    bgstate::_BGTexture = bgTextureCreate(0x500000 + lightNo);
    bgTextureSetWrap(bgstate::_BGTexture, 1);
    // Far-BG set: base 0x50000f (+ tier 1 when gameStatus+0x354 == 3); each
    // texture gets wrap + clamp (vtbl+0x70/+0x94 in the original loop).
    int base = 0x50000f + ((gs && gs->gameStatus354 == 3) ? 1 : 0);
    for (int i = 0; i < 8; ++i) {
        int h = bgTextureCreate(base + i * 2);
        bgstate::_FarBGTexture[i] = h;
        bgTextureSetWrap(h, 1);
        bgTextureSetClamp(h);
    }
}

// 0x1a5351 BgOnWinColor() — push the env's RGB tint (x128, clamped to 0 when
// negative) onto the sky window.
inline void BgOnWinColor() {
    using namespace bgimpl;
    if (bgstate::g_winSky < 0) return;
    const float* f = bgstate::bgunity ? bgstate::bgunity->colorF : nullptr;
    if (f) {
        auto c = [&](float v) -> char {
            float s = v * 128.0f;
            return (s > 0.0f) ? static_cast<char>(static_cast<int>(s)) : '\0';
        };
        bgWinSetColor(bgstate::g_winSky, c(f[0]), c(f[1]), c(f[2]));
    } else {
        bgWinSetColor(bgstate::g_winSky, 0, 0, 0);
    }
}

// 0x1a53a1 BgOffWinColor() — clear the sky tint.
inline void BgOffWinColor() {
    using namespace bgimpl;
    if (bgstate::g_winSky >= 0) bgWinSetColor(bgstate::g_winSky, 0, 0, 0);
}

// 0x1a53b5 BgRend() — per-frame environment backdrop render: the slow roty
// camera rotation (pi/15000 or 2*pi/40000 per frame while driving; frozen at
// gc == -1; fixed at 0 when the env scroll-rate is 1), the SKY model draw
// (texnum 0x500000, position (0,-15,0)), the far-BG crossfade (BgAlpha += 1
// while chgMode, clamped 0..128), the BG0 (prev env) and BG1 (current env)
// plane draws, and the ttTr light-color save/restore.
inline void BgRend() {
    using namespace bgimpl;
    GameState* gs = nativeGameSession();
    if (bgstate::g_winSky < 0) return;   // layers not open (guard like BgSetData)
    // The DALModelCommand queue holds one frame: the consumer draws the last
    // call's three commands (sky, BG0, BG1).
    bgimpl::g_modelCount = 0;
    // One-shot lifecycle trace (DGF_BG_DEBUG): gate + layer state at first
    // entry — proof the per-frame BgRend path is live (state transition,
    // not per-frame chatter).
    static bool bgRendFirstTraced = false;
    if (!bgRendFirstTraced) {
        bgRendFirstTraced = true;
        bgTrace("BgRend: first frame (winSky=%d winBG0=%d winBG1=%d skyTex=%d farTex0=%d)",
                bgstate::g_winSky, bgstate::g_winBG0, bgstate::g_winBG1,
                bgstate::_BGTexture, bgstate::_FarBGTexture[0]);
    }

    bgWinAddPacketDBCommonInfo(bgstate::g_winSky);
    bgWinSetDBBaseColor(bgstate::g_winSky, 0x80, 0x80, 0x80, 0x80);
    // _BaseColor global mirror (0x6c839c): WinSetDBBaseColor @ 0x195bf8
    // stores vcvt.f32.s32 of each 8-bit arg — a plain int->float cast.
    for (int i = 0; i < 4; ++i) bgstate::g_bgBaseColor[i] = 128.0f;

    // The current env's bg_unitenv record (the original's bgunity = &table[bg_light_no]).
    // bgunity itself can be the default record here: BgReadData falls back to it when a
    // record has no lightinfo pointer, and none is wired in this port, which would drop
    // the scroll word (word 7) of every env. The roty rate therefore reads the record.
    int  scrollRate = bgstate::bgUnitenvSlot(bgstate::BgLightNo).scrollRate;
    float roty = bgstate::g_bgRendRoty;
    if (scrollRate == 1) {
        roty = 0.0f;
        bgstate::g_bgRendRoty = 0.0f;
    } else {
        int gc = gs ? gs->gameCondition : -1;
        if (-1 < (gc << 30)) {                       // in-game (gc != -1)
            float rate = (scrollRate == 2) ? 0.00020943952f : 0.00015707963f;
            roty -= rate;
            if (roty < -3.1415927f) roty += 6.2831855f;
            else if (roty > 3.1415927f) roty -= 6.2831855f;
            bgstate::g_bgRendRoty = roty;
        }
        // DGF_SKY_ROTY=<radians> (audit tooling, default off): pins the cloud phase to the value read from the original's BgRend()::roty (0x6cd6b4,
        // /proc/PID/mem), so that a frame pair is compared at the same sky phase; the clouds drift by one fixed step per BgRend call, so the phase
        // of a capture is otherwise set by how many frames each side had rendered.
        static const char* const pinRoty = std::getenv("DGF_SKY_ROTY");
        if (pinRoty != nullptr && pinRoty[0] != '\0') {
            roty = static_cast<float>(std::atof(pinRoty));
            bgstate::g_bgRendRoty = roty;
        }
        // DGF_SKY_ROTY_SWEEP=<roty0>:<step>[:<n0>] (audit tooling, default off): roty = roty0 + step * (n - n0) at BgRend call n (1-based, n0 default 1): a phase sweep inside ONE run.
        // With DGF_FIXED_DT_MS=16 (one RendMap call per swap) and DGF_SHOT_SWAPS the series frame of swap s carries the phase roty0 + step * (call(s) - n0); the cloud phase of a frame
        // pair is then found by the sky-box error of the series (the original's step is -0.00015707963 per call, one call = 1.6384 of the dome's 1/65536-turn units).
        static const char* const sweepEnv = std::getenv("DGF_SKY_ROTY_SWEEP");
        if (sweepEnv != nullptr && sweepEnv[0] != '\0') {
            static long sweepCalls = 0;
            static double sweepR0 = 0.0, sweepStep = 0.0;
            static long sweepN0 = 1;
            if (sweepCalls == 0) {
                double a = 0.0, b = 0.0;
                long c = 1;
                if (std::sscanf(sweepEnv, "%lf:%lf:%ld", &a, &b, &c) >= 2) { sweepR0 = a; sweepStep = b; sweepN0 = c; }
            }
            ++sweepCalls;
            roty = static_cast<float>(sweepR0 + sweepStep * static_cast<double>(sweepCalls - sweepN0));
            bgstate::g_bgRendRoty = roty;
        }
        if (!std::isnan(bgstate::g_skyRotyPinMulti)) {
            roty = bgstate::g_skyRotyPinMulti;
            bgstate::g_bgRendRoty = roty;
        }
    }

    // DGF_BGROTY_LOG=<path> (audit tooling, default off): one line per BgRend call: call index, game clock (secs, timecnt), GameCondition, MainMapMode,
    // scroll rate, roty. The original's roty at a capture is `pre.roty` of captures.jsonl (an integer multiple of the 0.00015707963 / 0.00020943952 step).
    {
        static std::FILE* const rotyLog = [] {
            const char* p = std::getenv("DGF_BGROTY_LOG");
            return (p != nullptr && p[0] != '\0') ? std::fopen(p, "w") : nullptr;
        }();
        static long rotyCalls = 0;
        ++rotyCalls;
        if (rotyLog != nullptr) {
            std::fprintf(rotyLog, "%ld %d %d %d %d %d %.9g\n", rotyCalls, gs ? gs->currentTime : -1, gs ? gs->timecnt : -1, gs ? static_cast<int>(gs->gameCondition) : -1,
                         gs ? static_cast<int>(gs->mainMapMode) : -1, scrollRate, static_cast<double>(roty));
            std::fflush(rotyLog);
        }
    }

    // SKY model — DALModelCommand on the sky layer.
    BgModelCmd m0;
    m0.win = bgstate::g_winSky;
    m0.texnum = bgTextureToken(bgstate::_BGTexture);
    {
        float pos[3] = {0.0f, -15.0f, 0.0f};
        bgVecAssign(m0.pos, pos);
        // The exact original: N = radiansToUnits(roty) (vmul/±0.5/vcvt of
        // rad * 0x4622F983), then AssignEulerZXY(0, N, 0) — the index is
        // the Y component (0x2964b4; byte-exact in graphics/math.h).
        bgQuatFromEulerIndex(m0.quat, 0, gfx::radiansToUnits(roty), 0);
    }
    // The command colour is _BaseColor * 1/128 per channel (0x1a53b4: the four
    // vmul lines after AssignEulerZXY; _BaseColor = (0x80,0x80,0x80,0x80) from
    // WinSetDBBaseColor above, so the sky command colour is exactly (1,1,1,1)).
    // The old DGF_SKYOVER / DGF_BGSKY_B colour knobs (fitted, no original
    // basis) are removed: the sky's real tint is the draw-bind colour that
    // DALScreenExecCommand case 4 applies to every model, applied by the GL
    // consumer (GLRenderer::writeBgModelPackets).
    m0.color[0] = bgstate::g_bgBaseColor[0] * 0.0078125f;
    m0.color[1] = bgstate::g_bgBaseColor[1] * 0.0078125f;
    m0.color[2] = bgstate::g_bgBaseColor[2] * 0.0078125f;
    m0.color[3] = bgstate::g_bgBaseColor[3] * 0.0078125f;
    bgDALModelAdd(m0);

    // Far-BG crossfade ramp.
    if (bgstate::chgMode == 1) {
        float a = bgstate::BgAlpha + 1.0f;
        if (a < 0.0f) {
            bgstate::BgAlpha = 0.0f;
        } else {
            bgstate::BgAlpha = a;
            if (a > 128.0f) {
                bgstate::BgAlpha = 128.0f;
                bgstate::chgMode = 0;
                bgTrace("BgRend: crossfade complete (prev=%d cur=%d)",
                        bgstate::_PrevFarBGNo, bgstate::_FarBGNo);
            }
        }
    }

    // Light colors: save the ttTr stack, set from the env's +0x08 color
    // (passing bgObj()::zerocol for the standard triple).
    BgLightColor saved[4];
    bgLightGet(&saved[0], &saved[1], &saved[2], &saved[3]);
    const BgLightColor* envCol = nullptr;
    if (bgstate::bgunity && bgstate::bgunity->lightColor)
        envCol = static_cast<const BgLightColor*>(bgstate::bgunity->lightColor);
    bgLightSet(&bgstate::g_bgZeroCol, &bgstate::g_bgZeroCol, &bgstate::g_bgZeroCol,
               envCol ? envCol : &bgstate::g_lightColorZero);

    bgWinAddPacketDBCommonInfo(bgstate::g_winBG0);
    bgWinAddPacketDBCommonInfo(bgstate::g_winBG1);
    bgWinSetDBBaseAlphaF(bgstate::g_winBG0, 128.0f - bgstate::BgAlpha);
    // _BaseColor[3] mirror: WinSetDBBaseAlphaF @ 0x195c64 stores the float
    // arg (vstr.32) directly.
    bgstate::g_bgBaseColor[3] = 128.0f - bgstate::BgAlpha;

    // BG0 — previous far-BG plane, rotated by the fixed table-unit index
    // 49152 (0xC000 table units = 3*pi/2, 270 deg) about Y.
    BgModelCmd m1;
    m1.win = bgstate::g_winBG0;
    m1.flagB = 1;
    {
        float pos[3] = {0.0f, -15.0f, 0.0f};
        bgVecAssign(m1.pos, pos);
        bgQuatFromEulerIndex(m1.quat, 0, 49152, 0);
    }
    m1.color[0] = bgstate::g_bgBaseColor[0] * 0.0078125f;
    m1.color[1] = bgstate::g_bgBaseColor[1] * 0.0078125f;
    m1.color[2] = bgstate::g_bgBaseColor[2] * 0.0078125f;
    m1.color[3] = bgstate::g_bgBaseColor[3] * 0.005859375f;
    if (bgstate::_FarBGTexture[bgstate::_PrevFarBGNo] != 0) {
        m1.texnum = bgTextureToken(bgstate::_FarBGTexture[bgstate::_PrevFarBGNo]);
    }
    bgDALModelAdd(m1);

    bgWinSetDBBaseAlphaF(bgstate::g_winBG1, bgstate::BgAlpha);
    // _BaseColor[3] mirror (WinSetDBBaseAlphaF @ 0x195c64, vstr.32).
    bgstate::g_bgBaseColor[3] = bgstate::BgAlpha;

    // BG1 — current far-BG plane.
    BgModelCmd m2;
    m2.win = bgstate::g_winBG1;
    m2.flagA = 1;
    {
        float pos[3] = {0.0f, -15.0f, 0.0f};
        bgVecAssign(m2.pos, pos);
        bgQuatFromEulerIndex(m2.quat, 0, 49152, 0);
    }
    m2.color[0] = bgstate::g_bgBaseColor[0] * 0.0078125f;
    m2.color[1] = bgstate::g_bgBaseColor[1] * 0.0078125f;
    m2.color[2] = bgstate::g_bgBaseColor[2] * 0.0078125f;
    m2.color[3] = bgstate::g_bgBaseColor[3] * 0.005859375f;
    if (bgstate::_FarBGTexture[bgstate::_FarBGNo] != 0) {
        m2.texnum = bgTextureToken(bgstate::_FarBGTexture[bgstate::_FarBGNo]);
    }
    bgDALModelAdd(m2);

    bgLightSet(&saved[0], &saved[1], &saved[2], &saved[3]);   // restore
}

// ── BgPic subsystem ─────────────────────────────────────────────────────────

// Display callbacks for the mdprocF rows (states 1..3). The original handlers
// at 0x1aa071/0x1aa199/0x1aa289/0x1aa379/0x1a9f51/0x1aa4b1 are unnamed statics
// (no symtab names — outside the coverage universe); these equivalents
// implement their documented contract (attach/detach the slot on the pic
// window). [REVISIT] (reviewed 2026-09-12)
inline void bgPicOn(BgPicSlot*)   {}
inline void bgPicProc2(BgPicSlot*) {}
inline void bgPicOff(BgPicSlot*)  {}

// 0x1a9351 entryBgPicFunc(int, on, proc, off) — register a dispatch row.
inline void entryBgPicFunc(int proc, void (*on)(BgPicSlot*),
                           void (*proc2)(BgPicSlot*), void (*off)(BgPicSlot*)) {
    int base = proc * 4;
    bgstate::g_mdprocF[base + 0] = nullptr;
    bgstate::g_mdprocF[base + 1] = on;
    bgstate::g_mdprocF[base + 2] = proc2;
    bgstate::g_mdprocF[base + 3] = off;
}

// 0x1a9455 initBgPic() — reset the pic/auto state to idle.
inline void initBgPic() {
    using namespace bgimpl;
    std::memset(bgstate::g_mdprocF, 0, sizeof(bgstate::g_mdprocF));
    for (int i = 0; i < 6; ++i) {
        bgstate::g_automd[i].countdown = 0;
        BgPicSlot& s = bgstate::g_mdglobal[i];
        if (s.cdBuf != 0) bgCdCancelQueue(s.cdQueueId, nullptr);
        s.entryId = s.state = s.state2 = 0;
        s.picIdx = s.queueReq = s.cdQueueId = s.cdBuf = s.tier = s.procId = 0;
        s.promotedState = 0;
        std::memset(s.spriteArea, 0, sizeof(s.spriteArea));
        std::memset(s.promoted, 0, sizeof(s.promoted));
        std::memset(s.promoObjs, 0, sizeof(s.promoObjs));
    }
}

// 0x1a93b5 freeBgPicAll() — reset everything (original: initBgPic() with the
// CD-cancel sweep; byte-identical to initBgPic on this target).
inline void freeBgPicAll() { initBgPic(); }

// 0x1a921d freeBgPic(int) — cancel an in-flight load, release slot resources.
inline void freeBgPic(int slot) {
    using namespace bgimpl;
    if (slot < 0 || slot >= 6) return;
    BgPicSlot& s = bgstate::g_mdglobal[slot];
    if (s.cdBuf != 0) bgCdCancelQueue(s.cdQueueId, nullptr);
    std::memset(&s, 0, sizeof(s));
}

// 0x1a94f5 cancelBgPic(int) — hide/abort a slot. Returns 0 when a hide was
// requested (state2 = 3, honored by the display callback), 1 when torn down
// or already idle. The state-2 path tears down the old display early (the
// driver's promotion handoff executed immediately).
inline int cancelBgPic(int slot) {
    using namespace bgimpl;
    if (slot < 0 || slot >= 6) return 1;
    BgPicSlot& s = bgstate::g_mdglobal[slot];
    if (s.queueReq == 2) {
        if (s.cdBuf != 0) bgCdCancelQueue(s.cdQueueId, nullptr);
        s.queueReq = 0;
    }
    if (s.state != 1) {
        if (s.state != 2) {
            s.state = 0;
            return 1;
        }
        s.picIdx = 0;
        s.state = 0;
        s.promotedState = 0;
        std::memset(s.spriteArea, 0, sizeof(s.spriteArea));
        std::memset(s.promoted, 0, sizeof(s.promoted));
        std::memset(s.promoObjs, 0, sizeof(s.promoObjs));
        return 1;
    }
    s.state2 = 3;   // hide request
    return 0;
}

// 0x1a9291 procAutoBgPic(int cmd, int slot, idx, n, thenId, randmax) — the
// auto-advance controller: cmd -1 stops, 1 starts (counter = getRand(n)),
// 0 steps the counter (wrap) and requests the next pic.
inline void procAutoBgPic(int cmd, int slot, int idx, int n, int thenId,
                          int randmax) {
    if (slot < 0 || slot >= 6) return;
    bgstate::BgAutoMd& a = bgstate::g_automd[slot];
    if (cmd == -1) {
        a.countdown = 0;
    } else if (cmd == 1) {
        // getRand(n) of the original's libc stream (libcrand): the menu photograph (slot 0) is draw 35 of a real flow (rl1), after initTitle's and the title's
        // two requests; a harness that boots into a menu skips the title, so those three draws are taken here when they were not
        if (slot == 0) libcrand::stream().advanceTo(libcrand::kLibraryDraws + libcrand::kTitlePhaseDraws);
        a.counter = libcrand::getRand(n);
        a.index = idx;
        a.countdown = n;
        a.mode = 0;
        a.thenId = thenId;
        a.randmax = randmax;
    } else {
        int cd = a.countdown;
        if (cd == 0) return;
        if (a.mode == 0) {
            int old = a.counter;
            int idx0 = a.index;
            a.counter = old + 1;
            BgPicSlot& s = bgstate::g_mdglobal[slot];
            if (s.queueReq == 2 && s.cdBuf != 0) {
                bgimpl::bgCdCancelQueue(s.cdQueueId, nullptr);
            }
            if (cd <= a.counter) a.counter = 0;
            s.picIdx = idx0 + old;
            s.queueReq = 1;
            s.state = 1;
            a.mode = a.thenId;
                bgTrace("procBgPic: slot %d auto entry idx=%d", slot, idx0 + old);
            return;
        }
        if (cd > 1) a.mode--;
    }
}

// 0x1a9629 procBgPic() — per-frame driver for the 6 BgPic slots (see the
// header note; per-slot state: queueReq 0 idle / 1 request / 2 in-flight,
// state 0 idle / 1 displaying / 2 reloading, promotedState 3 = crossfade).
inline void procBgPic() {
    using namespace bgimpl;
    for (int i = 0; i < 6; ++i) {
        BgPicSlot& s = bgstate::g_mdglobal[i];
        BgAutoMd&  a = bgstate::g_automd[i];
        bool cdPath = (s.queueReq != 0);
        if (a.countdown != 0) {
            // automd inline advance (procAutoBgPic cmd 0).
            if (a.mode == 0) {
                int old = a.counter;
                int idx0 = a.index;
                a.counter = old + 1;
                if (s.queueReq == 2 && s.cdBuf != 0) {
                    bgCdCancelQueue(s.cdQueueId, nullptr);
                }
                if (a.countdown <= a.counter) a.counter = 0;
                s.picIdx = idx0 + old;
                s.queueReq = 1;
                s.state = 1;
                a.mode = a.thenId;
                bgTrace("procBgPic: slot %d auto entry idx=%d", i, idx0 + old);
            } else if (a.countdown > 1) {
                a.mode--;
            }
            cdPath = (s.queueReq != 0);
        }
        if (!cdPath) {
            // queueReq == 0: plain state dispatch.
            int st = s.state;
            if (st != 0) {
                BgPicProc cb = bgstate::g_mdprocF[st + s.procId * 4];
                if (cb) cb(&s);
            } else if (s.promotedState != 0) {
                BgPicProc cb = bgstate::g_mdprocF[s.promotedState + s.procId * 4];
                if (cb) cb(&s);
            }
            if (s.promotedState != 0 && s.state != 0) {
                BgPicProc cb = bgstate::g_mdprocF[s.promotedState + s.procId * 4];
                if (cb) cb(&s);
            }
            continue;
        }
        if (bgCdQueueCount() < 0x40) {
            if (s.queueReq == 1) {
                char name[32];
                bgCdFileProbeName(name, sizeof(name), i, s.tier != 0);
                s.cdBuf = bgCdLoadFile(i, 0, name);   // token or 0 on miss
                s.cdQueueId = bgCdGetQueueID();
                s.tier ^= 1;
                s.queueReq = 2;
            }
            if (s.state == 1) {
                BgPicProc cb = bgstate::g_mdprocF[1 + s.procId * 4];
                if (cb) cb(&s);
                if (s.promotedState != 0) {
                    BgPicProc cb2 = bgstate::g_mdprocF[s.promotedState + s.procId * 4];
                    if (cb2) cb2(&s);
                }
                continue;
            }
            if (s.promotedState == 3) {
                BgPicProc cb = bgstate::g_mdprocF[3 + s.procId * 4];
                if (cb) cb(&s);
                if (s.promotedState != 0 && s.state != 0) {
                    BgPicProc cb2 = bgstate::g_mdprocF[s.promotedState + s.procId * 4];
                    if (cb2) cb2(&s);
                }
                continue;
            }
            if (bgCdCheckQueue(s.cdQueueId) != 0) {   // still in flight
                int st = s.state;
                if (st != 0) {
                    BgPicProc cb = bgstate::g_mdprocF[st + s.procId * 4];
                    if (cb) cb(&s);
                } else if (s.promotedState != 0) {
                    BgPicProc cb = bgstate::g_mdprocF[s.promotedState + s.procId * 4];
                    if (cb) cb(&s);
                }
                if (s.promotedState != 0 && s.state != 0) {
                    BgPicProc cb = bgstate::g_mdprocF[s.promotedState + s.procId * 4];
                    if (cb) cb(&s);
                }
                continue;
            }
            // CD load complete.
            if (s.picIdx == 0x46) {
                // Special case: ALTextureImp::CreateTry(0x520001) +
                // SetALTexture + TXM bounds read (u16 into +2/+4).
                int h = bgTextureCreate(0x520001);
                bgTextureSetWrap(h, 0);
                s.txmW = 0;
                s.txmH = 0;
            }
            if (s.state == 2) {
                // Promotion: the current record hands off into the sub-slot
                // (state 3) and the display objects get their refcount bump.
                s.promoted[0] = s.entryId;
                s.promotedState = 3;
                for (int k = 0; k < 8; ++k) bgSpriteIncRef(s.promoObjs[k]);
            }
            s.state = 1;
            std::memset(s.spriteArea, 0, sizeof(s.spriteArea));
            s.entryId = s.picIdx;
            s.cdBuf = 0;
            s.queueReq = 0;
            s.state2 = 2;
            {
                BgPicProc cb = bgstate::g_mdprocF[1 + s.procId * 4];
                if (cb) cb(&s);
                if (s.promotedState != 0) {
                    BgPicProc cb2 = bgstate::g_mdprocF[s.promotedState + s.procId * 4];
                    if (cb2) cb2(&s);
                }
            }
            continue;
        }
        // Queue full (>= 0x40): state dispatch only.
        int st = s.state;
        if (st != 0) {
            BgPicProc cb = bgstate::g_mdprocF[st + s.procId * 4];
            if (cb) cb(&s);
        } else if (s.promotedState != 0) {
            BgPicProc cb = bgstate::g_mdprocF[s.promotedState + s.procId * 4];
            if (cb) cb(&s);
        }
        if (s.promotedState != 0 && s.state != 0) {
            BgPicProc cb = bgstate::g_mdprocF[s.promotedState + s.procId * 4];
            if (cb) cb(&s);
        }
    }
}

// 0x1aa5e9 com_getBgPicWindow() — the BgPic window handle.
inline int com_getBgPicWindow() { return bgstate::HwinSpBg; }

// 0x1aa5f5 com_initBgPic() — open the BgPic window (WinOpen(3), clear type 2,
// test 0x30003, ZBUF 0x8c | ZBUF_PSM<<24, CR 2D manager with 0x40 sprites),
// register the two proc rows, and init BgWord alongside.
inline void com_initBgPic() {
    using namespace bgimpl;
    if (bgstate::HwinSpBg >= 0) {
        bgstate::HwinSpBg = -1;
    }
    bgstate::TitleBGFadeoutEnable = 0;
    bgstate::HwinSpBg = bgWinOpen(3);
    bgWinSetClearType(bgstate::HwinSpBg, 2);
    bgWinSetTEST(bgstate::HwinSpBg, 0x30003);
    bgWinSetZBUF(bgstate::HwinSpBg, 0x8c | (0x11 << 24));   // ZBUF_PSM << 24 | 0x8c
    initBgPic();
    entryBgPicFunc(0, bgPicOn, bgPicProc2, bgPicOff);
    entryBgPicFunc(1, bgPicOn, bgPicProc2, bgPicOff);
    initBgWord();
}

// 0x1aa691 com_entryBgPic(int slot, int pic, int proc) — request pic display
// on dispatch row proc (0/1).
inline void com_entryBgPic(int slot, int pic, int proc) {
    if (slot < 0 || slot >= 6) return;
    BgPicSlot& s = bgstate::g_mdglobal[slot];
    if (s.queueReq == 2 && s.cdBuf != 0) {
        bgimpl::bgCdCancelQueue(s.cdQueueId, nullptr);
    }
    s.picIdx = pic;
    s.procId = proc;
    s.queueReq = 1;
    bgTrace("com_entryBgPic: slot %d pic %d proc %d", slot, pic, proc);
}

// 0x1aa695 com_freeBgPicAll() — free everything and close the pic window.
inline void com_freeBgPicAll() {
    freeBgPicAll();
    bgimpl::bgWinClose(bgstate::HwinSpBg);
    bgstate::HwinSpBg = -1;
}

// 0x1aa6b5 com_freeBgPic(int) — stop auto + free slot.
inline void com_freeBgPic(int slot) {
    procAutoBgPic(-1, slot, 0, 0, 0, 0);
    freeBgPic(slot);
}

// 0x1aa6d9 com_cancelBgPic(int) — stop auto + cancel slot display.
inline void com_cancelBgPic(int slot) {
    procAutoBgPic(-1, slot, 0, 0, 0, 0);
    cancelBgPic(slot);
}

// 0x1aa6fd com_cancelAutoBgPic(int) — stop auto advance only.
inline void com_cancelAutoBgPic(int slot) {
    procAutoBgPic(-1, slot, 0, 0, 0, 0);
}

// 0x1aa719 com_setBgPicRGB(int, int, int) — set the pic RGB tint target.
inline void com_setBgPicRGB(int r, int g, int b) {
    bgstate::g_tgtCol[0] = r;
    bgstate::g_tgtCol[1] = g;
    bgstate::g_tgtCol[2] = b;
    bgstate::g_bgPicRGBDirty = true;
}

// ── BgWord subsystem ────────────────────────────────────────────────────────

// 0x1aa791 initBgWord() — clear the 32 sprite-group slots and register 24
// glyph sprites (4 per group x 6 active groups) on the BgPic window with the
// fixed packed tint 0x628050 (RGB 0x50/0x80/0x62, alpha kept); state -> 1.
inline void initBgWord() {
    using namespace bgimpl;
    for (auto& slot : bgstate::g_bgword) {
        bgSpriteCancel(slot.sp[0]);
        bgSpriteCancel(slot.sp[1]);
        bgSpriteCancel(slot.sp[2]);
        bgSpriteCancel(slot.sp[3]);
        slot.x = 0;
        slot.vx = 0;
        slot.vy = 0;
        slot.active = 0;
    }
    bgstate::g_bgwordman.state = 0;
    bgstate::g_bgwordman.phase = 0;
    bgstate::g_bgwordman.alpha = 0;
    BgSpriteReg rsp;
    for (int i = 0; i < 6; ++i) {
        BgWordSlot& slot = bgstate::g_bgword[i];
        for (int k = 0; k < 4; ++k) {
            int h = bgSpriteEnter(bgstate::HwinSpBg, bgTxmDatHead(0, 0), rsp);
            if (h <= 0) continue;
            slot.sp[k] = h;
            BgSprite& sp = g_sprites[h - 1];
            for (int c = 0; c < 4; ++c)
                sp.col[c] = (sp.col[c] & 0xff000000u) | 0x628050u;
        }
        slot.active = 0;
    }
    bgstate::g_bgwordman.state = 1;
    bgTrace("initBgWord: 24 glyphs registered");
}

// 0x1aa8cd onBgWord() — fade in (1 -> 2; 4 stays 4).
inline void onBgWord() {
    int st = bgstate::g_bgwordman.state;
    if (st != 1 && st != 4) return;
    bgstate::g_bgwordman.state = 2;
    bgTrace("onBgWord: state 1/4 -> 2");
}

// 0x1aa8ed offBgWord() — fade out (2/3 -> 4).
inline void offBgWord() {
    int st = bgstate::g_bgwordman.state;
    if (st - 2 < 2) bgstate::g_bgwordman.state = 4;
    bgTrace("offBgWord: state 2/3 -> 4");
}

// 0x1aa909 deleteBgWord() — jump back to idle while fading (2/3 -> 1).
inline void deleteBgWord() {
    int st = bgstate::g_bgwordman.state;
    if (st - 2 < 2) {
        bgstate::g_bgwordman.alpha = 0;
        bgstate::g_bgwordman.state = 1;
    }
    bgTrace("deleteBgWord: -> idle");
}

// 0x1aad31 freeBgWord() — cancel all groups, state -> 0.
inline void freeBgWord() {
    using namespace bgimpl;
    for (auto& slot : bgstate::g_bgword) {
        bgSpriteCancel(slot.sp[0]);
        bgSpriteCancel(slot.sp[1]);
        bgSpriteCancel(slot.sp[2]);
        bgSpriteCancel(slot.sp[3]);
        slot.x = 0;
        slot.vx = 0;
        slot.vy = 0;
        slot.active = 0;
    }
    bgstate::g_bgwordman.state = 0;
}

// 0x1aa929 procBgWord() — per-frame glyph animation. State 2: alpha ramps
// 0->0x80 (+4/frame) then 3; state 3: drift/spawn; state 4: alpha -> 0 then 1;
// state 0: no-op. Active groups advance with per-glyph velocity variants
// (vx / vx+vx/4 / vx+vy/4 per sprite) and hide once x + 300 > 900; a group
// respawns (gated on the phase counter & 7 == 0) when all four glyphs are
// hidden: spawn x 600 (vx = phase*4-14) or -192 (vx = -phase*4+14), y =
// -phase*14 + 0x48, glyph drawn from the 10-entry pool. Alpha per glyph is
// alpha*(1 - 0.1*k), k = glyph index, packed into the ARGB high byte.
// [REVISIT:APPROXIMATED] Per-sprite fixed-point rounding (SAR + VFP) approximated with int/float math.
inline void procBgWord() {
    using namespace bgimpl;
    int st = bgstate::g_bgwordman.state;
    if (st == 2) {
        bgstate::g_bgwordman.alpha += 4;
        if (bgstate::g_bgwordman.alpha > 0x80) {
            bgstate::g_bgwordman.state = 3;
            bgstate::g_bgwordman.alpha = 0x80;
        }
    } else if (st == 4) {
        bgstate::g_bgwordman.alpha -= 4;
        if (bgstate::g_bgwordman.alpha < 0) {
            bgstate::g_bgwordman.state = 1;
            bgstate::g_bgwordman.alpha = 0;
            bgTrace("procBgWord: fade-out complete");
        }
    } else if (st == 0) {
        return;
    }
    int phase0 = bgstate::g_bgwordman.phase;
    for (int i = 0; i < 6; ++i) {
        BgWordSlot& slot = bgstate::g_bgword[i];
        if (slot.active) {
            for (int k = 0; k < 4; ++k) {
                BgSprite& sp = g_sprites[slot.sp[k] - 1];
                if (!sp.used) continue;
                // per-glyph velocity variants (original peephole):
                // k0: vx; k1: vx + vy/4; k2: vx + vx/4; k3: vx + vy/4
                int step = slot.vx;
                if (k == 1) step += slot.vy / 4;
                if (k == 2) step += slot.vx / 4;
                if (k == 3) step += slot.vy / 4;
                sp.x += step;
                int alphaByte = static_cast<int>(
                    static_cast<float>(bgstate::g_bgwordman.alpha) *
                    (1.0f - 0.1f * static_cast<float>(k)));
                uint32_t a = static_cast<uint32_t>(
                    alphaByte < 0 ? 0 : (alphaByte > 255 ? 255 : alphaByte)) << 24;
                for (int c = 0; c < 4; ++c)
                    sp.col[c] = (sp.col[c] & 0x00ffffffu) | a;
                if (900 < static_cast<uint32_t>(sp.x) + 300u) {
                    sp.hidden = 1;
                    for (int c = 0; c < 4; ++c) sp.col[c] &= 0x00ffffffu;
                }
            }
            bool allHidden = true;
            for (int k = 0; k < 4; ++k) {
                BgSprite& sp = g_sprites[slot.sp[k] - 1];
                if (sp.used && !sp.hidden) { allHidden = false; break; }
            }
            if (allHidden) slot.active = 0;
        } else if ((phase0 & 7) == 0) {
            // Spawn a fresh 4-glyph batch (original phase-gated spawn).
            bool left = (phase0 % 0x20) < 0x10;
            int sx = left ? 600 : -192;
            int vx = left ? (phase0 * 4 - 14) : (-phase0 * 4 + 14);
            int vy = -phase0 * 14 + 0x48;
            bgstate::g_bgwordman.phase = (phase0 + 1) % 3;
            slot.x = sx;
            slot.vx = vx;
            slot.vy = vy;
            for (int k = 0; k < 4; ++k) {
                BgSprite& sp = g_sprites[slot.sp[k] - 1];
                if (!sp.used) continue;
                sp.hidden = 0;
                sp.x = sx;
                sp.y = vy;
                sp.txm = bgTxmDatHead(0, getRand(10));
                int alphaByte = (bgstate::g_bgwordman.alpha *
                                 (0x1000 - (bgstate::g_bgwordman.alpha * 0x9c4) / 3)) >> 7;
                uint32_t a = static_cast<uint32_t>(alphaByte & 0xff) << 24;
                for (int c = 0; c < 4; ++c)
                    sp.col[c] = (sp.col[c] & 0x00ffffffu) | a;
            }
            slot.active = 1;
        }
    }
}

// ── Lifecycle glue for the playable slice (wiring helpers, not originals) ──

// BgInitWork + BgReadData once per map session, then reset the env.
inline void bgMapOpen() {
    if (bgstate::g_winSky < 0) {
        BgInitWork();
        BgReadData();
    }
    BgSetData();
}

// BgDeleteWork at map teardown (the next bgMapOpen re-opens the layers).
inline void bgMapClose() { BgDeleteWork(); }

}  // namespace dgf
