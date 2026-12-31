// Env-gated trace (DGF_WEATHER_DEBUG=1) — the DGF_BG_DEBUG precedent; prints
// the rain/fog lifecycle transitions in live runs (state changes only).
#include <cstdarg>
#include <cstdio>
inline bool weatherTraceEnabled() {
    static const bool on = [] {
        const char* e = std::getenv("DGF_WEATHER_DEBUG");
        return e && e[0] == '1';
    }();
    return on;
}
inline void weatherTrace(const char* fmt, ...) {
    if (!weatherTraceEnabled()) return;
    va_list ap;
    va_start(ap, fmt);
    std::vfprintf(stderr, fmt, ap);
    va_end(ap);
    std::fputc('\n', stderr);
}

// ─────────────────────────────────────────────────────────────────────────────
// weather.h — clean-room port of the original's rain/fog particle family
// (the FallRain family, BLOCK_J_RENDERING.md §385-470 + BLOCK_K_SOUND.md).
//
// Ported functions (original anchors):
//   OnFallRain      0x1caefd   — tunnel event: rain active flag 0x6d43e8 -> 1
//   OffFallRain     0x1caf19   — tunnel event: rain active flag -> 0
//   RestartFallRain 0x1caf2d   — visual-only pool reset (hide + states -> 1)
//   EndFallRain     0x1cb0e5   — teardown: hide/close the 10 particle objects
//   InitFallRain    0x1cb1c1   — per-diagram init: pools, active flags, gate
//   DispFallRain    0x1cb395   — per-frame driver: zone lookup, intensity
//                                ramp, streak angle, 4-state particle dispatch
// Internal particle handlers (unnamed statics in the original):
//   DispRain_init   0x1ca9dc   RainFunc[1] — raindrop spawn
//   DispRain_fall   0x1ca928   RainFunc[2] — raindrop animation (parallax)
//   DispFog_init    0x1cac54   FogFunc[1]  — fog-patch spawn
//   DispFog_fall    0x1cae1c   FogFunc[2]  — fog-patch animation
//   DispRain_erase  0x1cae84   RainFunc[3]/FogFunc[3] — despawn (shared)
// Dispatch tables verbatim: RainFunc @0x429740 = {0, 0x1ca9dd, 0x1ca929,
//   0x1cae85}; FogFunc @0x429750 = {0, 0x1cac55, 0x1cae1d, 0x1cae85}.
//
// Data anchors:
//   rain_tbl        0x4296d4   {diagram_id, dirA list, dirB list} x8, -1 term
//   zone lists      0x5bc0d0+   {flag, railTag} 2-word nodes, -1 flag end
//   raininf         0x6d4424   4 slots x 0x2c (ends exactly at foginf)
//   foginf          0x6d44d4   6 slots x 0x2c
// Globals (0x6d43xx block): rainfall lag vec 43d0/43d4/43d8, rainLive 43e0,
//   fogLive 43e4, rainOn 43e8, zoneOn 43ec, lineState 43f0, lagDelta
//   43f4/43f8/43fc, streakAngle 4404, rainDirCnt 4408/440c, fogDirCnt
//   4410/4414, intensity 4418, lastRunDist 441c, RainPdbctl 4420.
//
// Rendering contract: particles submit DALObjectAdd-equivalent model commands
// to the shared bg model queue (bgDALModelAdd); DGF_NO_RENDER builds drop the
// queue, so headless runs still exercise every state machine verbatim.
// ─────────────────────────────────────────────────────────────────────────────
#pragma once

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>

#include "../gamelogic/game_loop.h"
#include "../gamelogic/libc_rand.h"   // the original's libc rand() stream (getRand 0x1b1c94 = rand() % n)
#include "../graphics/math.h"         // sceVu0RotMatrix / sceVu0MulMatrix: the spawn matrices
#include "../graphics/vmla.h"         // vmlaf: the VFP chained multiply-add
#include "bg_renderer.h"  // bgDALModelAdd (DALObjectAdd equivalent)

