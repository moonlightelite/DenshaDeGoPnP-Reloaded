// rend_map.h — the byte-exact port of the original's RendMap (0x00209784),
// the L6 minimap / in-game map view DRIVER.
//
// SCOPE NOTE: this is the map-view DRIVER — the per-frame state updates plus
// the dispatch logic. rend_map_0 (0x20948c) and rend_map_1 (0x209338) are now
// ported here as well — they call the already-ported emitters
// (trackRendRail / trRilRendOki / trRilRendSight) with the native
// cursor/window math. The remaining no-op seams are MapTexTrans and the
// window/light/common-info emitters (ported in their own tasks). The full
// graphical subsystem is ported function-by-function across multiple tasks —
// this file is the map-view slice of it, not the whole subsystem.
//
// RendMap() is the per-frame driver for the map view. It:
//   1. Gates on _MapRendFlag (GameState.mapRendFlag) — early return if 0.
//   2. Updates RefleSoff — the UV-scroll phase, wrapped to [0,1):
//        new = dgf::vmlaf(speed * 0.0001, dir, RefleSoff)  where dir = (RunDir<1)?1:-1
//        if (new > 1.0) new -= 1.0;  if (new < 0.0) new += 1.0;
//   3. Walks the scroll-model list (host-owned vector) — each 12-byte record
//      {model_id, speed, phase}: phase += speed (bit-cast), wrapped to [0,1).
//   4. Shows the windows (WgpShow HwgpMain/HwgpHuman), emits the common-info
//      packet, runs BgRend.
//   5. Clamps the light (getLightInfo +0x60/0x64/0x68 * 3.0, clamped to
//      [0.33, 1.0]; the third channel uses <= 1.0).
//   6. Emits the human/main window common-info packets.
//   7. Calls DispSunFlare (the L7 sun-flare indicator, ported in sun_flare.h).
//   8. Selects the rail tag (MainRailTagID or ViewRailTagID by ViewType),
//      gates on railTag >= RailStart, sets the display limits (300/135/500),
//      runs MapTexTrans, computes the inner-dir (sceVu0SubVector +
//      GameCheckInnerDir), and dispatches to rend_map_0 (map-0) or
//      rend_map_1 (map-1) with the display limits scaled by RendPow (0.75).
//   9. Runs MapAnimModAll, clears the TdbTxmDanger flag/frame.
//
// Dispatch semantics (the ELF symbol mapping is authoritative): rend_map_0 =
// 0x20948c, rend_map_1 = 0x209338. The branch targets are
// 0x209a06→0x209a72→rend_map_1 and 0x209ab4→0x209b1e→rend_map_0. The
// predicate (RETAINED, byte-exact):
//   useMap0 = (RunDir <= 0) ? (ViewType > 2 && innerDir != 0)
//                            : (ViewType <= 2 || innerDir == 0);
// The "forward/reverse" labels are semantic (ambiguous); the ELF mapping
// decides which function a branch reaches, and this driver calls them by the
// ELF names.
//
// Inputs (from GameState, mirroring the original's globals):
//   _MapRendFlag      -> s->mapRendFlag       (0x6e6d1c, the gate)
//   _MainRailTagID    -> s->mainRailTagID     (0x6f045c)
//   _ViewRailTagID    -> s->viewRailTagID     (0x6d56f0)
//   RailStart         -> s->railStart         (0x6f049c)
//   _RunDir           -> s->train.runDir      (0x6f0458, normalized to -1/1)
//   ViewType          -> s->viewTypeNative    (the native view type)
//   _CameraVec        -> s->specialCamEye     (0x6d55e4, the eye)
//   _CameraVec + 0x10 -> s->specialCamLook    (0x6d55f0, the look)
//
// Module state (the original's free globals, mirrored here):
//   RefleSoff         0x6e6d18  (the UV-scroll phase)
//   _RailDispLimit    0x6e6d10  (r4/r11)
//   _OkiDispLimit     0x6e6d14  ([r4+0x4])
//   _SubRailDispLimit 0x6e6cdc  (r9)
//   _WallDispLimit    0x6e6ce0  (r10)
//   _WallRendFlag     0x6f041c  (set 1 in both dispatch branches)
//   _AllPolyNum       0x6c8710  (reset 0)
//   _TdbTxmDangerFlag 0x6c8724  (cleared 0)
//   _TdbTxmDangerFrame 0x6c8720 (cleared 0)
//
// Constants (verified from the literal pool at 0x209b40):
//   0.33   = 0x3ea8f5c3  (the light clamp floor)
//   128.0  = 0x43000000  (WinSetDBBaseColorF)
//   0.4    = 0x3ecccccd  (SetOkiDistArg)
//   0.0001             (the speed scale, from the decompile's resolved literal)
//
// Seams (the host implements these; headless runs leave them null / no-op):
//   WgpShow — show a window group (the L2 window function).
//   GameCheckInnerDir — check the inner direction (returns non-zero if inner).
//   WinAddPacketDBCommonInfo / WgpGetWin / WinSetDBBaseColorF / MapTexTrans /
//   setLight — the window/light rendering callees (no-op here; ported in
//   their own tasks).

