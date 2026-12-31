#pragma once
// ── GameViewProc @0x1dc358 — the per-frame view producer (byte-exact port) ──
//
// The original's per-frame camera/view state machine. Decoded 2026-08-28 from
// the raw Thumb-2 disassembly (local/research/dumps/disasm_GameViewProc_1dc358.txt,
// capstone 5.0.3) with every bl target resolved by address in Binary Ninja and
// each op's semantics taken from the checked-in ports (verified against raw
// bytes; the groundtruth doc's op labels / arg orders are unreliable).
//
// Flow (raw-disasm verified):
//   0x1dc358 prologue: push; r4 = 0x6d55a0 (view block); sub sp #0xf8;
//     setOuterView(&_RunRoutePos).
//   0x1dc376 head-gate: if (ViewType - 2 <= 1) signed (ViewType <= 3) -> the head
//     dispatch re-resolves the macro ViewType to 2 or 3, then falls into the
//     const-path.
//   0x1dc380 const-path prologue (ViewType >= 4): s16 = 1.0, s17 = 1500, s18 = 0.5.
//   0x1dc38c const-path: setCameraLib() (the special-view camera for VT >= 4).
//   0x1dc3c0 B dispatch: if ViewType <= 2 -> SWAY (0x1dc86c) else D (0x1dc3c8).
//   SWAY block (VT <= 2): sample the route at _RunRoutePos.dist +/- _RunDir*{10,5}
//     (trRilRoutePosToVector 0x208128); convert the +/-5 samples to base space
//     (trRilVec2BaseVec 0x205cb0); tangent = fwdBase - backBase; M =
//     zVectorToMatrix(tangent) (0x199805); the sway oscillator
//     (min(max(prev, |_RunMove*216.0| - 40.0), 30.0) * 0.001); CameraVec0/1 =
//     trRilVec2BaseVec(eye/look) (the eye/look in base space).
//   D block (VT > 2): _CurrentPoint = GetStagePointBank(); the D-gate (UNSIGNED):
//     if ((unsigned)(VT-2) > 4) (VT < 2 OR VT > 6) -> re-entry; else if
//     (view block +0x7c != 1) -> DENKEY; else if ((*(0x6d74cc) & 0x202) != 0) ->
//     RIGET, else DENKEY. DENKEY decode (the denkey hold values, update ryHold/
//     rxHold); wideView EMA (pitchHold/yawHold *= 0.9, 0.001 epsilon snap);
//     getPlayKey() & 0x10000 -> _MainViewRot = 0; RIGET sweep (RiGet* min-distance
//     tag search, update the tag index).
//   CANT dispatch (0x1dc5a6): VT==1 -> CANT1; VT==2/0 -> CANT02; VT>=3 -> nothing.
//   VT3: GameViewUpdate() first, then the VEC phase.
//   epilogue: _CurrentPoint = (short)sb; restore.
//
// Clean-room seams (documented):
//   * Window-group ops (WgpGetWin0/WinSetAspect/SetWinClipXY/WinSetView) are no-ops.
//   * _RunRoutePos (0x6f434) -> s.route.position; _RunDir (0x6f458) -> s.train.runDir.
//   * The denkey flag word (*(0x6d1b20)+0x2c) has no physical hardware in the clean
//     room; the holds use the NORMAL_DECAY path toward 0.

#include "../gamelogic/game_loop.h"      // GameState, viewCantStep, GameCond
#include "../gamelogic/native_ports.h"   // trRil*, GetStagePointBank, _addviewcant, GameViewUpdate
#include "../gamelogic/sway_pin.h"       // DGF_SWAY_TRIGGER_CNT (audit tooling, default off)
#include "math.h"                        // sceVu0*, zVectorToMatrix, ALVector, ALMatrix
#include <cmath>