namespace dgf {
namespace wea {

// ── Particle object (objctl-equivalent for the weather slice) ───────────────
struct WObj {                  // openObject/closeObject lease
    uint32_t attrs = 0;        // attr bits (0x20000000 = hidden)
    float    pos[3] = {};      // objTransAbs position
    float    rot[3] = {};      // objRotAbsF rotation (x, y, z)
    uint8_t  rgba[4] = {};     // objRGBA base color + alpha flag
    bool     live = false;
};
enum : uint32_t { kAttrHide = 0x20000000 };

inline WObj g_objPool[12];     // 4 rain + 6 fog = 10 in use
inline int  g_objCount = 0;
inline WObj* wOpenObject() {
    WObj* o = &g_objPool[g_objCount++];
    o->attrs = 0;
    o->rgba[0] = o->rgba[1] = o->rgba[2] = 0x80;
    o->live = true;
    return o;
}
inline void wCloseObject(WObj* o) {
    if (o) { o->live = false; o->attrs = 0; o->pos[0] = o->pos[1] = o->pos[2] = 0.0f; }
}
inline void objAttrSet(WObj* o, uint32_t b)   { if (o) o->attrs |= b; }
inline void objAttrReset(WObj* o, uint32_t b) { if (o) o->attrs &= ~b; }
inline void objTransAbs(WObj* o, float x, float y, float z) {
    if (o) { o->pos[0] = x; o->pos[1] = y; o->pos[2] = z; }
}
inline void objRotAbsF(WObj* o, float x, float y, float z) {
    if (o) { o->rot[0] = x; o->rot[1] = y; o->rot[2] = z; }
}
inline void objRGBA(WObj* o, int r, int g, int b, int a) {
    if (o) { o->rgba[0] = (uint8_t)r; o->rgba[1] = (uint8_t)g;
             o->rgba[2] = (uint8_t)b; o->rgba[3] = (uint8_t)a; }
}

// ── VU0-style 4x4 math (sceVu0* equivalents; column convention: p' = M·p,
//    translation sits in m[0][3]/m[1][3]/m[2][3]) ────────────────────────────
inline void wUnit(float m[16]) {                       // sceVu0UnitMatrix
    for (int i = 0; i < 16; ++i) m[i] = 0.0f;
    m[0] = m[5] = m[10] = m[15] = 1.0f;
}
inline void wMul(float d[16], const float a[16], const float b[16]) {  // d = a·b
    float t[16];
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c)
            t[r * 4 + c] = a[r * 4 + 0] * b[0 * 4 + c] +
                           a[r * 4 + 1] * b[1 * 4 + c] +
                           a[r * 4 + 2] * b[2 * 4 + c] +
                           a[r * 4 + 3] * b[3 * 4 + c];
    std::memcpy(d, t, sizeof t);
}
inline void wRotAxis(float d[16], const float s[16], const float axis[3]) {
    // sceVu0RotMatrix(Rdst, Rsrc, V): rotate by |V| radians about V/|V|.
    const float len = std::sqrt(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]);
    float ux = 0.0f, uy = 0.0f, uz = 0.0f, th = 0.0f;
    if (len > 1e-7f) { ux = axis[0] / len; uy = axis[1] / len; uz = axis[2] / len; th = len; }
    const float c = std::cos(th), s2 = std::sin(th);
    const float K[16] = {
        c + ux * ux * (1 - c),        ux * uy * (1 - c) - uz * s2,  ux * uz * (1 - c) + uy * s2, 0,
        uy * ux * (1 - c) + uz * s2,  c + uy * uy * (1 - c),        uy * uz * (1 - c) - ux * s2, 0,
        uz * ux * (1 - c) - uy * s2,  uz * uy * (1 - c) + ux * s2,  c + uz * uz * (1 - c),       0,
        0, 0, 0, 1,
    };
    wMul(d, K, s);
}

// ── RNG: the original's getRand 0x1b1c94 (rand() % n) and getRandom 0x1b1ca8 (q = rand() % n, then the sign draw rand() % 0x14 > 10 negates q) on the process-wide libc stream
// of the shipped binary (gamelogic/libc_rand.h; native_ports.h getRandom reads the same order). g_randFn is the tests' hook.
inline int (*g_randFn)(int) = nullptr;  // test hook; null -> the libc stream
inline int randInt(int bound) {
    if (g_randFn) return g_randFn(bound);
    return bound > 0 ? libcrand::getRand(bound) : 0;
}
inline int randSign(const int n) {       // getRandom: the value first, then the sign draw (two statements: the order of the two rand() calls is the original's)
    const int q = randInt(n);
    const int s = randInt(0x14);
    return s > 10 ? -q : q;
}
inline float signedFloat(int x) {       // VectorSignedToFloat(x, fpscr rm):
    return static_cast<float>(x);       //   signed int -> float, no scaling
}
// vmls.f32 Sd, Sn, Sm: Sd - Sn * Sm with the product rounded first (graphics/vmla.h: the chained VFP forms).
inline float vmlsChained(float a, float b, float c) {
    volatile float p = a * b;
    return c - p;
}

// The camera block of the main window (HwgpMain's Win0 camera at H_WIN+0x14) the spawn handlers read: DispRain_init 0x1ca9dc / DispFog_init 0x1cac54 copy the view matrix (camera+0x30, 3x4) into a
// matrix whose translation they replace with the camera position (camera+0x20 / 0x24 / 0x28), then place the particle at C * (R * (0, 0, d)). The renderer publishes the cab chain's block
// (the BaseVector-relative eye and the sceVu0CameraMatrix of the frame) once per drawn frame (gl_renderer.h); no block yet -> nothing spawns.
struct CamSeam {
    bool  valid = false;
    float view[12] = {};   // camera+0x30, the top 3 rows (row-major, translation in column 3)
    float eye[3] = {};     // camera+0x20 / +0x24 / +0x28
};
inline CamSeam g_cam;
inline void publishCamera(const float view3x4[12], const float eye[3]) {
    std::memcpy(g_cam.view, view3x4, sizeof g_cam.view);
    std::memcpy(g_cam.eye, eye, sizeof g_cam.eye);
    g_cam.valid = true;
}

// ── Particle slot (0x2c-byte stride; field offsets verbatim) ────────────────
struct RainSlot {
    WObj* obj = nullptr;      // +0x00
    float baseX = 0.0f;       // +0x04
    float baseY = 0.0f;       // +0x08
    float baseZ = 0.0f;       // +0x0c
    float targetExtent = 0;   // +0x10
    float fallSpeed = 0.0f;   // +0x14
    int   dirIndex = 0;       // +0x18
    float driftX = 0.0f;      // +0x1c
    float driftZ = 0.0f;      // +0x20
    int   state = 0;          // +0x24 (0 idle / 1 spawn-pending / 2 falling / 3 expire)
    float fallAccum = 0.0f;   // +0x28
};
// state 0: never dispatched; 1: spawn pending; 2: falling; 3: erase next frame.

// ── Pools + global mirrors ───────────────────────────────────────────────────
inline RainSlot raininf[4];   // 0x6d4424 (4 slots x 0x2c; ends at foginf)
inline RainSlot foginf[6];    // 0x6d44d4 (6 slots x 0x2c)

