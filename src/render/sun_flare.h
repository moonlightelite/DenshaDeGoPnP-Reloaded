// ─────────────────────────────────────────────────────────────────────────────
// sun_flare.h — clean-room port of the original's sun-flare family
// (ground truth: local/research/dumps/decomp_SunFlare_family_clean.txt,
//  captured from BinaryNinja program `dgf`).
//
// Ported functions (original anchors):
//   readSunFlare  0x210c6c  — flare PDB load (openPdbID + queuePdbFB tail)
//   FreeSunFlare  0x210c94  — flare PDB release (closePdb + texture release)
//   InitSunFlare  0x210cd4  — per-diagram init: textures, SunFlareTbl walk,
//                             flare objects, sprites, final state
//   EndSunFlare   0x211054  — teardown: close objects, cancel sprites/poly,
//                             release textures, FlareFlg = 0
//   DispSunFlare  0x211110  — per-frame driver: SunflgDispInf zone walk,
//                             fixed-point alpha ramp, low-pass trace,
//                             per-object alpha, sun-polygon colour update,
//                             sprite hide/show
//
// Data anchors (0x6ec2xx block + InitSunFlare statics):
//   FlarePdbctl     0x6ec218  flare PDB handle
//   SunFlareTbl     0x6ec220  flare table pointer
//   FlareMax        0x6ec224  number of flare entries
//   SunFlareObj     0x6ec22c  flare object array (<=3 in use)
//   flareObjMax     0x6ec23c  number of flare objects
//   SunPos_X/Y/Z    the sun position (game data +0x431890/94/98)
//   FlareTrig / FlareAlpha / FlareAlphaTrace / FlarDispFlg / FlareFlg /
//   saveViewType / SunflgDispInf / TopSunflgAddr / InitFlareTexture
//
// Rendering contract: flare objects submit DALObjectAdd-equivalent model
// commands to the shared bg model queue (bgDALModelAdd); the render pipeline
// consumes the queue on its own schedule (DGF_NO_RENDER runs drop it), so
// headless runs still exercise every state machine verbatim. The fixed-point
// alpha uses the original's exact constants: 0x1ffffff (2^25-1) and
// 0x2aaaaaab (2^32/6 reciprocal) via a 64-bit signed multiply, clamped to
// [0, 0x80]. The host bridge supplies the PDB model bytes (A/B/C), the zone
// lists, the sun position and the per-index alpha scale; headless/isolation
// runs leave those seams at 0, so the machines run deterministically.
// ─────────────────────────────────────────────────────────────────────────────
#pragma once

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cstddef>

#include "../gamelogic/game_loop.h"