#pragma once
#include "vmla.h"

#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>
#include "math.h"
#include "../assets/map_data.h"
#include "../assets/rail_select.h"
#include "../render/rend_map_pick.h"  // stagedPoseInnerDir: GameCheckInnerDir (the dispatch's view-direction test)
#include "../gamelogic/native_globals.h"
#include "../gamelogic/native_ports.h"
#include "../render/bg_renderer.h"
#include "track_render.h"   // trackRendRail, buildTrackRenderState, RAIL_TAG
#include "oki_render.h"      // trRilRendOki, buildOkiRenderState
#include "sight_render.h"    // trRilRendSight, SIGHT_TAG
#include "train_l4_impl.h" // winSetDBBaseColorFReal (the _BaseColor setter)
#include "dal_screen.h"    // DALScreenCommand, DALScreenAdd (opcode-4 light)
#include "map_init.h"      // g_renderGlobals (hwgpMain/hwgpHuman/hwinFar mirrors)

namespace dgf {
namespace gfx {

// ── The map-render module state (the original's free globals) ──────────────
inline float g_refleSoff         = 0.0f; // RefleSoff         0x6e6d18
inline float g_railDispLimit     = 0.0f; // _RailDispLimit    0x6e6d10
inline float g_okiDispLimit      = 0.0f; // _OkiDispLimit     0x6e6d14
inline float g_subRailDispLimit  = 0.0f; // _SubRailDispLimit 0x6e6cdc
inline float g_wallDispLimit     = 0.0f; // _WallDispLimit    0x6e6ce0
inline int   g_allPolyNum        = 0;    // _AllPolyNum       0x6c8710
inline int   g_tdbTxmDangerFlag  = 0;    // _TdbTxmDangerFlag 0x6c8724
inline int   g_tdbTxmDangerFrame = 0;    // _TdbTxmDangerFrame 0x6c8720
inline int   g_okiCheckNumber    = 0;    // OkiCheckNumber    0x6f0494
inline int   g_okiRendNumber     = 0;    // OkiRendNumber     0x6f0498
// ── Test seam (off by default) ────────────────────────────────────────────
// The emitters (trackRendRail, trRilRendOki, trRilRendSight) cull everything
// with the PENDING model tables (modelMax=0 / okiModelTableMax=0 → every
// model index is out of range → no DALModelAdd), so the modelCommandList
// never reflects the rend_map_0/1 dispatch window. This seam records the
// byte-exact cursor/window math directly, so a test can verify it without
// needing the PENDING model tables. Off by default (a no-op in production).
struct RendMapDispatchTrace {
    int pass = -1;          // 0 = rend_map_0 (reverse), 1 = rend_map_1 (forward)
    int railCursor = -1;    // the rail cursor (max(arg1-railCount+6, 0))
    int railCount  = -1;    // the rail count (round(_RailDispLimit*0.8))
    int okiCount   = -1;    // round(_OkiDispLimit*0.1)
    int okiSlots[8] = {-1,-1,-1,-1,-1,-1,-1,-1};  // the okiSlot sequence
    int okiSlotCount = 0;   // the number of okiSlots recorded
    int sightSlot  = -1;    // selectSightRenderStart's slot
    int sightIndex = -1;    // the sight index (slot or -1)
};
inline bool g_rendMapTraceEnabled = false;
inline RendMapDispatchTrace g_rendMapTrace;

// ── The host-owned scroll-model records ────────────────────────────────────
// The original walks the scroll-model list at an authored VA
// (GetScrollModelList, 0x1a1171). The clean room mirrors it as a host-owned
// vector — no native-arena dereference — so the walk cannot segfault. The
// stage-data loader fills it via setStageScrollRecords when a stage loads.
inline std::vector<dgf::StageScrollModelRecord> g_scrollRecords;
inline void setStageScrollRecords(std::vector<dgf::StageScrollModelRecord> records) {
    g_scrollRecords = std::move(records);
}

// ── Seams (the host implements these) ──────────────────────────────────────
using WgpShowFn           = void (*)(void*);
using GameCheckInnerDirFn = int (*)(const float*);
inline WgpShowFn           fWgpShow           = nullptr;
inline GameCheckInnerDirFn fGameCheckInnerDir = nullptr;

// ── Rendering callees (byte-exact ports) ──────────────────────────────────
// These are the window/light emitters the original's RendMap drives.
// WinSetDBBaseColorF sets the _BaseColor global (train_l4_impl.h).
// WgpGetWin returns the window from a window group's array.
// setLight re-applies ambient/diffuse + fog (session-constant globals).
// WinAddPacketDBCommonInfo enqueues a DALScreen opcode-4 command.
// MapTexTrans advances the texture-transition phase accumulators.

// WinSetDBBaseColorF (0x195c70): _BaseColor = {r, g, b, a} (four plain
// stores). Delegates to train_l4_impl.h's real implementation.
inline void WinSetDBBaseColorF(float r, float g, float b, float a) {
    winSetDBBaseColorFReal(r, g, b, a);
}

// WgpGetWin (0x196d38): returns wgp->winArray[idx]. The H_WINGROUP's
// winArray is at +0x08 (the original's 32-bit layout); the re-implementation
// stores the array at the same offset in its 64-bit re-implementation.
inline void* WgpGetWin(void* wgp, int idx) {
    if (!wgp || idx < 0) return nullptr;
    // The H_WINGROUP's winArray starts at +0x08 (the original's layout).
    // Each entry is a 32-bit window handle; the re-implementation stores
    // them as uintptr_t.
    uintptr_t* winArray = reinterpret_cast<uintptr_t*>(
        static_cast<char*>(wgp) + 8);
    return reinterpret_cast<void*>(winArray[idx]);
}

// WinAddPacketDBCommonInfo (0x1962a4): if the window's common-info flag
// (+0x33c) is non-zero, build a DALScreen opcode-4 command from the
// window's light-colour fields (+0x338/0x33c/0x340/0x344) + the 4
// getLightInfo() slots (offsets 3..6), and enqueue it via DALScreenAdd.
inline void WinAddPacketDBCommonInfo(void* win) {
    if (!win) return;
    auto* w = static_cast<uint32_t*>(win);
    const uint32_t flag = w[0x33c / 4];
    if (flag == 0) return;
    DALScreenCommand cmd{};
    cmd.opcode = 4;
    cmd.lightSlots[0] = reinterpret_cast<uintptr_t>(&w[0x33c / 4]);
    cmd.lightSlots[1] = reinterpret_cast<uintptr_t>(&w[0x340 / 4]);
    cmd.lightSlots[2] = reinterpret_cast<uintptr_t>(&w[0x344 / 4]);
    cmd.lightSlots[3] = reinterpret_cast<uintptr_t>(&w[0x338 / 4]);
    // Disassembly-verified layout (0x1962a4):
    //   lightPos[0..3]  = light[3]  (init 1.0f, overwritten)
    //   lightPos[4..7]  = light[4]  (init 1.0f, overwritten)
    //   lightPos[8..11] = light[5]  (init 1.0f, overwritten)
    //   light4Pos[0..3] = light[6]  (init 0.0f, overwritten)
    for (int i = 0; i < 12; ++i) cmd.lightPos[i] = 1.0f;
    for (int i = 0; i < 4; ++i)  cmd.light4Pos[i] = 0.0f;
    if (auto* li = reinterpret_cast<float*>(getLightInfo())) {
        for (int k = 0; k < 4; ++k) {
            const float* src = li + (k + 3) * 4;
            for (int j = 0; j < 4; ++j) {
                const int idx = k * 4 + j;
                if (idx < 12) cmd.lightPos[idx] = src[j];
                else          cmd.light4Pos[idx - 12] = src[j];
            }
        }
    }
    DALScreenAdd(cmd);
}

// MapTexTrans (0x1ef358): the per-frame texture-transition stepper. The
// byte-exact port lives in map_tex_trans.h (impl_mapTexTrans, wired via
// the native_ports.h forwarder dgf::MapTexTrans); this wrapper keeps the
// driver's call-site name.
inline void MapTexTrans() { dgf::MapTexTrans(); }

// ── setLight emission seam (the original's side-effect callee) ─────────────
// ttTrSetLightMatrix @ 0x195230: (lightVec0, lightVec1, lightVec2) — calls
// sceVu0Normalize x3 + sceVu0NormalLightMatrix (PS2 VU0, not on the live ARM
// path). Unbound in production (a documented divergence); the test binds a
// recording fixture so the call is verifiable.
//
// The original's second emission, the type-9 DALScreenAdd command (a 0xcc-
// byte command with the type at +0x14, discarded by the 0–7 consumer), is
// dead in this ARM port (WinGetCommonPacket = 0). It is left documented
// rather than ported through an invented payload seam: the dead path cannot
// enqueue a packet in this build, so there is no observable behaviour to
// reproduce.
using TtTrSetLightMatrixFn = void (*)(const float* v0, const float* v1,
                                      const float* v2);
inline TtTrSetLightMatrixFn fTtTrSetLightMatrix = nullptr;
inline void bindTtTrSetLightMatrix(TtTrSetLightMatrixFn f) {
    fTtTrSetLightMatrix = f;
}

// setLight (0x1e2cb0): per-frame light/fog setup. Reads the 0x84-byte
// lightinfo block (0x6d66c8, mirrored as s->lightinfoData), scales the
// fog-color bytes + 16 colour components by global_bri * (1/128), stores
// them back, then calls the side-effect functions in the original's order.
//
// lightinfoData layout (0x84 bytes, 0x6d66c8 base):
//   +0x00  3f  light vector 0 (ttTrSetLightMatrix arg 0)
//   +0x10  3f  light vector 1 (ttTrSetLightMatrix arg 1)
//   +0x20  3f  light vector 2 (ttTrSetLightMatrix arg 2)
//   +0x30  4f  ALColor 0 (ttTrSetLightColor arg 0)
//   +0x40  4f  ALColor 1
//   +0x50  4f  ALColor 2
//   +0x60  4f  ALColor 3
//   +0x70  u8  fog colour R (trSetFogColor arg 0)
//   +0x71  u8  fog colour G
//   +0x72  u8  fog colour B
//   +0x74  f   SetFog param 1
//   +0x78  f   SetFog param 2
//   +0x7c  f   SetFog param 4
//   +0x80  f   SetFog param 3
//
// EMISSION (the original's side-effect calls): ttTrSetLightMatrix
// (0x195230, PS2 VU0 — not on the live ARM path, wired via the
// fTtTrSetLightMatrix seam, null-guarded) + DALScreenAdd (type 9, dead in
// this ARM port — WinGetCommonPacket = 0, the type-9 command is discarded by
// the 0–7 consumer; documented, not ported). Unbound in production →
// the ttTrSetLightMatrix seam is skipped; the test binds a recording fixture
// so the call is verifiable.
inline void setLight(void* win) {
    auto* s = nativeGameSession();
    if (!s) return;
    const float bri = s->globalBri * 0.0078125f;
    auto* li = reinterpret_cast<uint8_t*>(s->lightinfoData);

    // 0x1e2cb8-0x1e2ce4: scale fog colour bytes (3 x u8 at +0x70/71/72).
    // The original uses VectorUnsignedToFloat (u8 -> f32) then
    // (0.0 < v*bri) * (char)(int)(v*bri) — a sign-preserving clamp to
    // [0, 255] via the char cast.
    for (int i = 0; i < 3; ++i) {
        const float v = static_cast<float>(li[0x70 + i]) * bri;
        li[0x70 + i] = (v > 0.0f) ? static_cast<uint8_t>(v) : 0;
    }
    // +0x30..+0x6f: 16 colour components (4 x ALColor, 4 floats each).
    auto* col = reinterpret_cast<float*>(li + 0x30);
    for (int i = 0; i < 16; ++i) col[i] *= bri;

    // 0x1e2ce8: trSetFogColor(fogR, fogG, fogB) — already ported.
    trSetFogColor(li[0x70], li[0x71], li[0x72]);
    // 0x1e2cec: SetFog(p1, p2, p4, p3) — already ported (dead FA/FB).
    auto* f = reinterpret_cast<float*>(li + 0x74);
    SetFog(f[0], f[1], f[3], f[2]);
    // 0x1e2d00-0x1e2d30: ttTrSetLightColor(c0, c1, c2, c3) — already ported.
    ttTrSetLightColor(&col[0], &col[4], &col[8], &col[12]);
    // 0x1e2d34: ttTrSetLightMatrix(lightVec0, lightVec1, lightVec2) — PS2 VU0
    //   (sceVu0Normalize x3 + sceVu0NormalLightMatrix), not on the live ARM
    //   path. Wired via the fTtTrSetLightMatrix seam (null-guarded; the test
    //   binds a recording fixture; unbound in production → skipped).
    if (fTtTrSetLightMatrix)
        fTtTrSetLightMatrix(reinterpret_cast<const float*>(li + 0x00),
                            reinterpret_cast<const float*>(li + 0x10),
                            reinterpret_cast<const float*>(li + 0x20));
    // 0x1e2d3c: DALScreenAdd (type 9) — dead in this ARM port
    //   (WinGetCommonPacket = 0). The type-9 command (0xcc bytes, type at
    //   +0x14) is discarded by the 0–7 consumer; the dead path cannot
    //   enqueue a packet in this build, so it is documented, not ported.

    // 0x1e2d44: WinAddPacketDBCommonInfo if param_1 non-null.
    if (win) WinAddPacketDBCommonInfo(win);
}
// ── rend_map_1 (0x209338) — the map render FORWARD pass ───────────────────
// Byte-exact driver. Calls the already-ported emitters (trackRendRail,
// trRilRendOki, trRilRendSight) with the native cursor/window math.
//   1. Rail: r1 = round(_RailDispLimit*0.8); railCursor = max(arg1-r1+6, 0);
//      trRilRendRail(RailTable + railCursor*16, r1, 0).
//   2. Oki: okiCount = round(_OkiDispLimit*0.1); stride = (ViewType<=2)?8:16;
//      okiSlot = ((stride+arg1+7)>>3) - (okiCount-1) + 3; ascending walk;
//      per slot: okiIdx = OkiPtrTable[slot]; if (okiIdx != -1)
//      trRilRendOki(OkiTable + okiIdx*24, RefleSoff).
//   3. Sight: selectSightRenderStart (secondary/SightPtrTable2) tail-calls
//      trRilRendSight.
inline void rend_map_1(int arg1) {
    auto* s = nativeGameSession();
    if (!s) return;
    auto* b = s->route.binding;
    if (!b || !b->activeArea) return;
    const AreaPackData& ap = *b->activeArea;
    if (g_rendMapTraceEnabled) { g_rendMapTrace = RendMapDispatchTrace{}; g_rendMapTrace.pass = 1; }

    // -- 1. Rail render --
    const int32_t railCount0 =
        static_cast<int32_t>(std::round(g_railDispLimit * 0.8f));
    int32_t railCursor = arg1 - railCount0 + 6;
    if (railCursor < 0) railCursor = 0;
    // Host safety: the original trusts the RailTable window; the host vector
    // is exactly the pack's rail count, so clamp to avoid OOB.
    const int32_t railMax = static_cast<int32_t>(ap.railTable.entries.size());
    if (railCursor >= railMax) return;
    int32_t railCount = railCount0;
    if (railCount > railMax - railCursor) railCount = railMax - railCursor;
    if (g_rendMapTraceEnabled) { g_rendMapTrace.railCursor = railCursor; g_rendMapTrace.railCount = railCount; }
    if (railCount > 0) {
        const RAIL_TAG* rail = reinterpret_cast<const RAIL_TAG*>(
            &ap.railTable.entries[static_cast<size_t>(railCursor)]);
        trackRendRail(buildTrackRenderState(*s, rail, railCount));
    }

    // -- 2. Oki loop (ascending) --
    const int32_t okiCount =
        static_cast<int32_t>(std::round(g_okiDispLimit * 0.1f));
    if (g_rendMapTraceEnabled) g_rendMapTrace.okiCount = okiCount;
    const int32_t stride = (s->viewTypeNative <= 2) ? 8 : 16;
    g_okiCheckNumber = 0;
    g_okiRendNumber = 0;
    if (okiCount - 1 > 0) {
        int32_t okiSlot = ((stride + arg1 + 7) >> 3) - (okiCount - 1) + 3;
        const int32_t okiPtrMax =
            static_cast<int32_t>(ap.okiPtrTable.entries.size());
        const int32_t okiRecMax =
            static_cast<int32_t>(ap.okiTable.entries.size());
        int32_t i = 0;
        do {
            i += 1;
            if (g_rendMapTraceEnabled && g_rendMapTrace.okiSlotCount < 8) g_rendMapTrace.okiSlots[g_rendMapTrace.okiSlotCount++] = okiSlot;
            if (okiSlot >= 0 && okiSlot < okiPtrMax) {
                const int32_t okiIdx = static_cast<int32_t>(
                    ap.okiPtrTable.entries[static_cast<size_t>(okiSlot)]);
                if (okiIdx != -1 && okiIdx < okiRecMax) {  // host safety
                    const OkiTableEntry* okiRec =
                        &ap.okiTable.entries[static_cast<size_t>(okiIdx)];
                    trRilRendOki(okiRec, g_refleSoff, buildOkiRenderState(*s));
                }
            }
            okiSlot += 1;
        } while (okiCount - 1 != i);
    }

    // -- 3. Sight handoff (tail call) --
    SightRenderSelection sel;
    if (b->selectSightRenderStart(arg1, s->viewTypeNative, false, sel)) {
        const SIGHT_TAG* tags = reinterpret_cast<const SIGHT_TAG*>(
            &ap.sightTable2.entries[static_cast<size_t>(sel.sightIndex)]);
        trRilRendSight(tags, g_wallRendFlag);
        if (g_rendMapTraceEnabled) { g_rendMapTrace.sightSlot = sel.pointerSlot; g_rendMapTrace.sightIndex = sel.sightIndex; }
    }
}

// ── rend_map_0 (0x20948c) — the map render REVERSE pass ───────────────────
// Byte-exact driver. The second direction/visibility pass paired with
// rend_map_1. Same rail/Oki/sight structure, reverse window.
inline void rend_map_0(int arg1) {
    auto* s = nativeGameSession();
    if (!s) return;
    auto* b = s->route.binding;
    if (!b || !b->activeArea) return;
    const AreaPackData& ap = *b->activeArea;
    const int32_t r10 = arg1;  // the original cursor (before the -10 adjust)
    if (g_rendMapTraceEnabled) { g_rendMapTrace = RendMapDispatchTrace{}; g_rendMapTrace.pass = 0; }

    // -- 1. Rail render --
    // if (ViewType > 2) arg1 -= 10; r0 = max(arg1, 0);
    // r1 = round(_RailDispLimit*0.8); if (r1+r0 >= RailTableMax) r1 = Max-r0;
    // trRilRendRail(RailTable + r0*16, r1, 0).
    int32_t railCursor = arg1;
    if (s->viewTypeNative > 2) railCursor -= 10;
    if (railCursor < 0) railCursor = 0;
    const int32_t railMax = static_cast<int32_t>(ap.railTable.entries.size());
    int32_t railCount =
        static_cast<int32_t>(std::round(g_railDispLimit * 0.8f));
    if (railCount + railCursor >= railMax) railCount = railMax - railCursor;
    if (railCount < 0) railCount = 0;
    if (g_rendMapTraceEnabled) { g_rendMapTrace.railCursor = railCursor; g_rendMapTrace.railCount = railCount; }
    if (railCount > 0) {
        const RAIL_TAG* rail = reinterpret_cast<const RAIL_TAG*>(
            &ap.railTable.entries[static_cast<size_t>(railCursor)]);
        gfx::TrackRenderState st =
            buildTrackRenderState(*s, rail, railCount);
        // (2026-10-22) The owning vector's real extent from the cursor:
        // the endRail orientation read may legitimately reach past the
        // draw window into the following records (the original's run walk
        // does); only the vector's end needs the clamp.
        st.railReadable = railMax - railCursor;
        trackRendRail(st);
    }

    // -- 2. Oki loop (descending) --
    // okiCount = round(_OkiDispLimit*0.1); stride = (ViewType>2)?16:0;
    // okiSlot = okiCount - 6 + ((r10 - stride + 7) >> 3); descending walk.
    const int32_t okiCount =
        static_cast<int32_t>(std::round(g_okiDispLimit * 0.1f));
    if (g_rendMapTraceEnabled) g_rendMapTrace.okiCount = okiCount;
    const int32_t stride = (s->viewTypeNative > 2) ? 16 : 0;
    g_okiCheckNumber = 0;
    g_okiRendNumber = 0;
    if (okiCount - 1 > 0) {
        int32_t okiSlot = okiCount - 6 + ((r10 - stride + 7) >> 3);
        const int32_t okiPtrMax =
            static_cast<int32_t>(ap.okiPtrTable.entries.size());
        const int32_t okiRecMax =
            static_cast<int32_t>(ap.okiTable.entries.size());
        int32_t i = 0;
        do {
            i += 1;
            if (g_rendMapTraceEnabled && g_rendMapTrace.okiSlotCount < 8) g_rendMapTrace.okiSlots[g_rendMapTrace.okiSlotCount++] = okiSlot;
            if (okiSlot >= 0 && okiSlot < okiPtrMax) {
                const int32_t okiIdx = static_cast<int32_t>(
                    ap.okiPtrTable.entries[static_cast<size_t>(okiSlot)]);
                if (okiIdx != -1 && okiIdx < okiRecMax) {  // host safety
                    const OkiTableEntry* okiRec =
                        &ap.okiTable.entries[static_cast<size_t>(okiIdx)];
                    trRilRendOki(okiRec, g_refleSoff, buildOkiRenderState(*s));
                }
            }
            okiSlot -= 1;
        } while (okiCount - 1 != i);
    }

    // -- 3. Sight handoff (tail call) --
    SightRenderSelection sel;
    if (b->selectSightRenderStart(r10, s->viewTypeNative, true, sel)) {
        const SIGHT_TAG* tags = reinterpret_cast<const SIGHT_TAG*>(
            &ap.sightTable.entries[static_cast<size_t>(sel.sightIndex)]);
        trRilRendSight(tags, g_wallRendFlag);
        if (g_rendMapTraceEnabled) { g_rendMapTrace.sightSlot = sel.pointerSlot; g_rendMapTrace.sightIndex = sel.sightIndex; }
    }
}

// ── RendMap (0x00209784) — the L6 minimap / in-game map view driver ────────
inline void rendMap() {
    auto* s = nativeGameSession();
    if (!s) return;

    // 1. Gate on _MapRendFlag.
    if (s->mapRendFlag == 0) return;

    // The L4 sight-dispatch sink is a per-frame queue with no consumer in the
    // runtime: trRilRendSight appends ~180 records per pass and nothing ever
    // cleared it, so the vector grew without bound (heap grew to 800 MB+ in
    // a normal run; a tutorial run doubled it repeatedly to a bad_alloc).
    // Clear it per frame; the tests still see one pass's sequence.
    clearSightDispatch();

    // The original's _RunDir (1 forward / -1 backward), normalized from the
    // clean room's float run direction (weatherRunDir does the same mapping).
    const int runDir = (s->train.runDir < 0.0f) ? -1 : 1;

    // 2. RefleSoff update (the UV-scroll phase, wrapped to [0,1)).
    const float speed = getSpeed();
    const float dir   = (runDir < 1) ? 1.0f : -1.0f;
    float newPhase = dgf::vmlaf(speed * 0.0001f, dir, g_refleSoff);
    if (newPhase > 1.0f) newPhase -= 1.0f;
    if (newPhase < 0.0f) newPhase += 1.0f;
    g_refleSoff = newPhase;

    // 3. Scroll-model walk (host-owned vector, bit-cast phase update).
    dgf::advanceStageScrollModels(g_scrollRecords);

    // 4. Show the windows + emit common-info + BgRend.
    // The window handles come from g_renderGlobals (the host mirrors of
    // the original's process-statics at 0x6f059c/0x6f05a0/0x6f05a4).
    // Null-safe: when the mirror is unbound, the pointers are null and
    // the callees return early.
    if (fWgpShow) {
        fWgpShow(mapinit_detail::g_renderGlobals ? mapinit_detail::g_renderGlobals->hwgpMain : nullptr);
        fWgpShow(mapinit_detail::g_renderGlobals ? mapinit_detail::g_renderGlobals->hwgpHuman : nullptr);
    }
    WinAddPacketDBCommonInfo(mapinit_detail::g_renderGlobals ? mapinit_detail::g_renderGlobals->hwinFar : nullptr);
    BgRend();

    // 5. Light clamp (getLightInfo +0x60/0x64/0x68 * 3.0, clamped to [0.33, 1.0]).
    pushLight();
    float* light = reinterpret_cast<float*>(getLightInfo());
    if (light) {
        float r = light[0x60 / 4] * 3.0f;
        float g = light[0x64 / 4] * 3.0f;
        float b = light[0x68 / 4] * 3.0f;
        if (r > 1.0f) r = 1.0f;
        if (r < 0.33f) r = 0.33f;
        if (g > 1.0f) g = 1.0f;
        if (g < 0.33f) g = 0.33f;
        float bClamped = (b <= 1.0f) ? b : 1.0f;
        if (bClamped < 0.33f) bClamped = 0.33f;
        light[0x60 / 4] = r;
        light[0x64 / 4] = g;
        light[0x68 / 4] = bClamped;
    }
    setLight(nullptr);
    popLight();

    // 6. Human/main window common-info packets.
    {
        void* humanWin = WgpGetWin(mapinit_detail::g_renderGlobals ? mapinit_detail::g_renderGlobals->hwgpHuman : nullptr, 0);
        WinAddPacketDBCommonInfo(humanWin);
        setLight(nullptr);
        void* mainWin = WgpGetWin(mapinit_detail::g_renderGlobals ? mapinit_detail::g_renderGlobals->hwgpMain : nullptr, 0);
        WinAddPacketDBCommonInfo(mainWin);
    }

    // 7. Sun-flare indicator (L7, ported in sun_flare.h).
    DispSunFlare();

    // 8. Rail-tag select + gate + display limits + dispatch.
    int railTag = s->mainRailTagID;
    if (s->viewTypeNative > 2) railTag = s->viewRailTagID;

    WinSetDBBaseColorF(128.0f, 128.0f, 128.0f, 128.0f);
    g_allPolyNum = 0;
    if (railTag < s->railStart) {
        g_allPolyNum = 0;
        return;
    }

    WinSetDBBaseColorF(128.0f, 128.0f, 128.0f, 128.0f);
    g_subRailDispLimit = 300.0f;
    g_railDispLimit    = 300.0f;
    const int railIdx  = railTag - s->railStart;
    g_wallDispLimit    = 135.0f;
    g_okiDispLimit     = 500.0f;
    MapTexTrans();

    // Inner-dir check (sceVu0SubVector + GameCheckInnerDir 0x1dcec4).
    // dirVec = look - eye; the ELF's GameCheckInnerDir dots it against the
    // run-direction rail vector (RailTable[tag - RailStart] ->
    // RailTable[tag - RailStart + (int)RunDir], ground-projected — the
    // vsub keeps the +0x00/+0x08 words and drops the +0x04 up word) and
    // returns nonzero when the view looks AGAINST the run direction, which
    // hands the frame to rend_map_1 (the windows behind the view cursor —
    // what the staged exterior cameras, which look back at the train,
    // see). The fn pointer is the host-injection seam (the desktop host
    // leaves it null); with it null the port computes the ELF's test
    // natively. Without it (innerDir hard 0) the look-back exterior views
    // kept rend_map_0's ahead windows: the passed environment fell out
    // their back edge as the camera advanced.
    const ALVector& eye  = *reinterpret_cast<const ALVector*>(s->specialCamEye);
    const ALVector& look = *reinterpret_cast<const ALVector*>(s->specialCamLook);
    ALVector dirVec;
    sceVu0SubVector(dirVec, look, eye);
    int innerDir = fGameCheckInnerDir ? fGameCheckInnerDir(&dirVec.x) : 0;
    if (!fGameCheckInnerDir) {
        if (s->route.binding != nullptr && s->route.binding->activeArea != nullptr) {
            innerDir = stagedPoseInnerDir(*s->route.binding->activeArea, railIdx,
                                          static_cast<float>(runDir),
                                          s->specialCamEye, s->specialCamLook,
                                          s->specialCamRx, s->specialCamRy,
                                          s->specialCamRz) ? 1 : 0;
        }
    }

    // Dispatch: map-0 (rend_map_0) or map-1 (rend_map_1). The predicate is
    // byte-exact (RETAINED); the ELF mapping is authoritative (rend_map_0 =
    // 0x20948c, rend_map_1 = 0x209338).
    const bool useMap0 = (runDir < 1)
        ? ((s->viewTypeNative > 2) && (innerDir != 0))
        : ((s->viewTypeNative < 3) || (innerDir == 0));

    g_wallRendFlag = 1;
    const float rendPow = 0.75f;
    SetOkiDistArg(0.4f);
    g_railDispLimit    = rendPow * g_railDispLimit;
    g_wallDispLimit    = g_wallDispLimit * rendPow;
    g_subRailDispLimit = g_subRailDispLimit * rendPow;
    g_okiDispLimit     = g_okiDispLimit * rendPow;
    hideDistSetTrain(0, rendPow);
    hideDistSetTrain(1, rendPow);
    hideDistSetTrain(2, rendPow);
    if (useMap0) {
        rend_map_0(railIdx);
    } else {
        rend_map_1(railIdx);
    }

    // 9. MapAnimModAll + clear the TdbTxmDanger flag/frame.
    MapAnimModAll();
    g_tdbTxmDangerFlag  = 0;
    g_tdbTxmDangerFrame = 0;
}

}  // namespace gfx
}  // namespace dgf