inline int   rainOn    = -1;      // 0x6d43e8 (tunnel-driven active flag)
inline int   zoneOn    = -1;      // 0x6d43ec (per-diagram zone flag)
inline int   rainLive  = 0;       // 0x6d43e0
inline int   fogLive   = 0;       // 0x6d43e4
inline int   lineState = 0;       // 0x6d43f0 (fog alpha near-station gate)
inline float lagX = 0.0f, lagY = 0.0f, lagZ = 0.0f;   // 0x6d43f4/_f8/_fc
inline float streakAngle = 0.0f;   // 0x6d4404
inline int   rainDirCnt[2] = {0, 0};  // 0x6d4408 / 0x6d440c
inline int   fogDirCnt[2]  = {0, 0};  // 0x6d4410 / 0x6d4414
inline int   intensity     = 0;       // 0x6d4418 (0..0x14 ramp)
inline float lastRunDist   = 0.0f;    // 0x6d441c
inline int   pdbActive     = 0;       // 0x6d4420 RainPdbctl (setActive)
inline float rainfallVec[3] = {0.0f, 0.0f, 0.0f};   // 0x6d43d0/_d4/_d8 (lagged)
inline int   saveViewMode  = -1;      // SaveViewMode (view-change latch)
inline const void* rainWgp = nullptr; // RainWgpAddr / HwgpRain wingroup
inline int   rainMeta      = 2;       // diagram metadata +0x04 (< 2 disables)
// Render-side accessors (G5): the GL layer draws real streaks from this
// state — intensity ramp, streak angle, and a deterministic swirl seed.
// The visible flag is view-selected (activeFlag): the cab keys on the
// tunnel-driven rainOn, outer views on the zone-walk-driven zoneOn — so
// the W-key wide view actually follows the per-section rain zones.
inline bool rainVisible() {
    if (std::getenv("DGF_NO_RAIN")) return false;  // isolation A/B (cycle 228)
    // View-selected flag: the cab keys on the tunnel-driven rainOn, outer
    // views on the zone-walk zoneOn — the wide view follows the zones.
    const GameState* gs = nativeGameSession();
    const int viewFlag = (gs && gs->userViewType != 0) ? zoneOn : rainOn;
    return pdbActive != 0 && viewFlag > 0 && intensity > 0;
}
inline int  rainIntensity() { return intensity; }
inline float rainAngleDeg() { return streakAngle * 57.2957795f; }

// ── Embedded original tables (verbatim .rodata/.data dumps) ─────────────────
// rain_tbl @0x4296d4: {diagram_id, dirA list id, dirB list id} x8, {-1,0,0}.
// List ids index kZoneLists[]. Original list addresses in comments:
//   diag 0x02 -> 0x5bc590 A (B none); 0x0a -> 0x5bc4e8 A / 0x5bc408 B;
//   0x1b -> 0x5bc328 A; 0x20 -> 0x5bc2e8 A; 0x21 -> 0x5bc2c0 A / 0x5bc258 B;
//   0x25 -> 0x5bc248 A / 0x5bc200 B; 0x34 -> 0x5bc180 A; 0x39 -> 0x5bc0d0 A.
inline const int kRainTbl[9][3] = {
    { 0x02, 0, -1 },
    { 0x0a, 1, 2 },
    { 0x1b, 3, -1 },
    { 0x20, 4, -1 },
    { 0x21, 5, 6 },
    { 0x25, 7, 8 },
    { 0x34, 9, -1 },
    { 0x39, 10, -1 },
    { -1, 0, 0 },
};
// Zone node lists: 2-word nodes {flag, railTag}, one pair per line; a node
// whose flag == -1 terminates its list. Bytes verbatim from the binary.
inline const int kA2List[]   = { 1,0x4ad,  0,0x22ae,  1,0x234e, 0,0x270e,  1,0x284f, 0,0x2d4e,  -1,0 };  // 0x5bc590
inline const int kA10ListA[] = { 0,0x2d6d, 1,0x2cfa,  0,0x29d6, 1,0x2937,  0,0x2854, 1,0x2758,
                                 0,0x22f8, 1,0x2258,  0,0x1e97, 1,0x1dfa,  0,0x153c, 1,0x149c,
                                 0,0x135c, 1,0x12bc,  0,0xf9d,  1,0xefd,   0,0x8be,  1,0x81e,
                                 0,0x4fe,  1,0x45e,  -1,0 };                        // 0x5bc4e8
inline const int kA10ListB[] = { 1,0x45ee, 0,0x3d30,  1,0x3c90, 0,0x3ab1,  1,0x3a10, 0,0x30b3,
                                 1,0x3015, 0,0x2ed4,  1,0x2e35, 0,0x2bba,  1,0x2a79, 0,0x2938,
                                 1,0x27f8, 0,0x2618,  1,0x2578, 0,0x2202,  1,0x21e5, 0,0x1fd8,
                                 1,0x1e98, 0,0x1d5a,  1,0x1c19, 0,0x1997,  1,0x18f7, 0,0x10db,
                                 1,0x1073, 0,0xa97,   1,0x9f6, -1,0 };                       // 0x5bc408
inline const int kA1bList[]  = { 0,0x68d9, 1,0x6891,  0,0x6392, 1,0x62f2,  0,0x5ad2, 1,0x5a31,
                                 0,0x55d2, 1,0x5492,  0,0x50d2, 1,0x5032,  0,0x4d12, 1,0x4c5a,
                                 0,0x48b2, 1,0x4812,  0,0x4485, 1,0x43b1,  0,0x4092, 1,0x3f52,
                                 0,0x3c32, 1,0x3b92,  0,0x3872, 1,0x3732,  0,0x34b2, 1,0x3413,
                                 0,0x30f3, 1,0x2fb4,  0,0x2389, -1,0 };                      // 0x5bc328
inline const int kA20List[]  = { 1,0x441,  0,0x622,   1,0x6c2,  0,0xa68,   1,0xa82,  0,0xf83,
                                 1,0x1022, -1,0 };                                          // 0x5bc2e8