namespace dgf {
namespace fla {

// ── Flare object (objctl-equivalent for the flare slice) ───────────────────
// The original object's render-relevant fields: +0xb0 (A), +0xb4 (B),
// +0xb8 (C) feed the fixed-point alpha (objLinkPdb populates them from the
// PDB model); alpha/rgb/attrs/pos are the obj* setter targets.
struct FObj {
    uint32_t attrs = 0;        // objAttrSet target
    int      alpha = 0;        // objAlpha target
    int      rgb[3] = {};      // objRGB target
    int      pos[3] = {};      // objTransAbs target
    int      b0 = 0;           // +0xb0 (fixed-point A)
    int      b4 = 0;           // +0xb4 (fixed-point B)
    int      b8 = 0;           // +0xb8 (fixed-point C)
    int      pdbIndex = 0;     // objLinkPdb index (type 0..4)
    bool     live = false;
};

// ── FlareState — the original's 0x6ec218..0x6ec25c state block ─────────────
// The RAW 32-bit layout, exactly as in the ARM binary: every pointer slot is
// a uint32_t (the host is 64-bit, so host pointers are 8 bytes and would not
// model the block). The static_asserts lock every field offset (and the block
// size) so any future reordering that breaks the layout is a compile error.
// The individual inline globals below (g_flarePdb, g_flareFlg, ...) are the
// separate host-pointer / int live mirrors; this struct is the raw-image
// layout reference (C-l7-r1: "FlareState block, sizes locked by static_assert").
struct FlareState {
    uint32_t   pdb;           // FlarePdbctl      +0x00 (0x6ec218)
    int32_t    initTexture;   // InitFlareTexture +0x04 (0x6ec21c)
    uint32_t   tbl;           // SunFlareTbl      +0x08 (0x6ec220)
    int32_t    max;           // FlareMax         +0x0c (0x6ec224)
    uint32_t   sunPoly;       // SunPoly          +0x10 (0x6ec228)
    int32_t    _pad;          // +0x14 (0x6ec22c) gap
    uint32_t   objArr[3];     // SunFlareObj      +0x18 (0x6ec230), 3 slots
    int32_t    objMax;        // flareObjMax      +0x24 (0x6ec23c)
    int32_t    sunPos[3];     // SunPos_X/Y/Z     +0x28 (0x6ec240/44/48)
    int32_t    trig;          // FlareTrig        +0x34 (0x6ec24c)
    int32_t    flg;           // FlareFlg         +0x38 (0x6ec250)
    int32_t    alpha;         // FlareAlpha       +0x3c (0x6ec254)
    int32_t    alphaTrace;    // FlareAlphaTrace  +0x40 (0x6ec258)
    int32_t    dispFlg;       // FlarDispFlg      +0x44 (0x6ec25c)
};
static_assert(offsetof(FlareState, initTexture) == 4,  "InitFlareTexture +4");
static_assert(offsetof(FlareState, tbl) == 8,          "SunFlareTbl +8");
static_assert(offsetof(FlareState, max) == 12,         "FlareMax +12");
static_assert(offsetof(FlareState, sunPoly) == 16,     "SunPoly +16");
static_assert(offsetof(FlareState, objArr) == 24,      "SunFlareObj +24");
static_assert(offsetof(FlareState, objMax) == 36,      "flareObjMax +36");
static_assert(offsetof(FlareState, sunPos) == 40,      "SunPos +40");
static_assert(offsetof(FlareState, trig) == 52,        "FlareTrig +52");
static_assert(offsetof(FlareState, flg) == 56,         "FlareFlg +56");
static_assert(offsetof(FlareState, alpha) == 60,       "FlareAlpha +60");
static_assert(offsetof(FlareState, alphaTrace) == 64,  "FlareAlphaTrace +64");
static_assert(offsetof(FlareState, dispFlg) == 68,     "FlarDispFlg +68");
static_assert(sizeof(FlareState) == 0x48,              "FlareState block 0x48");

// ── 16.16 fixed-point packing (the sprite quad words) ──────────────────────
// The original's VectorShift* chain converts a float to 16.16 fixed-point
// with (int)(f * 65536) semantics; the 0x30..0x4c quad words are packed
// 16.16 pairs of these. The L6 sprite system consumes them; this is the
// integer-exact recipe C-l7-r1 (c) pins.
inline int floatTo1616(float f) {
    return static_cast<int>(static_cast<double>(f) * 65536.0);
}

// ── FlareQuadCmd — the packed quad-word emission (0x30..0x4c) ─────────────
// The original's DispSunFlare show path (0x211110 else branch) writes the
// packed 16.16 quad words to each live sprite's 0x30..0x4c, the position
// offsets to 0x18/0x1c, and clears the 0xc hide bit. The sprite handles are
// 32-bit ARM pointers (not portable), so we EMIT the slot ID (record + slot)
// + the words to a draw-callback seam; the L6 RendMap port consumes it and
// writes the words to its sprite. Headless runs capture it in the test.
struct FlareQuadCmd {
    int      recordIdx;  // the SunFlareTbl record index (0..FlareMax-1)
    int      slotIdx;    // the sprite slot within the record (0..3)
    uint32_t w[8];       // the 0x30/0x34/0x38/0x3c/0x40/0x44/0x48/0x4c words
    int      posOffX;    // the 0x18 offset: (iVar7 * size) / 100 + iVar3
    int      posOffY;    // the 0x1c offset: (size * iVar12) / 100 + iVar18
};
using FlareQuadSubmitFn = void(*)(const FlareQuadCmd&);
inline FlareQuadSubmitFn g_flareQuadSubmit = nullptr;

// ── Pools + global mirrors (0x6ec2xx block) ────────────────────────────────
inline FObj         g_objPool[4] = {};
inline int          g_objCount   = 0;
inline FObj*        g_objArr[4]  = {};      // SunFlareObj 0x6ec22c
inline int          g_flareObjMax = 0;      // flareObjMax 0x6ec23c
inline void*        g_flarePdb   = nullptr; // FlarePdbctl 0x6ec218
inline int*         g_sunFlareTbl = nullptr; // SunFlareTbl 0x6ec220 (writable: Init stores the sprite handles at entry+0x20..0x2c)
inline int          g_flareMax   = 0;       // FlareMax 0x6ec224
inline int          g_sunPos[3]  = {0, 0, 0};  // SunPos_X/Y/Z
inline int          g_flareTrig  = 0;       // FlareTrig
inline int          g_flareAlpha = 0;       // FlareAlpha
inline int          g_flareAlphaTrace = 0;  // FlareAlphaTrace
inline int          g_flarDispFlg = 0;      // FlarDispFlg
inline int          g_flareFlg   = 0;       // FlareFlg
inline int          g_saveViewType = 0xffffffff;  // saveViewType
inline const int*   g_sunflgDispInf = nullptr;    // SunflgDispInf (zone cursor)
inline const int*   g_topSunflgAddr = nullptr;    // TopSunflgAddr (zone head)
inline int          g_initFlareTexture = 0;       // InitFlareTexture latch
inline int          g_viewIdxOffset  = 0;         // data_6ec140 (view offset)
inline int          g_sunPolyColor[0x44 / 4] = {}; // the SunPoly colour words
inline int          g_sunPolyToken = 0;           // the SunPoly fast-box token

// ── Host seams (the host bridge supplies these in live runs) ───────────────
inline void*      g_flareTexList  = nullptr; // texture pointer list (pdb+0x10)
inline int        g_flareTexCount = 0;       // texture count (pdb+8)
inline int        g_flareZoneHeadSel = 0;    // (diagram*9 + viewIdx) key
inline const int* g_flareZoneHead = nullptr; // zone list head for that key
inline int        g_flareGameScale[4] = {};  // per-index alpha scale
inline int        g_flareDalTex[5]  = {};    // per-type texture token
inline int        g_flareWin        = 0;     // the flare source win
inline int        g_flareSpriteAttr[4][4] = {}; // sprite attr words (hide bit)

// ── Object lease (openObject/closeObject) ───────────────────────────────────
inline FObj* fOpenObject() {
    FObj* o = &g_objPool[g_objCount < 4 ? g_objCount : 3];
    o->attrs = 0; o->alpha = 0; o->live = true;
    if (g_objCount < 4) ++g_objCount;
    return o;
}
inline void fCloseObject(FObj* o) {
    if (o) { o->live = false; o->attrs = 0; o->alpha = 0; }
}
inline void fObjTransAbs(FObj* o, int x, int y, int z) {
    if (o) { o->pos[0] = x; o->pos[1] = y; o->pos[2] = z; }
}
inline void fObjAlpha(FObj* o, int a) { if (o) o->alpha = a; }
inline void fObjRGB(FObj* o, int r, int g, int b) {
    if (o) { o->rgb[0] = r; o->rgb[1] = g; o->rgb[2] = b; }
}
inline void fObjAttrSet(FObj* o, uint32_t a) { if (o) o->attrs |= a; }
// objLinkPdb: populates +0xb0/+0xb4/+0xb8 from the PDB model at `idx`. The
// host bridge (seam) copies the model bytes into the object; headless runs
// leave them at 0, so the alpha is a deterministic function of 0.
inline void fObjLinkPdb(FObj* o, int idx) {
    if (!o) return;
    o->pdbIndex = idx;
    o->b0 = g_flareGameScale[idx] * 0;   // seam: host writes the real A/B/C
    o->b4 = 0;
    o->b8 = 0;
}

// ── Sprite (entrySprite/cancelSprite) ───────────────────────────────────────
inline void* fEntrySprite() {
    // The sprite handle is host-owned; headless runs use a token. The attr
    // word (hide bit 0x80000000) lives in g_flareSpriteAttr, mirrored here.
    return reinterpret_cast<void*>(0x55000000u + g_objCount);
}
inline void fCancelSprite(int e, int s) { (void)e; (void)s; }

// ── PDB (openPdbID/closePdb/queuePdbFB) ─────────────────────────────────────
// The flare PDB is opened by id 0xffffffff (sentinel: "the current diagram's
// flare PDB"). The host bridge supplies the real PDB; headless runs leave it
// null (the texture/walk loops are no-ops, the machines still run).
inline void* fOpenPdbID(int id, int flags) {
    (void)id; (void)flags;
    return g_flarePdb;   // host seam (the live PDB is assigned by the host)
}
inline void fClosePdb(void** pdb) { if (pdb) *pdb = nullptr; }
inline void fQueuePdbFB(void* pdb, int a, int b) { (void)pdb; (void)a; (void)b; }

// ── Texture (CreateALTexture/ReleaseALTexture/TxmAddTransPacket) ────────────
inline void fCreateALTexture(int i) { (void)i; }   // seam: host owns the GL tex
inline void fReleaseALTexture(int i) { (void)i; }
// ── Host seam: DAL model submission (the "object/resource bridge") ────────
// The render pipeline (the RendMap/L6 follow-up) assigns this to route flare
// model commands into the shared bg queue; headless/isolation runs leave it
// null (the submission is dropped, matching the original DGF_NO_RENDER
// behaviour where the shared queue is dropped), so the machines run verbatim.
struct FlareDalCmd {
    int    win;
    int    texnum;
    int    flagB;
    float  pos[3];
    float  color[4];
};
using FlareDalSubmitFn = void(*)(const FlareDalCmd&);
inline FlareDalSubmitFn g_flareDalSubmit = nullptr;
inline void fTxmAddTransPacket(int i) {
    if (!g_flarePdb) return;
    if (!g_flareDalSubmit) return;   // headless: no render pipeline
    FlareDalCmd m;
    m.win    = g_flareWin;
    m.texnum = 0x500000 + i;          // the flare transparent texture token
    m.pos[0] = static_cast<float>(g_sunPos[0]);
    m.pos[1] = static_cast<float>(g_sunPos[1]);
    m.pos[2] = static_cast<float>(g_sunPos[2]);
    m.flagB  = 1;                     // transparent
    g_flareDalSubmit(m);
}

// ── DAL model command (DALObjectAdd) ────────────────────────────────────────
inline void fDALObjectAdd(const FObj* o) {
    if (!g_flareDalSubmit) return;   // headless: no render pipeline
    FlareDalCmd m;
    m.win    = g_flareWin;
    m.texnum = g_flareDalTex[o->pdbIndex < 5 ? o->pdbIndex : 0];
    m.pos[0] = static_cast<float>(o->pos[0]);
    m.pos[1] = static_cast<float>(o->pos[1]);
    m.pos[2] = static_cast<float>(o->pos[2]);
    m.color[0] = static_cast<float>(o->rgb[0]) * 0.0078125f;
    m.color[1] = static_cast<float>(o->rgb[1]) * 0.0078125f;
    m.color[2] = static_cast<float>(o->rgb[2]) * 0.0078125f;
    m.color[3] = static_cast<float>(o->alpha) * 0.0078125f;
    m.flagB  = 0;
    g_flareDalSubmit(m);
}

// ── Fast box (entryFastBox/cancelPoly) ──────────────────────────────────────
inline void* fEntryFastBox() { g_sunPolyToken = 1; return &g_sunPolyColor[0]; }
inline void  fCancelPoly() { g_sunPolyToken = 0; }

// ── Inputs fed from GameState each frame ────────────────────────────────────
inline int flareViewType() {
    const GameState* gs = nativeGameSession();
    return gs ? gs->userViewType : 0;
}
inline int flareRunDir() {
    const GameState* gs = nativeGameSession();
    return gs ? (gs->train.runDir < 0 ? -1 : 1) : 1;
}
inline int flareGameCondition() {
    const GameState* gs = nativeGameSession();
    return gs ? gs->gameCondition : 0;
}
inline int flareMainRailTagID() {
    const GameState* gs = nativeGameSession();
    return gs ? gs->mainRailTagID : 0;
}
inline int flareDiagramIndex() {
    const GameState* gs = nativeGameSession();
    return gs ? gs->diagramIndex : 0;
}

// ── Fixed-point helpers (the original's exact constants) ────────────────────
// 64-bit signed multiply of the 24-bit reciprocal (0x2aaaaaab) by a 32-bit
// value; returns the high 32 bits (the ARM smull r1_7 / r1_29 / r1_28).
inline int32_t recipHi32(int32_t x) {
    int64_t p = static_cast<int64_t>(0x2aaaaaab) * static_cast<int64_t>(x);
    return static_cast<int32_t>(p >> 32);
}
// The decomp's division idiom: sign(x) - (hi32(0x2aaaaaab * (x<<7)) >> 3) + 0x80.
inline int32_t fpDivBy6(int32_t x) {
    uint32_t shifted = static_cast<uint32_t>(x) << 7;   // ARM wrap, defined
    int32_t hi = recipHi32(static_cast<int32_t>(shifted));
    int32_t sign = (static_cast<int32_t>(shifted) >> 31);
    return sign - (hi >> 3) + 0x80;
}
inline int32_t clampAlpha(int32_t v) {
    if (v < 0) return 0;
    if (v >= 0x80) return 0x80;
    return v;
}

// ── The fixed-point alpha ramp (DispSunFlare 0x211232-0x21128a) ─────────────
// A = SunFlareObj[0]+0xb0, B = SunFlareObj[0]+0xb4, C = SunFlareObj[0]+0xb8.
// Produces a value in [0, 0x80]. Reproduced branch-for-branch from the
// decompile (the exact constants 0x1ffffff / 0x2aaaaaab / 0x80).
inline int32_t flareAlphaRamp(int32_t A, int32_t B, int32_t C) {
    (void)C;   // C gates the 0x202 default in the original; kept as the latch
    uint32_t r2_4 = 0x202;
    if (static_cast<uint32_t>(A + 0x1f) <= 0x2b6) r2_4 = 0x202;
    if (A - 0x10 <= 0)
        r2_4 = static_cast<uint32_t>(static_cast<int64_t>(A - 0x10) * 0x1ffffff);
    int32_t lr_2 = 0;
    if (A - 0x10 >= 0x258) lr_2 = clampAlpha(fpDivBy6(A - 0x268));
    if (B - 0x10 <= 0)
        r2_4 = static_cast<uint32_t>(static_cast<int64_t>(B - 0x10) * 0x1ffffff);
    uint32_t r2_48 = r2_4 << 7;   // ARM wrap, defined
    int32_t hi = recipHi32(static_cast<int32_t>(r2_48));
    int32_t r2_8 = (static_cast<int32_t>(r2_48) >> 31) - (hi >> 3) + 0x80;
    if (r2_8 >= 0x80) r2_8 = 0x80;
    lr_2 = r2_8;
    if (B - 0x10 >= 0x1a4) lr_2 = clampAlpha(fpDivBy6(B - 0x1b4));
    else                   lr_2 = 0x80;
    return lr_2;
}

// ── SunflgDispInf zone walk (DispSunFlare 0x211198-0x2111e0) ────────────────
// 2-word nodes {trigger, railTag}; a node whose trigger == -1 terminates.
// Finds the node whose railTag matches _MainRailTagID and sets FlareTrig to
// its trigger. Advances the SunflgDispInf cursor. `backward` = _RunDir <= 0.
inline void zoneWalkFlare(const int* head, int railTag, bool backward) {
    if (!head) { g_flareTrig = 0; g_sunflgDispInf = head; return; }
    const int* cur = head;
    int trig = head[0];
    if (!backward) {
        // forward: nodes ordered low->high railTag
        while (trig != 0xffffffff) {
            int nextTrig = cur[2];
            if (nextTrig != 0xffffffff && railTag >= cur[1] && railTag <= cur[3]) {
                if (railTag > cur[1]) { cur += 2; trig = nextTrig; continue; }
            }
            break;
        }
    } else {
        // backward: nodes ordered high->low railTag
        const int* first = head;
        while (trig != 0xffffffff) {
            int nextTrig = cur[2];
            if (nextTrig != 0xffffffff && railTag >= cur[1] && railTag <= cur[3]) {
                if (railTag < cur[1]) { cur += 2; trig = nextTrig; continue; }
            }
            if (cur <= first + 2) break;
            cur -= 2; trig = cur[0];
        }
    }
    g_sunflgDispInf = cur;
    g_flareTrig = trig;
}

// ── readSunFlare 0x210c6c ───────────────────────────────────────────────────
// Opens the flare PDB (id 0xffffffff), sets pdb+0x2c = 1, latches
// FlarePdbctl, and tail-calls queuePdbFB(pdb, 0x10, 0x11).
inline void readSunFlareImpl() {
    void* pdb = fOpenPdbID(0xffffffff, 0);
    g_flarePdb = pdb;
    if (pdb) {
        // pdb+0x2c = 1 (the "flare" flag word) — host seam (the live PDB is a
        // host-owned struct; the seam exposes it as int* at +0x2c).
        if (auto* w = static_cast<int*>(pdb)) w[0x2c / 4] = 1;
    }
    fQueuePdbFB(g_flarePdb, 0x10, 0x11);   // tail call
}

// ── FreeSunFlare 0x210c94 ───────────────────────────────────────────────────
// Closes the PDB and releases the AL textures (if InitFlareTexture).
// Preserve the PDB handle locally before close so the texture-release path
// still sees it (the close nulls the global).
inline void freeSunFlareImpl() {
    void* pdb = g_flarePdb;
    fClosePdb(&g_flarePdb);
    if (g_initFlareTexture != 0) {
        g_initFlareTexture = 0;
        (void)pdb;   // textures released from the seam's tex count
        for (int i = 0; i < g_flareTexCount; ++i) fReleaseALTexture(i);
    }
}

// ── InitSunFlare 0x210cd4 ───────────────────────────────────────────────────
// Per-diagram init: textures, SunFlareTbl walk (FlareMax), flare objects
// (<=3), sprites (<=4 per entry), final state.
inline void initSunFlareImpl() {
    // Texture init loop (CreateALTexture + TxmAddTransPacket per texture).
    if (g_flareTexCount != 0) {
        for (int i = 0; i < g_flareTexCount; ++i) {
            if (g_initFlareTexture == 0) fCreateALTexture(i);
            fTxmAddTransPacket(i);
        }
        g_initFlareTexture = 1;
    }
    g_flareMax = 0;
    // SunFlareTbl walk: count the entries (first word >= 0) until a word < 0.
    // Entry stride is 0xc words (48 bytes); the count word is at entry+0.
    int* tbl = g_sunFlareTbl;
    if (tbl && tbl[0] >= 0) {
        int count = 1;
        const int* p = tbl + 0xc;
        while (p && p[0] >= 0) { ++count; p += 0xc; }
        g_flareMax = count;
    }
    // Flare object loop: open <=3 objects, link to the PDB, set alpha/rgb/
    // attrs from the descriptor (tbl+0x18/4 + i), add to the DAL.
    g_flareObjMax = 0;
    for (int i = 0; i < 3; ++i) {
        const int* desc = tbl ? (tbl + 0x18 / 4 + i) : nullptr;
        if (!desc || desc[0] == 0) break;
        FObj* o = fOpenObject();
        g_objArr[g_flareObjMax] = o;
        fObjLinkPdb(o, desc[0]);
        fObjAlpha(o, desc[1]);
        fObjRGB(o, desc[2], desc[3], desc[4]);
        fObjAttrSet(o, static_cast<uint32_t>(desc[5]));
        int type = desc[0];
        if (type >= 0 && type <= 4) fDALObjectAdd(o);
        g_flareObjMax = i + 1;
    }
    // SunPos from the host seam (game data +0x431890/94/98).
    // Sprite init: the entry[1] ([1] selector) chooses the slot count:
    // 0 -> 4 sprites (words 8..11), else 1 sprite (word 8, words 9..11 zeroed).
    // The created handles are stored in the entry (words 8..11) so the
    // show-path can read them (a zero handle = skip that slot).
    if (g_flareMax > 0) {
        for (int e = 0; e < g_flareMax; ++e) {
            int* entry = tbl + e * 0xc;
            int n = (entry[1] == 0) ? 4 : 1;
            for (int s = 0; s < 4; ++s) {
                if (s < n) {
                    fEntrySprite();
                    entry[8 + s] = 1;   // nonzero flag (sprite created)
                    g_flareSpriteAttr[e < 4 ? e : 3][s] = 0;
                } else {
                    entry[8 + s] = 0;   // zero the unused slots
                }
            }
        }
    }
    // Final state.
    g_flareTrig = 0;
    g_flareAlpha = 0;
    g_flareAlphaTrace = 0;
    g_flarDispFlg = 0;
    g_flareFlg = 1;
    g_saveViewType = 0xffffffff;
}

// ── EndSunFlare 0x211054 ────────────────────────────────────────────────────
// Closes the objects, cancels the sprites (<=4 per entry), cancels the poly,
// releases the textures, FlareFlg = 0.
inline void endSunFlareImpl() {
    for (int i = 0; i < g_flareObjMax; ++i) fCloseObject(g_objArr[i]);
    if (g_flareMax > 0 && g_sunFlareTbl) {
        for (int e = 0; e < g_flareMax; ++e) {
            int* entry = g_sunFlareTbl + e * 0xc;
            int n = (entry[1] == 0) ? 4 : 1;
            for (int s = 0; s < n; ++s) {
                if (entry[8 + s] != 0) fCancelSprite(e, s);
                entry[8 + s] = 0;   // zero the slot handle
            }
        }
    }
    fCancelPoly();
    if (g_initFlareTexture != 0) {
        g_initFlareTexture = 0;
        for (int i = 0; i < g_flareTexCount; ++i) fReleaseALTexture(i);
    }
    g_flareFlg = 0;
}

// ── DispSunFlare 0x211110 (the per-frame driver) ───────────────────────────
inline void dispSunFlareImpl() {
    if (g_flareFlg == 0) return;
    int gameCond = flareGameCondition();
    if (static_cast<uint32_t>(gameCond) & 0x10000u) return;   // bit-16 gate ((gc<<15)<0), UB-free
    const int view = flareViewType();
    if (g_saveViewType != view) {
        // View change: select the zone list head (host seam) and walk it.
        int r4_2 = g_viewIdxOffset << 1;
        if (view == 3) r4_2 += 1;
        g_flareZoneHeadSel = flareDiagramIndex() * 9 + r4_2;
        const int* head = g_flareZoneHead;   // host seam for that key
        g_sunflgDispInf = head;
        g_topSunflgAddr = head;
        if (head != nullptr) zoneWalkFlare(head, flareMainRailTagID(), flareRunDir() <= 0);
        else                 g_flareTrig = 0;
        g_saveViewType = view;
    }
    // Set each flare object's translation to the sun position.
    for (int i = 0; i < g_flareObjMax; ++i)
        fObjTransAbs(g_objArr[i], g_sunPos[0], g_sunPos[1], g_sunPos[2]);
    // Fixed-point alpha ramp from the first object's A/B/C.
    int32_t A = 0, B = 0, C = 0;
    if (g_flareObjMax > 0) { A = g_objArr[0]->b0; B = g_objArr[0]->b4; C = g_objArr[0]->b8; }
    int32_t lr_2 = flareAlphaRamp(A, B, C);
    int r0_2;
    if (g_flarDispFlg != 0 && g_flareTrig == 1) { r0_2 = lr_2; g_flareAlpha = lr_2; }
    else                                        { r0_2 = 0;    g_flareAlpha = 0; }
    // Low-pass: FlareAlphaTrace += (FlareAlpha - FlareAlphaTrace) / 10.
    g_flareAlphaTrace = ((r0_2 - g_flareAlphaTrace) << 2) / 0xa + g_flareAlphaTrace;
    // Per-object alpha (for i in 1..flareObjMax), scaled by the per-index
    // game-data factor (host seam).
    for (int i = 1; i < g_flareObjMax; ++i) {
        int32_t r2_14 = static_cast<int32_t>(g_flareAlphaTrace) * 0x50;
        int32_t r8_3 = ((r2_14 + 0x7f) >> 7) + 0x30;
        int64_t r1_9 = static_cast<int64_t>(g_flareGameScale[i & 3]) * r8_3;
        int32_t r1_10 = static_cast<int32_t>(r1_9);
        if (r1_9 >= 0) r1_10 = static_cast<int32_t>(r1_9 + 0x7f);
        fObjAlpha(g_objArr[i], r1_10 >> 7);
    }
    // Sun-polygon colour update (the original's exact quadratic fade).
    int32_t r8_5 = A - 0x13c;   if (r8_5 < 0) r8_5 = -r8_5;
    int32_t r3_14 = B - 0xe2;   if (r3_14 < 0) r3_14 = -r3_14;
    int32_t r9_3 = (0x12c * r3_14) / 0xd2;
    int64_t r8_6 = static_cast<int64_t>(r9_3) * r9_3 +
                   static_cast<int64_t>(r8_5) * r8_5;
    const int64_t kMax = 0x32000;   // the __elf_symbol_table[0x1ea] constant
    if (r8_6 >= kMax) r8_6 = kMax;
    int64_t r8_10 = static_cast<int64_t>(g_flareAlphaTrace) * (kMax - r8_6) * 0x18 / 0x32000;
    int32_t r8s = r8_10 >= 0 ? static_cast<int32_t>((r8_10 + 0x7f) >> 7)
                             : static_cast<int32_t>(r8_10 >> 7);
    int32_t r8_13 = (r8s & 0xff) << 0x18;
    int& pc1c = g_sunPolyColor[0x1c / 4];
    int& pc28 = g_sunPolyColor[0x28 / 4];
    int& pc34 = g_sunPolyColor[0x34 / 4];
    int& pc40 = g_sunPolyColor[0x40 / 4];
    pc1c = r8_13 | (pc1c & 0xffffff);
    pc28 = r8_13 | (pc28 & 0xffffff);
    pc34 = r8_13 | (pc34 & 0xffffff);
    pc40 = r8_13 | (pc40 & 0xffffff);
    if (g_flareAlphaTrace == 0) {
        // Hide path: set the 0x80000000 attr bit on each sprite of each entry.
        for (int e = 0; e < g_flareMax && e < 4; ++e)
            for (int s = 0; s < 4; ++s)
                g_flareSpriteAttr[e][s] |= 0x80000000;
    } else {
        // Show path: emit the packed quad words (the 0x30..0x4c words) to the
        // draw-callback seam (the L6 RendMap port writes them to the sprite).
        // The original's exact math (DispSunFlare 0x211110 else branch).
        const int32_t x = A, y = B;          // the flare object's projected coords
        const int32_t iVar3  = x - 0x10;
        const int32_t iVar18 = y - 0x10;
        const int32_t iVar7  = (0x268 - x) - iVar3;   // the 0x18 offset base
        const int32_t iVar12 = (0x1b4 - y) - iVar18;  // the 0x1c offset base
        const float fVar19 = static_cast<float>(g_flareAlphaTrace) * 0.8f;
        for (int e = 0; e < g_flareMax; ++e) {
            const int* rec = g_sunFlareTbl + e * 0xc;   // the record (0xc words = 0x30)
            // Record layout (word index = byte offset / 4):
            //   rec[1]=+0x04 [1] (0 -> 4 sprites, else 1), rec[2]=+0x08 size,
            //   rec[4]=+0x10 z, rec[5]=+0x14 flag, rec[6]=+0x18 x, rec[7]=+0x1c y,
            //   rec[8..11]=+0x20..+0x2c the 4 slot handles (0 = skip).
            const int size = rec[2], z = rec[4], flag = rec[5];
            const int sx = rec[6], sy = rec[7];
            const int nSlots = (rec[1] == 0) ? 4 : 1;
            for (int s = 0; s < nSlots; ++s) {
                if (rec[8 + s] == 0) continue;   // the slot handle (skip if 0)
                const int32_t scaledZ = static_cast<int32_t>(fVar19 * static_cast<float>(z));
                const int syShift = (s & 1) ? 8 : 0x10;   // slots 1/3: sy<<8,  sx<<0x10
                const int sxShift = (s & 1) ? 0x10 : 8;   // slots 0/2: sy<<0x10, sx<<8
                const uint64_t vZ  = static_cast<uint64_t>(static_cast<uint32_t>(scaledZ)) << 0x18;
                const uint64_t vSy = static_cast<uint64_t>(static_cast<uint32_t>(sy)) << syShift;
                const uint64_t vSx = static_cast<uint64_t>(static_cast<uint32_t>(sx)) << sxShift;
                const uint32_t lo = static_cast<uint32_t>(vZ) | static_cast<uint32_t>(vSy) |
                                    static_cast<uint32_t>(vSx) | static_cast<uint32_t>(flag);
                const uint32_t hi = static_cast<uint32_t>(vZ >> 0x20) |
                                    static_cast<uint32_t>(vSy >> 0x20) |
                                    static_cast<uint32_t>(vSx >> 0x20) |
                                    (static_cast<uint32_t>(flag) >> 0x1f);
                FlareQuadCmd cmd;
                cmd.recordIdx = e;
                cmd.slotIdx = s;
                cmd.w[0] = lo; cmd.w[1] = hi; cmd.w[2] = lo; cmd.w[3] = hi;
                cmd.w[4] = lo; cmd.w[5] = hi; cmd.w[6] = lo; cmd.w[7] = hi;
                cmd.posOffX = (iVar7 * size) / 100 + iVar3;
                cmd.posOffY = (size * iVar12) / 100 + iVar18;
                g_flareSpriteAttr[e & 3][s] &= ~0x80000000;   // clear the 0xc hide bit
                if (g_flareQuadSubmit) g_flareQuadSubmit(cmd);
            }
        }
    }
}

}  // namespace fla

}  // namespace dgf