namespace dgf {
using namespace gfx;  // ALVector, ALMatrix, sceVu0*, zVectorToMatrix
// ── GameViewInit 0x1dc2ac, the cab's part ────────────────────────────────────────────────────────────────────────────────────
// Ghidra and Binary Ninja pseudo-C agree: _CameraVec (CameraVec0/1) = 0, _MainViewRot[0..3] = 0, InitOuterView, then
//   f = trRilGetRouteCantAngle(_RunRoutePos) * 0.017453294; ril_point = 0; cant_comprange = 0;
//   _ViewCant = f (RunDir < 0: -(f * 0.5)); addviewcant = 0; cnt = 0; wideView = 0; _CockpitType = ...
// i.e. the view cant starts AT the start position's cant (no ramp-in) and _addviewcant restarts at cnt 0; its cycle (0x6d55d0) and
// comp_addviewcant (0x6d55d8) are not touched. The original runs it once from MapInit with the start position set; the clean room runs it
// at the first view frame that has a route (the run start only sets gameViewInitPending), InitOuterView being lazy the same way.
inline void gameViewInitEnsure(GameState& s) {
    if (!s.gameViewInitPending || s.route.binding == nullptr) return;
    s.gameViewInitPending = false;
    for (int i = 0; i < 3; i++) { s.cameraVec0[i] = 0.0f; s.cameraVec1[i] = 0.0f; }
    for (int i = 0; i < 4; i++) s.mainViewRot[i] = 0.0f;
    s.cantDegrees = s.route.binding->sampleCantDegrees(s.route.position, s.route.currentPoint);
    float f = s.cantDegrees * 0.01745329424738884f;   // 0x3c8efa36, the literal the cant EMA uses
    if (s.train.runDir < 0) f = -(f * 0.5f);
    s.cantAngle = f;
    s.addviewcantRilPoint = 0;
    s.addviewcantCantRange = 0.0f;
    s.addviewcantVal = 0.0f;
    s.addviewcantCnt = 0;
}

// ── The CANT emit core (shared by the VT 0/1/2 dispatch) ─────────────────────
// The VT 0/1/2 CANT1/CANT02 emit: the shared viewCantStep EMA + the
// cockpit-eye-rot / _addviewcant rot, writing viewFinal = baseVector +
// cameraVec0/1 with rx/ry/rz.
inline void gameViewCantEmit(GameState& s) {
    s.cantAngle = viewCantStep(s.cantAngle, s.cantDegrees, s.train.runDir);
    // DGF_VCANT_PIN=<rad> (audit tooling, default off): _ViewCant (0x6d5614) of the compared original frame (tools/lane/cam_snapshot.py), to tell a cant-EMA / route-cant
    // difference from the rest of the roll; the EMA itself keeps running on its own state.
    static const char* vcantPin = std::getenv("DGF_VCANT_PIN");
    const float cantDrawn = (vcantPin && *vcantPin) ? static_cast<float>(std::atof(vcantPin)) : s.cantAngle;
    float rx, ry, rz;
    if (s.viewTypeNative == 1) {
        // CANT1 (0x1dc7e0): the cab emit.
        const int t = s.trainHType;
        const bool ok = (t >= 0 && t < kCockpitTypeCount);
        rx = (ok ? kCockpitEyeRot[t][0] : 0.0f) + s.mainViewRot[0];
        ry = (ok ? kCockpitEyeRot[t][1] : 0.0f) + s.mainViewRot[1];
        rz = cantDrawn;
    } else {
        // CANT02 (0x1dc748): the outer/default emit.
        rx = s.mainViewRot[0];
        ry = s.mainViewRot[1];
        rz = (s.gameCondition & GameCond::PAUSE)
                 ? cantDrawn
                 : cantDrawn + cabRollRocking(_addviewcant(0));   // (the rocking is always computed; cabRollRocking only gates the draw's share)
    }
    for (int i = 0; i < 3; i++) {
        s.viewFinal.eye[i]  = s.baseVector[i] + s.cameraVec0[i];
        s.viewFinal.look[i] = s.baseVector[i] + s.cameraVec1[i];
    }
    s.viewFinal.rot[0] = rx;
    s.viewFinal.rot[1] = ry;
    s.viewFinal.rot[2] = rz;
    s.viewFinal.set = true;
}

// ── The wideView EMA (NORMAL_DECAY) — the denkey hold decay. ─────────────────
// The holds decay by the 0.9 factor toward 0 with a 0.001 epsilon snap.
static constexpr float kWideDecay = 0.899999976f;    // 0.9
static constexpr float kWideEps   = 0.001f;
inline void wideViewDecay(float& hold) {
    if (hold > 0.0f) { hold *= kWideDecay; if (hold < kWideEps) hold = 0.0f; }
    else if (hold < 0.0f) { hold *= kWideDecay; if (hold > -kWideEps) hold = 0.0f; }
}

// ── GameViewProc @0x1dc358 — the full per-frame view producer (byte-exact) ───
// ── The head dispatch (0x1dc376-0x1dc3be) ────────────────────────────────────
// UNSIGNED gate: (VT-2) <= 1 -> VT in {2,3} consults ViewMacroList; every
// other VT takes the fixed aspect/clip. Emit: WinSetAspect(win, ax, ay) then
// SetWinClipXY(clip, clip) — BOTH args equal (0x196e24, 5 insns). Literal
// pools: 1.0/0.5/1500.0 @0x1dc6f8-0x1dc700. The original's emit hWin is
// WgpGetWin0(HwgpMain); the clean room flattens the window indirection to
// camHost's mainWin/screen/clip (the single-window convention).
inline void gameViewHeadDispatch(GameState& s) {
    float ax = 1.0f, ay = 0.5f, clip = 1500.0f;
    const unsigned d = static_cast<unsigned>(s.viewTypeNative - 2);
    if (d <= 1u) {  // bls (unsigned) — VT 2/3 only
        short macro = 0;
        if (s.outerView.ready()) {
            // The live macro list (outer_view.h): the current macro's +2 field.
            macro = static_cast<short>(s.outerView.currentCmd());
            s.cameraScale = s.outerView.staged().scale;   // _CameraScale (ViewComSet), read below
        } else if (s.viewMacroList != nullptr) {
            macro = *reinterpret_cast<const short*>(
                static_cast<const char*>(s.viewMacroList) +
                s.viewMacroID * 0x30 + 2);
        }
        if (macro == 0) {
            s.viewTypeNative = 2;
        } else {
            s.viewTypeNative = 3;
            ax = s.cameraScale;
            ay = s.cameraScale * 0.5f;
            clip = 1500.0f / s.cameraScale;
        }
    }
    // camHost() lazily inits + installs s_camHostActive — the production path
    // (GameViewProc) owns the host lifetime, not the tests.
    CameraHost& host = camHost();
    winSetAspect(host.mainWin, ax, ay);   // 0x1dc3a6
    winSetClipXY(host.clip, clip, clip);  // 0x1dc3b4 — both args
}

// ── The denkey hold decode (0x1dc410-0x1dc4b4) ──────────────────────────────
// flag = denkeyP[+0x2c] (no hardware in the clean room: the caller passes the
// flag word; 0 = the NORMAL path). Per hold (i = the int hold value):
//   target = (flag&0x1000 ? -256 : 0); flag&0x4000 overrides target to +256
//   bit19 (0x80000): step = (target-i)>>5 ; else step = (0-i)>>2 (r1!=0 -> >>5)
//   step != 0 -> hold = (float)(i + step)
//   step == 0 -> hold creeps ±1.0 toward target (i<target +1 / i>target -1)
inline float denkeyHoldDecode(uint32_t flag, float hold, bool useShift5) {
    int i = static_cast<int>(hold);
    int target = (flag & 0x1000u) ? -256 : 0;
    if (flag & 0x4000u) target = 256;
    int step;
    if (flag & 0x80000u) step = (target - i) >> 5;
    else step = (0 - i) >> (useShift5 ? 5 : 2);
    if (step != 0) return static_cast<float>(i + step);
    if (i < target) return hold + 1.0f;
    if (i > target) return hold - 1.0f;
    return hold;
}

// ── WIDE_EMA (0x1dc4b6 region — the VT>=7 wide-view decay) ──────────────────
// decay += hold * 7.669904152862728e-05 (literal @0x1dc710);
// ry clamp ±0.5235987901687622 (±π/6 @0x1dc714/18), clamped ry zeroes ryHold;
// rx clamp [-0.5235987901687622, +0.3490658700466156] (π/9 @0x1dc71c),
//   clamped rx zeroes rxHold;
// holds == 0 && decay inside (-0.13089969754219055, 0.13089969754219055)
//   (rx upper 0.0872664675116539) -> resume NORMAL_DECAY (returns true).
static constexpr float kWideEmaGain   = 7.669904152862728e-05f;
static constexpr float kWideClampSixty= 0.5235987901687622f;   // π/6
static constexpr float kWideClampTwenty=0.3490658700466156f;   // π/9 upper rx
static constexpr float kWideBandPi12  = 0.13089969754219055f;  // π/24? (0x1dc720 pool)
static constexpr float kWideBandFive  = 0.0872664675116539f;   // 5° in rad
inline bool wideEmaStep(float& decay, float& hold, bool isRx) {
    decay += hold * kWideEmaGain;
    if (isRx) {
        if (decay < -kWideClampSixty) { decay = -kWideClampSixty; hold = 0.0f; }
        else if (decay > kWideClampTwenty) { decay = kWideClampTwenty; hold = 0.0f; }
    } else {
        if (decay > kWideClampSixty) { decay = kWideClampSixty; hold = 0.0f; }
        else if (decay < -kWideClampSixty) { decay = -kWideClampSixty; hold = 0.0f; }
    }
    const float band = isRx ? kWideBandFive : kWideBandPi12;
    return hold == 0.0f && decay > -band && decay < band;
}

// ── InitOuterView / ViewComReadData for the current run ──────────────────────
// The original reads the per-diagram "vcamera" file at the map load (changeLoadMap 0x1ee3a8 -> ViewComReadData 0x1ddd28:
// viewFileTable[part + diagram * 3], the fallback file 0xa6) and InitOuterView 0x1dde70 runs from GameViewInit at the map
// commit. The clean room does both lazily at the first GameViewProc frame of a run that has its start route
// (outerFirst = the run's start station position = the first station of part 0, the macro list's anchor); a later map part
// (part 1) is not loaded (open item: the camera falls to the macro list's trailing command-0 macros, i.e. ViewType 2).
inline void outerViewEnsureInit(GameState& s) {
    if (s.outerViewInitTried || !s.outerFirstValid || s.route.binding == nullptr || !s.route.hasPositionXYZ) {
        static int waitDbg = 0;
        if (!s.outerViewInitTried && std::getenv("DGF_OUTER_DBG") && (waitDbg++ % 120) == 0)
            std::fprintf(stderr, "[outer] waiting: first=%d binding=%d xyz=%d\n", s.outerFirstValid ? 1 : 0,
                         s.route.binding != nullptr ? 1 : 0, s.route.hasPositionXYZ ? 1 : 0);
        return;
    }
    s.outerViewInitTried = true;
    int32_t id = -1;
    if (s.diagramIndex >= 0 && s.diagramIndex <= 0x4d) id = kViewFileTable[s.diagramIndex * 3 + 0];   // 0x1ddd62
    if (id == -1) id = 0xa6;                                                                           // 0x1ddd32 fallback
    // The file: cddata/view/vmac_*.vma through the CD loader's path rules (ALLZ container -> "DAT" with the macro and command lists).
    std::vector<outerview::Macro> macros;
    std::vector<outerview::Cmd> cmds;
    bool ok = false;
    if (const char* name = cdFileNameForId(id)) {
        const std::string path = cdResolvePath(name);
        const std::vector<uint8_t> raw = path.empty() ? std::vector<uint8_t>() : cd_load_detail::readFile(path);
        if (!raw.empty()) {
            const std::vector<uint8_t> dat = allzHeaderCheck(raw.data(), raw.size()) >= 0 ? allzDecompress(raw.data(), raw.size()) : raw;
            ok = outerview::parseVma(dat, &macros, &cmds);
        }
    }
    if (ok) {
        // The walked distance first station -> train (AreaPos of macro 0): both positions in the active area, else the cursor's start.
        const float walked = s.route.binding->distanceForward(s.outerFirst, s.route.position, liveRoutePoint(s));
        s.outerView.initData(std::move(macros), std::move(cmds), static_cast<int>(s.train.runDir), 0, walked);
    }
    if (std::getenv("DGF_OUTER_DBG"))
        std::fprintf(stderr, "[outer] init dia=%d file=%d ok=%d macro=%d T=%.3f first=(%d,%.2f) train=(%d,%.2f) dir=%.0f\n",
                     s.diagramIndex, id, ok ? 1 : 0, ok ? s.outerView.macroId() : -1, ok ? s.outerView.progress() : -1.0f,
                     s.outerFirst.routeId, s.outerFirst.dist, s.route.position.routeId, s.route.position.dist, s.train.runDir);
}

// setOuterView for this frame: the walked distance first station -> train from the route positions (the original's
// RilGetRoutePosDistForword, when the active area holds both positions), else the accumulated |runMove|.
inline void outerViewStep(GameState& s) {
    if (!s.outerView.ready() || s.route.binding == nullptr) return;
    const float walked = s.route.binding->distanceForward(s.outerFirst, s.route.position, liveRoutePoint(s));
    s.outerView.step(s.train.runMove, walked);
    static const bool dbg = std::getenv("DGF_OUTER_DBG") != nullptr;   // DGF_OUTER_DBG=1: one line per 120 frames
    static int tick = 0;
    if (dbg && (tick++ % 120) == 0)
        std::fprintf(stderr, "[outer] T=%.1f walked=%.1f macro=%d cmd=%d areaPos=%.2f view=%d/%d train=(%d,%.2f)\n", s.outerView.progress(), walked,
                     s.outerView.macroId(), s.outerView.currentCmd(), s.outerView.staged().areaPos, s.viewType, s.viewTypeNative,
                     s.route.position.routeId, s.route.position.dist);
}

// ── runMapFunc @0x1e940c — the exterior-view button (per Run frame) ──────────────────────────────────────────────────────
// Ghidra + BN pseudo-C and the asm 0x1e9444..0x1e9518 (IsDencon is the constant 2, so the pad word is denkeyP[0]+0x34 bit 4):
//   if (ch_wait > 0) ch_wait--;                                  // 0x1e9462: the button is not read
//   else if (edge) {                                             // 0x1e94aa
//     if (getGameMode() <= 4) {                                  // 0x1e94ae
//       SetRendPowDist(250.0)  (no state)                        // 0x1e94d0 / 0x1e94f6
//       if (getUserGameViewType() == 0) { changeGameViewType(3); outCameraSp(); }       // 0x1e94f6..0x1e9504
//       else { changeGameViewType(0); if (getWideView(-1) == 1) inCameraSp(); }         // 0x1e94da..0x1e94f0
//     }
//     ch_wait = 3;                                               // 0x1e94b2
//   }
// changeGameViewType (0x1dc230) stores ViewType and userViewType (0x6d55dc / 0x6d55e0). `viewType` is the clean room's own
// mirror (0 cab, 3 exterior, 4/5/6/8 the special cameras); the cab is native ViewType 0 (the GameState default).
inline void runMapFuncViewButton(GameState& s) {
    if (s.viewChWait > 0) {
        s.viewChWait -= 1;
        s.viewButtonEdge = false;
        return;
    }
    if (!s.viewButtonEdge) return;
    s.viewButtonEdge = false;
    if (static_cast<int>(s.gameMode) <= 4) {
        if (s.userViewType == 0) {
            s.viewType = 3;
            s.userViewType = 3;
            s.viewTypeNative = 3;
            outCameraSp();
        } else {
            s.viewType = 0;
            s.userViewType = 0;
            s.viewTypeNative = 0;
            if (s.wideView == 1) inCameraSp();
        }
    }
    s.viewChWait = 3;
}

// ── the exterior camera pose (ViewType 3) ──────────────────────────────────────────────────────────────────────────────
// GameViewUpdate 0x1ddaa4 (called by GameViewProc when ViewType == 3): the two-point look-at pose of the staged macro camera,
// WinSetView(win, eye, look, roll) -> the scene pass's sceneCameraPoseFromView(eye, look, 0, 0, roll) through specialCam*.
// A macro whose command index is 0 resolved the ViewType to 2 (gameViewHeadDispatch) and keeps the cab pose.
inline void outerViewApplyPose(GameState& s) {
    s.specialCamActive = false;
    s.viewTwoPoint.valid = false;
    if (!(s.viewType == 3 && s.viewTypeNative == 3 && s.outerView.ready() && s.route.binding != nullptr && s.route.hasPositionXYZ)) {
        static const bool dbg = std::getenv("DGF_OUTER_DBG") != nullptr;
        static int tick = 0;
        if (dbg && s.viewType == 3 && (tick++ % 120) == 0)
            std::fprintf(stderr, "[outer] no pose: native=%d ready=%d binding=%d xyz=%d\n", s.viewTypeNative, s.outerView.ready() ? 1 : 0,
                         s.route.binding != nullptr ? 1 : 0, s.route.hasPositionXYZ ? 1 : 0);
        return;
    }
    const outerview::Pose p = s.outerView.pose(*s.route.binding, liveRoutePoint(s), s.route.position);
    s.specialCamActive = p.valid;
    if (std::getenv("DGF_OUTER_DBG") && p.valid) {
        static int tick2 = 0;
        if ((tick2++ % 60) == 0) {
        const outerview::Staged& stg = s.outerView.staged();
        std::fprintf(stderr,
                     "[outerpose] eye=(%.2f,%.2f,%.2f) look=(%.2f,%.2f,%.2f) "
                     "dA=%.2f dB=%.2f ofsA=(%.2f,%.2f,%.2f) ofsB=(%.2f,%.2f,%.2f) scale=%.3f\n",
                     p.eye[0], p.eye[1], p.eye[2], p.look[0], p.look[1], p.look[2],
                     stg.deltaA, stg.deltaB, stg.ofsA[0], stg.ofsA[1], stg.ofsA[2],
                     stg.ofsB[0], stg.ofsB[1], stg.ofsB[2], stg.scale);
        }
    }
    if (!p.valid) {
        static const bool dbg = std::getenv("DGF_OUTER_DBG") != nullptr;
        static int tick = 0;
        if (dbg && (tick++ % 120) == 0)
            std::fprintf(stderr, "[outer] pose invalid: macro=%d train=(%d,%.2f)\n", s.outerView.macroId(), s.route.position.routeId, s.route.position.dist);
        return;
    }
    for (int i = 0; i < 3; ++i) {
        s.specialCamEye[i] = p.eye[i];
        s.specialCamLook[i] = p.look[i];
    }
    s.specialCamRx = 0.0f;
    s.specialCamRy = 0.0f;
    s.specialCamRz = p.roll;
    // GameViewUpdate 0x1ddaa4's inputs: BaseVector := A, CameraVec0 / 1 from the offsets, WinSetView(roll = _CameraRoll) (view_chain_types.h).
    gfx::TwoPointCameraIn& tp = s.viewTwoPoint;
    tp = gfx::TwoPointCameraIn{};
    for (int i = 0; i < 3; ++i) {
        tp.a[i] = p.a[i]; tp.aDir[i] = p.aDir[i]; tp.ofsA[i] = p.ofsA[i];
        tp.b[i] = p.b[i]; tp.bDir[i] = p.bDir[i]; tp.ofsB[i] = p.ofsB[i];
    }
    tp.roll = p.roll;
    tp.valid = true;
}

// The exterior camera's part of GameViewProc for a frame the Run step does not reach (the Start mode): the macro cursor
// follows the train, the VT 2/3 head dispatch re-resolves, the pose is refreshed. Nothing runs while the cab view is active.
inline void outerViewStartFrame(GameState& s) {
    if (s.route.binding == nullptr) return;
    outerViewEnsureInit(s);
    outerViewStep(s);
    if (s.viewTypeNative == 2 || s.viewTypeNative == 3) {
        gameViewHeadDispatch(s);
        if (s.viewType == 3 && s.viewTypeNative == 3) outerViewApplyPose(s);
    }
}

// ── The sway oscillators (GameViewProc 0x1dca7e..0x1dcb04, Ghidra + Binary Ninja) ─────────────────────────────────────────────
// Three oscillators perturb the world run position (local_120) before GameViewProc builds the (eye - look) basis the eye offset is
// rotated by: osc A x += outA, osc B y += outB, osc C y += outC. Each is (amp, out, phase) in the trainsway block:
//   f      = getSinCurveValue(amp, phase, period)            (0x1b1d1c)
//   phase += step
//   out   += (f - out) * 0.29999998                          (0x3e999999 @0x1dce44; vmla = multiply, round, add)
//   if (phase > period - 1) { phase = 0; amp *= decay; if (amp < 0.05 && amp > -0.05) amp = 0 }   (0x3d4ccccd / 0xbd4ccccd @0x1dce48/4c)
// A: period 12000 (0x2ee0), step 750 (0x2ee), decay 0.15 (0x3e19999a @0x1dce58); B: period 10000 (0x2710), step 100, decay 0.15;
// C: period 10000, step 100, decay 0.5 (vmov #0x3f000000). An oscillator runs only while its amplitude is not zero; its out is
// added to the position only then (a stale out of a finished oscillator is not applied). Osc B's amplitude is cleared first when
// it is negative (0x1dcaa4). The result goes to GameState::swayOffset; the draw adds it to the run position of the basis only
// (sceneCameraPose), which translates the camera by the rotated eye offset.
inline void swayOscStep(float& amp, float& out, int& phase, int period, int step, float decay) {
    const float f = getSinCurveValue(amp, phase, period);
    phase += step;
    const float diff = f - out;
    out = out + diff * 0.29999998f;
    if (phase > period - 1) {
        phase = 0;
        amp = amp * decay;
        if (amp < 0.05f && amp > -0.05f) amp = 0.0f;
    }
}
inline void gameViewSwayStep(GameState& s) {
    auto& t = s.trainsway;
    if (t.amp3 < 0.0f) t.amp3 = 0.0f;
    float x = 0.0f, y = 0.0f;
    if (t.sway != 0.0f) {
        swayOscStep(t.sway, t.out1, t.phase1, 12000, 750, 0.15f);
        x = t.out1;
    }
    if (t.amp3 != 0.0f) {
        swayOscStep(t.amp3, t.out3, t.phase3, 10000, 100, 0.15f);
        y = t.out3;
    }
    if (t.amp2 != 0.0f) {
        swayOscStep(t.amp2, t.out2, t.phase2, 10000, 100, 0.5f);
        y = t.out2 + y;
    }
    // The oscillators always run (their state and the random calls stay the same); whether the DRAW gets their offset:
    //   DGF_CAB_SWAY=0 / 1 decides explicitly; unset: on in real-time play, OFF in the fixed-step lanes (DGF_FIXED_DT_MS > 0): their captures are
    //   compared with static reference frames (orig_p0.png, the gate md5s), and the random dwell sway moves the whole frame by a centimetre of
    //   parallax at an arbitrary phase (the original's own dwell frames do too, see ENGINE_DIVERGENCE V32). Host harness policy, not an original rule.
    //   DGF_CAB_SWAY_FORCE_Y=<v> (diagnostic): a constant y offset instead of the oscillators (fits a reference frame's sway phase).
    static const bool swayOff = [] {
        const char* e = std::getenv("DGF_CAB_SWAY");
        if (e && *e) return e[0] == '0';
        if (swaypin::active()) return false;   // DGF_SWAY_TRIGGER_CNT (sway_pin.h): a frame-exact comparison with one original run needs the sway drawn
        const char* fx = std::getenv("DGF_FIXED_DT_MS");
        return fx && std::atoi(fx) > 0;
    }();
    static const char* forceY = std::getenv("DGF_CAB_SWAY_FORCE_Y");
    s.swayOffset[0] = swayOff ? 0.0f : x;
    s.swayOffset[1] = swayOff ? 0.0f : y;
    s.swayOffset[2] = 0.0f;
    if (forceY && *forceY) { s.swayOffset[0] = 0.0f; s.swayOffset[1] = static_cast<float>(std::atof(forceY)); }
    // DGF_SWAY_PIN=<x>,<y> (audit tooling, default off): the sway offset of the original's capture (route audit, Tokaido / Osaka; tools/lane/sway_from_caps.py computes it from the
    // trainsway registers 0x6d55a8..0x6d55c8 read at the capture: x = out1 while osc1's amplitude is not zero, y = out3 + out2 of the running oscillators).
    static const char* swayPin = std::getenv("DGF_SWAY_PIN");
    if (swayPin && *swayPin) {
        float px = 0.0f, py = 0.0f;
        if (std::sscanf(swayPin, "%f,%f", &px, &py) == 2) { s.swayOffset[0] = px; s.swayOffset[1] = py; }
    }
}

// The SWAY block of GameViewProc (0x1dc86c, VT <= 2).
// (2026-10-21) The original's route samples of this block (trRilRoutePosToVector 0x208128 at dist, +-10 and +-5: the look-at point and
// the _BaseLW basis) do not gate anything here: the draw builds the same look-at from the route in render/cab_camera.h. They used to be
// sampled with the single-route sampler and the block RETURNED when a sample failed, which skipped the whole rest of GameViewProc - the
// cant EMA included - for the first 5 m of every route (dist - 5 < 0): the cab roll froze there and caught up afterwards, a visible
// roll jerk at every route join of a banked curve. The original has no such exit (its sampler walks into the neighbouring route,
// see cabSampleRouteWalk).
// The SWAY envelope (0x1dca10) is the RATCHET shape: clamp THE BAND to [0,30] then raise trainsway to it; trainsway NEVER decreases
// here (fresh decompile: `if (trainsway < band) trainsway = band`). Literal pools: 216.0 @0x1dc728, 40.0 @0x1dc72c, 30.0/0.001.
// _RunMove (0x6f450) is the physics' per-frame distance (train.runMove; the old cameraRunMove was never written).
inline void gameViewSwayBlock(GameState& s) {
    const float runMove = s.train.runMove;
    float band = std::fabs(runMove * 216.0f) - 40.0f;
    if (band < 0.0f) band = 0.0f;
    if (band > 30.0f) band = 30.0f;
    band *= 0.001f;
    if (s.trainsway.sway < band) s.trainsway.sway = band;
    gameViewSwayStep(s);
}

// CANT dispatch (0x1dc5a6): VT==1 -> CANT1; VT==2/0 -> CANT02; VT>=3 -> nothing.
inline void gameViewCantDispatch(GameState& s) {
    s.cantDegrees = s.route.binding->sampleCantDegrees(s.route.position, s.route.currentPoint);
    if (s.viewTypeNative == 0 || s.viewTypeNative == 1 || s.viewTypeNative == 2) {
        gameViewCantEmit(s);
    }
}

// ── GameViewProc @0x1dc358 — the full per-frame view producer (byte-exact) ───
inline void GameViewProc(GameState& s) {
    if (s.route.binding == nullptr) { s.viewFinal.set = false; return; }
    gameViewInitEnsure(s);

    // Prologue: setOuterView(&_RunRoutePos) 0x1dd89c, every frame (outer_view.h; InitOuterView ran lazily at the run's first
    // frame, see outerViewEnsureInit).
    outerViewEnsureInit(s);
    outerViewStep(s);
    // HEAD dispatch (0x1dc376): aspect/clip emit + the VT2/3 macro
    // re-resolution (may rewrite ViewType BEFORE the B dispatch reads it).
    gameViewHeadDispatch(s);
    // Const-path (ViewType >= 4): setCameraLib() (the special-view camera).
    stepSetCameraLib(s);

    // B dispatch (0x1dc3c0): if ViewType <= 2 -> SWAY else D.
    if (s.viewTypeNative <= 2) {
        // ── SWAY block (0x1dc86c) — the VT <= 2 cab/outer view. ──────────────
        gameViewSwayBlock(s);
    } else {
        // ── D block (0x1dc3c8) — the VT > 2 denkey/wide view. ─────────────────
        // The original's RIGET sweep (RiGetRoutePosAnsMainIDBroad /
        // RiGetVecAnsMainIDBroad) searches the RailTable's tag window and updates
        // mainRailTagID / view-block+0x150. The clean room has no RailTable tag
        // system (it uses route positions), so the RIGET sweep is a non-portable
        // seam; the D block's portable outputs are the wideView EMA, the
        // getPlayKey reset, and the VT3 GameViewUpdate() call.
        const int vt = s.viewTypeNative;
        // D-gate (UNSIGNED): if ((unsigned)(VT-2) > 4) -> re-entry.
        const bool dgate = (static_cast<unsigned>(vt - 2) > 4u);
        (void)dgate;  // the re-entry path (VT > 6) is handled by setCameraLib above.
        if (!dgate && vt == 3) {
            // VT3: GameViewUpdate() first.
            GameViewUpdate();
        }
        // r6 = wideView, zeroed for VT 2-6 ((unsigned)(VT-2) < 5); WIDE_EMA is
        // reachable from VT >= 7 only. RIGET gate: wideView==1 && (GC & 0x202).
        int r6 = s.wideView;
        if (static_cast<unsigned>(vt - 2) < 5u) r6 = 0;
        if (s.wideView == 1 && (s.gameCondition & 0x202) == 0) {
            // NOT the RIGET path (the sweep itself is the documented non-portable
            // seam): the DENKEY hold decode runs toward 0 (no hardware).
            s.mainViewRot[2] = denkeyHoldDecode(0u, s.mainViewRot[2], false);  // ryHold
            s.mainViewRot[3] = denkeyHoldDecode(0u, s.mainViewRot[3], false);  // rxHold
        }
        if (r6 == 1) {
            // WIDE_EMA: decay += hold*gain with the ±π/6 / π/9 clamps; resume
            // NORMAL_DECAY once the holds are 0 and the decay is inside band.
            const bool ryDone = wideEmaStep(s.mainViewRot[1], s.mainViewRot[2], false);
            const bool rxDone = wideEmaStep(s.mainViewRot[0], s.mainViewRot[3], true);
            if (ryDone && rxDone) {
                wideViewDecay(s.mainViewRot[0]);
                wideViewDecay(s.mainViewRot[1]);
            }
        } else {
            // NORMAL_DECAY (0x1dc4b6): _MainViewRot[+4] then [+0], x *= 0.9
            // with the ±0.001 epsilon snap.
            wideViewDecay(s.mainViewRot[1]);  // ry decay
            wideViewDecay(s.mainViewRot[0]);  // rx decay
        }
        // GETPLAYKEY (0x1dbaec): k & 0x10000 zeroes ALL 16 bytes of
        // _MainViewRot (vst1.32 {d16,d17}, groundtruth:240-243).
        if ((s.playKey & 0x10000u) != 0) {
            s.mainViewRot[0] = 0.0f; s.mainViewRot[1] = 0.0f;
            s.mainViewRot[2] = 0.0f; s.mainViewRot[3] = 0.0f;
        }
    }

    gameViewCantDispatch(s);
    // (VT >= 3: nothing — the specialCam* pose from setCameraLib/GameViewUpdate is the view.)
}

// The cab part of GameViewProc (the SWAY block and the CANT dispatch) for a frame the Run step does not reach: the Start mode, where the
// original's GameTask 0x1e718c still runs its whole active frame (mainMap() = startMapFunc returns 1, then ttTrainGo, moveMap,
// GameViewProc ...). startMapFunc starts the random cab sway (set_cantrange) in exactly this mode, while the doors are open and the
// passengers board, so the oscillators have to be stepped here. Nothing happens for the exterior / special views (outerViewStartFrame).
inline void gameViewCabStartFrame(GameState& s) {
    if (s.route.binding == nullptr || s.viewTypeNative > 2) return;
    gameViewInitEnsure(s);
    gameViewSwayBlock(s);
    gameViewCantDispatch(s);
}

}  // namespace dgf