inline const int kA21ListA[] = { 0,0x1881, 1,0x18e2,  0,0x24c3, 1,0x2563,  -1,0 };           // 0x5bc2c0
inline const int kA21ListB[] = { 1,0x477,  0,0xa87,   1,0xa9e,  0,0x1377,  1,0x1417, 0,0x1a00,
                                 1,0x1a31, 0,0x2317,  1,0x23b7, 0,0x23e9,  1,0x23fd, 0,0x2638,
                                 -1,0 };                                                     // 0x5bc258
inline const int kA25ListA[] = { 1,0x2679, -1,0 };                                          // 0x5bc248
inline const int kA25ListB[] = { 0,0x24e4, 1,0x2442,  0,0x12cb, 1,0x122b,  0,0xd54,  1,0xc8c,
                                 0,0xad3,  1,0xaac,  -1,0 };                                 // 0x5bc200
inline const int kA34List[]  = { 1,0x437,  0,0x9e5,   1,0xa85,  0,0x2e23,  1,0x2ec3, 0,0x3948,
                                 1,0x3964, 0,0x4185,  1,0x4225, 0,0x4684,  1,0x4724, 0,0x4b84,
                                 1,0x4c24, 0,0x54e6,  1,0x5585, -1,0 };                      // 0x5bc180
inline const int kA39List[]  = { 1,0x60b5, 0,0x4c63,  1,0x4b24, 0,0x46c4,  1,0x4624, 0,0x41c2,
                                 1,0x4122, 0,0x39a4,  1,0x3904, 0,0x3227,  1,0x3187, 0,0x2f08,
                                 1,0x2dc8, 0,0x232d,  1,0x2289, 0,0x1ce6,  1,0x1c46, 0,0x1564,
                                 1,0x14c4, 0,0xa2f,   1,0x990,  -1,0 };                      // 0x5bc0d0
inline const int* kZoneLists[11] = {
    kA2List, kA10ListA, kA10ListB, kA1bList, kA20List, kA21ListA, kA21ListB,
    kA25ListA, kA25ListB, kA34List, kA39List,
};

// RainFunc/FogFunc jump tables (original fn addresses; our handlers below):
//   RainFunc[state] -> {skip, spawn 0x1ca9dc, fall 0x1ca928, erase 0x1cae84}
//   FogFunc[state]  -> {skip, spawn 0x1cac54, fall 0x1cae1c, erase 0x1cae84}

// ── Inputs fed from GameState each frame (see disp()) ──────────────────────
// ViewType == 0 is the cab/lean view; non-zero views consult zone lists.
inline int weatherViewType() {
    const GameState* gs = nativeGameSession();
    return gs ? gs->userViewType : 0;
}
inline int weatherRunDir() {          // _RunDir (1 forward / -1 backward)
    const GameState* gs = nativeGameSession();
    return gs ? (gs->train.runDir < 0.0f ? -1 : 1) : 1;
}
inline float weatherRunMove() {       // _RunMove (per-frame movement)
    const GameState* gs = nativeGameSession();
    return gs ? gs->train.runMove : 0.0f;
}
inline float weatherRunDist() {       // RunDist
    const GameState* gs = nativeGameSession();
    return gs ? gs->train.runDist : 0.0f;
}
inline float weatherDistNext() {      // DistNext
    const GameState* gs = nativeGameSession();
    return gs ? gs->distNext : 250.0f;
}
inline int weatherDiagramId() {       // diagram_global_index_00
    const GameState* gs = nativeGameSession();
    // The diagram ids ARE the rain-table keys (global: Yamanote 0..10,
    // Chuo 11..25, Osaka 26..38, Tokaido 39+; the table lists
    // {2,10,27,32,33,37,52,57}). The old +1 shifted EVERY row by one, so
    // the DispFallRain zone walk never matched any rain diagram — the
    // pools armed (arm keys on dia->diagramId directly) but no zone list
    // ever ran (live-fixed 2026-08-10: the osa-1 capture, diagramId=27,
    // showed a dry cab; the walk keyed 28).
    return gs ? gs->diagramIndex : 0;
}
inline bool weatherRoutePos(float out[3]) {  // trRilRoutePosToVector equivalent
    const GameState* gs = nativeGameSession();
    if (!gs) return false;
    if (gs->route.binding && gs->route.hasPositionXYZ) {
        const int   rid  = gs->route.position.routeId;
        const float dist = gs->route.position.dist;
        if (gs->route.binding->samplePosition(rid, dist, out)) return true;
    }
    out[0] = gs->route.positionXYZ[0];
    out[1] = gs->route.positionXYZ[1];
    out[2] = gs->route.positionXYZ[2];
    return gs->route.hasPositionXYZ;
}
inline float weatherCamYaw() {        // from the bg environment camera
    return bgstate::g_bgRendRoty;
}
inline float weatherCamY() {          // WgpGetWin0(HwgpMain)+0x14 -> +0x24
    const GameState* gs = nativeGameSession();
    return gs ? gs->route.positionXYZ[1] : 0.0f;
}

// dispFallRain helper: view-selected active flag (43ec vs 43e8).
inline int activeFlag() {
    const int view = weatherViewType();
    return (view != 0) ? zoneOn : rainOn;
}

// ── Particle handlers (original bodies, against our WObj pool) ──────────────
inline void eraseSlot(RainSlot* p) {  // DispRain_erase 0x1cae84 (shared)
    if (!p) return;
    objAttrSet(p->obj, kAttrHide);
    p->state = 1;
    p->dirIndex = 0;
    p->baseX = p->baseY = p->baseZ = 0.0f;
    p->driftX = p->driftZ = 0.0f;
    p->fallAccum = p->fallSpeed = 0.0f;
    p->targetExtent = 0.0f;
}

// The spawn matrix of DispRain_init 0x1ca9dc / DispFog_init 0x1cac54 (Ghidra and Binary Ninja agree): C = the camera block's view matrix (camera+0x30, ALMatrixImp::Assign44) with its translation replaced by the
// camera position (camera+0x20 / 0x24 / 0x28); R = Unit rotated by sceVu0RotMatrix(R, R, (0, angle, 0)); T = Unit with T[2][3] = distance; T = R * T (sceVu0MulMatrix), T = C * T; the particle's
// baseX / baseZ are T's m[0][3] / m[2][3]. `angle` = (float)(rotInt * sign) * 0.017453292f (0x3c8efa35).
inline void spawnMatrix(const CamSeam& cam, int rotInt, int sign, float distance, float outPos[2]) {
    gfx::ALMatrix C, R, T;
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 4; ++c) C.m[r][c] = cam.view[r * 4 + c];
    C.m[0][3] = cam.eye[0];
    C.m[1][3] = cam.eye[1];
    C.m[2][3] = cam.eye[2];
    gfx::sceVu0UnitMatrix(R);
    gfx::sceVu0UnitMatrix(T);
    const float angle = signedFloat(rotInt * sign) * 0.017453292f;
    gfx::sceVu0RotMatrix(0.0f, angle, 0.0f, R, R);
    T.m[2][3] = distance;
    gfx::sceVu0MulMatrix(T, R, T);
    gfx::sceVu0MulMatrix(T, C, T);
    outPos[0] = T.m[0][3];
    outPos[1] = T.m[2][3];
}

// DGF_WEATHER_CAM_GUARD=1 (default off) restores the port's old "no spawn before the renderer published a camera block" return. DispRain_init 0x1ca9dc / DispFog_init 0x1cac54 read the camera
// block of HwgpMain's window (WgpGetWin0 + 0x14) unconditionally and draw the gate getRand(5) / getRand(8) of every idle slot in every active frame: with the return the first intro frames of a
// rain diagram (no block published yet: the start demo's special camera does not publish one) skipped the gate draws, and a sim-only run (no renderer) never drew at all (hl4, 2026-11-14).
inline bool camGuard() {
    static const bool on = [] { const char* e = std::getenv("DGF_WEATHER_CAM_GUARD"); return e && e[0] == '1'; }();
    return on;
}
inline void spawnRain(RainSlot* p) {  // DispRain_init 0x1ca9dc
    const int view = weatherViewType();
    const int flag = activeFlag();
    if (flag == 0) {
        if (intensity == 0) return;
        if (intensity < 0x14 && 2 < rainDirCnt[0] + rainDirCnt[1]) return;
    } else if (intensity < 0x14 && rainDirCnt[0] + rainDirCnt[1] == 2) {
        return;
    }
    // The camera block is read before any draw of the RNG (WgpGetWin0(HwgpMain)+0x14); the draw order is getRand(5), [getRand(2)], getRand(0x17), getRand(300), getRandom(500), getRand(500).
    if (camGuard() && !g_cam.valid) return;   // (the original has no such test: the draws below always happen)
    if (view != 4 && rainLive < 4 && randInt(5) == 0) {
        // Direction picker first (counter balance; rainfall[0xe + dir] = +1),
        // then the camera-space spawn matrix with the picker's sign.
        int idx, sign;
        if (rainDirCnt[0] == rainDirCnt[1]) {
            if (randInt(2) == 0) { p->dirIndex = 1; idx = 1; sign = -1; }
            else                 { p->dirIndex = 0; idx = 0; sign = 1; }
        } else if (rainDirCnt[0] < rainDirCnt[1]) {
            p->dirIndex = 0; idx = 0; sign = 1;
        } else {
            p->dirIndex = 1; idx = 1; sign = -1;
        }
        rainDirCnt[idx] += 1;
        const int rotInt = randInt(0x17);
        const float dist = dgf::vmlaf(signedFloat(randInt(300)), 0.01f, 5.5f);   // vmla: 5.5 + rand * 0.01 (0x3c23d70a)
        float xz[2];
        spawnMatrix(g_cam, rotInt, sign, dist, xz);
        const float camY = g_cam.eye[1];                                           // camera+0x24: the camera block's eye y
        p->baseX = xz[0];
        p->baseZ = xz[1];
        p->baseY = dgf::vmlaf(signedFloat(randSign(500)), 0.01f, camY + 5.0f);     // getRandom(500): (eye y + 5.0) + rand * 0.01
        p->targetExtent = camY - 10.0f;
        p->fallSpeed = vmlsChained(signedFloat(randInt(500)), 0.001f, -0.4f);      // getRand(500) (unsigned): -0.4 - rand * 0.001 (0x3a83126f)
        if (view == 0) {
            float lean = std::fabs(weatherRunMove());
            if (lean > 1.0f) lean = 1.0f;
            objRotAbsF(p->obj, lean * 1.5f, streakAngle, 0.0f);
        } else {
            objRotAbsF(p->obj, 0.0f, streakAngle, 0.0f);
        }
        objTransAbs(p->obj, p->baseX, p->baseY, p->baseZ);
        objAttrReset(p->obj, kAttrHide);
        p->state = 2;
        rainLive += 1;
    }
}

inline void fallRain(RainSlot* p) {   // DispRain_fall 0x1ca928
    if (!p) return;
    float fx, fz;
    if (weatherViewType() == 0) {
        fx = p->driftX - lagX * 0.5f;
        fz = p->driftZ - lagZ * 0.5f;
        p->driftX = fx; p->driftZ = fz;
    } else {
        fx = p->driftX; fz = p->driftZ;
    }
    p->fallAccum += p->fallSpeed;
    objTransAbs(p->obj, fx + p->baseX, p->fallAccum + p->baseY, fz + p->baseZ);
    if (p->fallAccum + p->baseY < p->targetExtent) {
        p->state = 3;
        rainLive -= 1;
        rainDirCnt[p->dirIndex] -= 1;
    }
}

inline void spawnFog(RainSlot* p) {   // DispFog_init 0x1cac54
    // The gate is the tunnel-driven rainOn alone (0x6d43e8 != 0; Ghidra `DAT_006d43e8 != 0 && DAT_006d43e4 < 6 && getRand(8) == 0`, Binary Ninja `data_6d43e8 && data_6d43e4 <= 5`), not the view-selected flag.
    // The draw order of the RNG: getRand(8), [getRand(2)], getRand(0x26), getRand(1000), getRandom(500), getRand(100).
    if (camGuard() && !g_cam.valid) return;
    if (rainOn != 0 && fogLive < 6 && randInt(8) == 0) {
        int idx, sign;
        if (fogDirCnt[0] == fogDirCnt[1]) {
            if (randInt(2) == 0) { p->dirIndex = 1; idx = 1; sign = -1; }
            else                 { p->dirIndex = 0; idx = 0; sign = 1; }
        } else if (fogDirCnt[0] < fogDirCnt[1]) {
            p->dirIndex = 0; idx = 0; sign = 1;
        } else {
            p->dirIndex = 1; idx = 1; sign = -1;
        }
        fogDirCnt[idx] += 1;
        const int rotInt = randInt(0x26);
        const float dist = dgf::vmlaf(signedFloat(randInt(1000)), 0.01f, 10.0f);   // rand * 0.01 + 10.0
        float xz[2];
        spawnMatrix(g_cam, rotInt, sign, dist, xz);
        const float camY = g_cam.eye[1];                                            // camera+0x24
        p->baseX = xz[0];
        p->baseZ = xz[1];
        p->baseY = dgf::vmlaf(signedFloat(randSign(500)), 0.01f, camY + 10.0f);     // getRandom(500): (eye y + 10.0) + rand * 0.01
        p->targetExtent = camY - 20.0f;
        p->fallSpeed = vmlsChained(signedFloat(randInt(100)), 0.001f, -0.2f);       // getRand(100): -0.2 - rand * 0.001
        objRotAbsF(p->obj, 0.0f, 0.0f, 0.0f);
        objTransAbs(p->obj, p->baseX, p->baseY, p->baseZ);
        objAttrReset(p->obj, kAttrHide);
        p->state = 2;
        fogLive += 1;
    }
}

inline void fallFog(RainSlot* p) {    // DispFog_fall 0x1cae1c
    if (!p) return;
    p->fallAccum += p->fallSpeed;
    objTransAbs(p->obj, p->baseX, p->fallAccum + p->baseY, p->baseZ);
    if (p->fallAccum + p->baseY < p->targetExtent) {
        p->state = 3;
        fogLive -= 1;
        fogDirCnt[p->dirIndex] -= 1;
    }
}

// ── Zone lookup over the embedded tables (dispFallRain, view-change path) ──
// Forward walk (_RunDir >= 1) and backward walk (_RunDir < 1), ported
// branch-for-branch from the decompile; a matching zone sets zoneOn = flag.
inline void zoneWalk(const int* list, int railTag, bool backward) {
    if (!list) return;
    if (!backward) {
        int k = 0;
        for (;;) {
            const int nextFlag = list[(k + 1) * 2];      // piVar2[2]
            const int tagLo    = list[k * 2 + 1];        // piVar2[1]
            const int tagHi    = list[(k + 1) * 2 + 1];  // piVar2[3]
            if (nextFlag == -1) {
                if (tagLo <= railTag) zoneOn = list[k * 2];
                break;
            }
            if (tagLo <= railTag) {
                if (railTag < tagHi) { zoneOn = list[k * 2]; break; }
                if (tagLo < railTag) { k += 1; continue; }
            }
            k -= 1;                                      // back a node
            if (k < 0) break;                            // past list head: no match
        }
    } else {
        // The backward table is ordered from the high rail tag toward the
        // low tag. The native walk selects the current node for the open
        // interval (nextTag, currentTag], and falls through to the final
        // node when the tag is below the complete table. Expressing that
        // bounded walk directly avoids the old sentinel/previous-index loop,
        // which skipped the terminal node for railTag == 0.
        int count = 0;
        while (list[count * 2] != -1) ++count;
        if (count == 0) return;
        for (int k = 0; k + 1 < count; ++k) {
            const int currentTag = list[k * 2 + 1];
            const int nextTag = list[(k + 1) * 2 + 1];
            if (nextTag < railTag && railTag <= currentTag) {
                zoneOn = list[k * 2];
                return;
            }
        }
        if (railTag <= list[(count - 1) * 2 + 1])
            zoneOn = list[(count - 1) * 2];
    }
}

// ── Internal API (harness/test facing) ──────────────────────────────────────
inline void setActive(int v) { pdbActive = v; }      // RainPdbctl (0x6d4420)
inline void setRainMeta(int v) { rainMeta = v; }     // diagram metadata +0x04
inline void setRng(int (*fn)(int)) { g_randFn = fn; }

// InitFallRain 0x1cb1c1 — per-diagram pool setup (idempotent per run).
inline void initImpl() {
    rainOn = -1;
    zoneOn = -1;
    if (pdbActive == 0) return;
    if (rainMeta < 2) return;                        // no rain train data
    weatherTrace("InitFallRain: rainOn=1 zoneOn=1 pools=4+6");
    for (int i = 0; i < 4; ++i) {                    // rain slots
        raininf[i].obj = wOpenObject();
        raininf[i].state = 1;
        raininf[i].dirIndex = 0;
        raininf[i].baseX = raininf[i].baseY = raininf[i].baseZ = 0.0f;
        raininf[i].driftX = raininf[i].driftZ = 0.0f;
        raininf[i].fallAccum = raininf[i].fallSpeed = 0.0f;
        raininf[i].targetExtent = 0.0f;
        objRGBA(raininf[i].obj, 0x80, 0x80, 0x80, 2);
        objAttrSet(raininf[i].obj, 0x28000000);      // attr template bit
    }
    for (int i = 0; i < 6; ++i) {                    // fog slots
        foginf[i].obj = wOpenObject();
        foginf[i].state = 1;
        foginf[i].dirIndex = 0;
        foginf[i].baseX = foginf[i].baseY = foginf[i].baseZ = 0.0f;
        foginf[i].driftX = foginf[i].driftZ = 0.0f;
        foginf[i].fallAccum = 0.0f;
        foginf[i].fallSpeed = 0.0f;
        foginf[i].targetExtent = 0.0f;
        objAttrSet(foginf[i].obj, 0x2a000000);       // attr template bit
        objRGBA(foginf[i].obj, 0x80, 0x80, 0x80, 2);
    }
    fogDirCnt[0] = fogDirCnt[1] = 0;
    rainDirCnt[0] = rainDirCnt[1] = 0;
    rainLive = 0;
    weatherTrace("InitFallRain: active (diagram meta >= 2)");
    fogLive = 0;
    rainOn = 1;
    zoneOn = 1;
    saveViewMode = 0xffffffff;
}

// EndFallRain 0x1cb0e5 — teardown (originally: hide/close objects,
// DAT_006d43e8 = -1, WgpCancel on the rain wingroup).
inline void endImpl() {
    if (pdbActive == 0 || rainOn == -1) return;
    for (int i = 0; i < 4; ++i) {
        RainSlot* p = &raininf[i];
        objAttrSet(p->obj, kAttrHide);
        p->state = 1;
        p->dirIndex = 0;
        p->baseX = p->baseY = p->baseZ = 0.0f;
        p->driftX = p->driftZ = 0.0f;
        p->fallAccum = p->fallSpeed = 0.0f;
        p->targetExtent = 0.0f;
        wCloseObject(p->obj);
        p->obj = nullptr;
    }
    for (int i = 0; i < 6; ++i) {
        RainSlot* p = &foginf[i];
        objAttrSet(p->obj, kAttrHide);
        p->state = 1;
        p->dirIndex = 0;
        p->baseX = p->baseY = p->baseZ = 0.0f;
        p->driftX = p->driftZ = 0.0f;
        p->fallAccum = p->fallSpeed = 0.0f;
        p->targetExtent = 0.0f;
        wCloseObject(p->obj);
        p->obj = nullptr;
    }
    weatherTrace("EndFallRain: rainOn=-1, pool released");
    rainOn = -1;
    g_objCount = 0;                                  // pool released
    rainWgp = nullptr;
}

// RestartFallRain 0x1caf2d — visual-only pool reset, gated on active flag.
inline void restartImpl() {
    if (activeFlag() == -1) return;
    lagX = lagY = lagZ = 0.0f;
    float v[3] = {0.0f, 0.0f, 0.0f};
    if (weatherRoutePos(v)) {
        rainfallVec[0] = v[0]; rainfallVec[1] = v[1]; rainfallVec[2] = v[2];
    }
    for (int i = 0; i < 4; ++i) {
        RainSlot* p = &raininf[i];
        objAttrSet(p->obj, kAttrHide);
        p->state = 1;
        p->dirIndex = 0;
        p->baseX = p->baseY = p->baseZ = 0.0f;
        p->driftX = p->driftZ = 0.0f;
        p->fallAccum = p->fallSpeed = 0.0f;
        p->targetExtent = 0.0f;
    }
    for (int i = 0; i < 6; ++i) {
        RainSlot* p = &foginf[i];
        objAttrSet(p->obj, kAttrHide);
        p->state = 1;
        p->dirIndex = 0;
        p->baseX = p->baseY = p->baseZ = 0.0f;
        p->driftX = p->driftZ = 0.0f;
        p->fallAccum = p->fallSpeed = 0.0f;
        p->targetExtent = 0.0f;
    }
}

// SetStationRain 0x1cb010 (called by initMapStationStop 0x1e75c0, Binary Ninja callers; Ghidra and Binary Ninja agree on the body): with the rain armed (0x6d43e8 != -1) the fog line state, both live counts
// and the pools are cleared and 0x6d441c (the distance DispFallRain's fog alpha gate measures from) = RunDist.
inline void stationStopImpl() {
    if (rainOn == -1) return;
    lineState = 0;
    rainLive = 0;
    lastRunDist = weatherRunDist();
    fogLive = 0;
    for (int i = 0; i < 4; ++i) {
        RainSlot* p = &raininf[i];
        objAttrSet(p->obj, kAttrHide);
        p->state = 1;
        p->dirIndex = 0;
        p->baseX = p->baseY = p->baseZ = 0.0f;
        p->driftX = p->driftZ = 0.0f;
        p->fallAccum = p->fallSpeed = 0.0f;
        p->targetExtent = 0.0f;
    }
    for (int i = 0; i < 6; ++i) {
        RainSlot* p = &foginf[i];
        objAttrSet(p->obj, kAttrHide);
        p->state = 1;
        p->dirIndex = 0;
        p->baseX = p->baseY = p->baseZ = 0.0f;
        p->driftX = p->driftZ = 0.0f;
        p->fallAccum = p->fallSpeed = 0.0f;
        p->targetExtent = 0.0f;
    }
}

// OnFallRain 0x1caefd / OffFallRain 0x1caf19 — tunnel events.
inline void onImpl()  { if (rainOn != -1 && rainOn != 1) { rainOn = 1; intensity = 0; } }
inline void offImpl() { if (rainOn != -1) rainOn = 0; }

// DispFallRain 0x1cb395 — the per-frame driver.
inline void dispImpl() {
    GameState* gs = nativeGameSession();
    if (!gs) return;
    if (pdbActive == 0 || rainOn == -1) return;

    const int view = weatherViewType();
    weatherTrace("DispFallRain: gate pass (rainOn=%d zoneOn=%d view=%d live=%d/%d)",
                 rainOn, zoneOn, weatherViewType(), rainLive, fogLive);

    // Zone lookup on view changes (original: SaveViewMode guard + ViewType!=0).
    if (saveViewMode != view && view != 0) {
        const int diagram  = weatherDiagramId();
        const int dirWord  = (weatherRunDir() < 0) ? 2 : 1;   // stationStatus+4 select
        const int railTag  = 0;   // _MainRailTagID: slice has no rail-tag system
        int list = -1;
        for (int i = 0; kRainTbl[i][0] != -1; ++i) {
            if (kRainTbl[i][0] == diagram) {
                list = (dirWord == 2) ? kRainTbl[i][2] : kRainTbl[i][1];
                break;
            }
        }
        if (list >= 0 && list < 11 && kZoneLists[list])
            zoneWalk(kZoneLists[list], railTag, weatherRunDir() < 0);
        saveViewMode = view;
    }

    // Fog alpha: fades near stations / while stopped (_DistNext < 250 ->
    // lineState 0; >= 100m travelled -> lineState 1), per the decompile.
    int fogAlpha = 0;
    if (weatherDistNext() >= 250.0f) {
        if (weatherRunDist() - lastRunDist >= 100.0f) lineState = 1;
        if (lineState == 1 && rainOn == 1) fogAlpha = 1;
    } else {
        lineState = 0;
    }
    for (int i = 0; i < 6; ++i)
        objRGBA(foginf[i].obj, 0x80, 0x80, 0x80, fogAlpha);

    // Lagged route-position delta (trRilRoutePosToVector -> streak angle).
    float v[3] = {0.0f, 0.0f, 0.0f};
    if (weatherRoutePos(v)) {
        lagX = v[0] - rainfallVec[0];
        lagY = v[1] - rainfallVec[1];
        lagZ = v[2] - rainfallVec[2];
    }
    // 0x1cb532..0x1cb60c (Binary Ninja disassembly): s0 = cur.x - prev.x, s1 = cur.z - prev.z; when either is non-zero `blx __atan2f_finite` with s0 / s1 as its two arguments (hard-float ABI: atan2f(y = s0, x = s1))
    // and the result goes to 0x6d4404; when both are zero 0x6d4404 = s1 (= lag z = 0).
    if (lagX != 0.0f || lagZ != 0.0f) {
        streakAngle = std::atan2(lagX, lagZ);
    } else {
        streakAngle = lagZ;
    }
    rainfallVec[0] = v[0];
    rainfallVec[1] = v[1];
    rainfallVec[2] = v[2];
    // 0x6d441c (lastRunDist) is not written here: SetStationRain 0x1cb010 (initMapStationStop) and SetPassStationRain 0x1cb0cc (initMapStationNext) store RunDist, DispFallRain only reads it.

    // Intensity ramp on the view-selected active flag: exactly +1 / -1 per call, clamped to 0..0x14 (0x1cb395, Ghidra and
    // Binary Ninja agree: DAT_006d4418 + 1 / + -1, then the 0x14 / 0 clamp; no argument). The one caller is GameTask's active frame
    // (0x1e7440, once per ttDelayTask(1) game frame), and the host calls it once per sim frame, so the ramp follows the game frames.
    // (The 2026-08-14 dt argument was added with the call already inside the sim-frame loop: each of the k sim frames of a loop
    // iteration added the whole iteration's dt, so the ramp ran k times too fast: 6 steps per sim frame at the 100 ms lane step.)
    const int flag = activeFlag();
    if (flag == 1) {
        intensity += 1;
        if (intensity > 0x14) intensity = 0x14;
    } else {
        intensity -= 1;
        if (intensity < 0) intensity = 0;
    }
    {   // DGF_WEATHER_DEBUG=1 (default off): the ramp counter (0x6d4418) after each call, numbered by the calls since boot
        static int dispCall = 0;
        weatherTrace("DispFallRain: call=%d flag=%d intensity=%d", ++dispCall, flag, intensity);
    }

    // Particle dispatch (RainFunc/FogFunc tables verbatim).
    for (int i = 0; i < 4; ++i) {
        RainSlot* p = &raininf[i];
        if (p->state == 1)      spawnRain(p);
        else if (p->state == 2) fallRain(p);
        else if (p->state == 3) eraseSlot(p);
    }
    // The fog loop of 0x1cb395 (Ghidra): a slot whose state has no handler (0) is skipped; after FogFunc[state] ran, a non-cab view hides the object (objAttrSet 0x20000000 when it is not hidden yet) and the cab view
    // un-hides it when the state AFTER the handler is neither 0 nor 3 (a state-3 slot keeps its visibility for the frame; its erase handler hides it in the next one).
    for (int i = 0; i < 6; ++i) {
        RainSlot* p = &foginf[i];
        if (p->state == 0) continue;
        if (p->state == 1)      spawnFog(p);
        else if (p->state == 2) fallFog(p);
        else if (p->state == 3) eraseSlot(p);
        if (view != 0) objAttrSet(p->obj, kAttrHide);
        else if (p->state != 0 && p->state != 3) objAttrReset(p->obj, kAttrHide);
    }
}

}  // namespace wea

// ── Original-named entry points (coverage universe, one definition each) ───
// 0x1caefd OnFallRain().
inline void OnFallRain()     { wea::onImpl(); }
// 0x1caf19 OffFallRain().
inline void OffFallRain()    { wea::offImpl(); }
// 0x1caf2d RestartFallRain().
inline void RestartFallRain(){ wea::restartImpl(); }
// 0x1cb0e5 EndFallRain().
inline void EndFallRain()    { wea::endImpl(); }
// 0x1cb1c1 InitFallRain().
inline void InitFallRain()   { wea::initImpl(); }
// 0x1cb395 DispFallRain().
inline void DispFallRain()   { wea::dispImpl(); }

}  // namespace dgf
