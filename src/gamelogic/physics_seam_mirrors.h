// physics_seam_mirrors.h — ATC wave (2026-09-10, PortOrchestrator-2).
//
// Seam mirror for the 4th-gen PHYSICS ATC trio (getBrakePower 0x1b91b8 /
// controlAtc 0x1baa4c / _put_atclimit 0x1d3c54; the byte-exact impls live in
// physics.h behind the atc_detail:: seam slots). This header:
//   * materializes the original 0x6d2494 atcGrp block as a file-static
//     mirror (with the 0x20 headroom controlAtc's fallback walk needs:
//     the walk spans [base-0x20, base+0x1E0) — do-while, 64 iterations,
//     step -8, disasm 0x1bac52/0x1bac5a),
//   * keeps the DAT_005bdb3x navi-icon words + the 0x6d4ce4 frame counter
//     as host-observable state (the clean-room GL navi strip does not
//     consume the icon words yet),
//   * embeds the two rodata tables (0x429be0 depth / 0x429c44 digit pos,
//     extracted byte-for-byte from dgf),
//   * binds every atc_detail:: + set_atc_detail:: slot the trio reads.
//
// INCLUDE FROM main.cpp ONLY: the binder needs the complete GameState
// (game_loop.h) and calls the native_ports.h forwarders (forward-declared
// below — they are defined later in native_ports.h, which includes
// game_loop.h, so including it here would only add a full re-parse).

#pragma once
#include <cstddef>
#include <cstdint>
#include "game_loop.h"   // GameState (complete), RegSprite, physatc_detail
#include "physics.h"     // atc_detail slots (pulls set_atc_detail + types)

namespace dgf {

namespace physatc_detail {
// The original 0x6d2494 block: atcSigBuf 64×8 {u32 ptr, i32 val} @+0x00,
// atcHit @+0x200, frontChk @+0x208, b_Frm @+0x20c, atcEventTop @+0x210.
inline uint8_t atcGrpRegion[0x20 + 0x220] = {0};
inline uint8_t* atcGrpBase() { return atcGrpRegion + 0x20; }
// DAT_005bdb3x — the navi-icon words _put_atclimit writes. The clean-room
// GL navi strip (naviStripTicks) is an independent renderer and does not
// read these yet — host-observable state only, documented unbound-downstream.
inline int32_t naviIconBdb34 = 0;
inline int32_t naviIconBdb38 = 0;
inline int32_t naviIconBdb3c = 0;
inline int32_t naviIconBdb40 = 0;
// 0x6d4ce4 counter — defined in game_loop.h (physatc_detail::naviFrameCounter,
// so test TUs that drive frames link); the per-frame tick lives there too
// (after controlAtsStep: the original's _put_eventtrigger epilogue, gate
// GameCondition bit 1 (PAUSE) clear, +1, wrap at 0xef).
// 0x429be0 — the depth table (7-word stride; the impl reads +0/+4 of
// entries 0..3, k = counter/0x3c with counter ∈ [0, 0xef]).
inline const int32_t kAtcDepthTbl[28] = {
    6, 5, 8, 7, 9, 9, 8,
    7, 9, 9, 8, 4, 3, 6,
    3, 6, 5, 7, 7, 6, 9,
    8, 4, 3, 5, 5, 4, 7,
};
// 0x429c44 — the digit position table (3-word stride; the impl reads
// entries 1..5).
inline const int32_t kAtcDigitPosTbl[18] = {
    3, 1, 0, 0, 6, -4, 0, 9, -7, 0, 1, 0, 0, 0, 6, -4, 0, 9,
};
}  // namespace physatc_detail

// The native_ports.h forwarders the binder binds. They are defined later in
// native_ports.h (the include cycle above), so the ABI-identical 32-bit
// shapes are forward-declared — the gfx seam wave's convention for exactly
// this situation (MMenu_Gettop & co.).
int setEngineWeather(int);
float getSpeed();
int check1ConConductor();
void DenLevelAtc(int);
int getGameMode();
void* getStationStatus();
int trStGetEndStation();
float getFrontTrainPos(int, int, int);
void inGuide(int, int);
void flushoffGuide(int);
void setCommonSpeedLimNext(int, float);
bool checkTriggerPass(int, const void*, float);
float getJudgeDist();
void judgeAtcOverSpeed(int);
void ATCLect_Pass(int);
void setAtcLimit(int);
float getAtcLimit(void*);
void* getTxmDatHead(const void*, int);
// The host name of the original 0x1ac104 entrySprite1 (entrySprite + the
// entry1 {ptr, 1} ledger record; native_ports.h renamed it to avoid the
// 0x1a1c04 album-wrapper collision).
void* entrySprite1Ledger(void*, void*, const RegSprite*);
void entryFastBox1(void*, void*);

// One-shot boot binding (main.cpp, after readCommonTexture so comMem is set).
inline void bindPhysAtcSeamMirrors() {
    auto* s = nativeGameSession();
    if (s == nullptr) return;
    namespace d = atc_detail;
    namespace a = set_atc_detail;
    uint8_t* base = physatc_detail::atcGrpBase();
    // ── The 0x6d2494 block mirror ──
    a::p_atcGrp = base;
    d::p_atcHit = reinterpret_cast<int32_t*>(base + 0x200);
    d::p_atcFallbackStart = base + 0x1E0;
    d::p_atcFallbackEnd = base - 0x20;
    d::p_atcSign = &s->atcSign;
    d::p_gameCondition = &s->gameCondition;
    d::p_gameConditionBk = &s->gameConditionBk;
    // ── getBrakePower inputs (the ttTrainGo-side globals) ──
    d::p_brakeTables = s->physics.brakeTables;
    d::p_extCapa = static_cast<const ExtCapaRecord*>(s->extCapa);
    d::p_brakeEnv = s->physics.brakeEnvironment;
    d::p_inTunnel = &s->inTunnel;
    d::p_emergencyBrakeMode = &s->emergencyBrakeMode;
    d::s_setEngineWeather = &setEngineWeather;
    // ── controlAtc function seams ──
    // getSpeed() 0x1b9d0d is km/h in the original (the native getSpeed() converts train.speed, m/s, the same way). controlAtc compares
    // it with the km/h atcSpeed rows (limit + 1.0).
    d::s_getSpeed = +[]() -> float {
        auto* g = nativeGameSession();
        return g ? g->train.speedKmh() : 0.0f;
    };
    d::s_check1ConConductor = &check1ConConductor;
    d::s_denLevelAtc = &DenLevelAtc;  // [REVISIT] (reviewed 2026-09-12) host no-op (HUD display)
    d::s_getGameMode = &getGameMode;
    // getStationStatus returns the station-status record pointer (void*).
    // The 0-arg native port is disambiguated from the clean-room
    // getStationStatus(int, const vector<StationStatus>&) (progression.h)
    // via the typed static_cast (a bare &getStationStatus is ambiguous).
    d::s_getStationStatus =
        static_cast<d::GetStationStatusFn>(
            static_cast<void* (*)()>(&getStationStatus));
    d::s_trStGetEndStation = &trStGetEndStation;
    d::s_getFrontTrainPos = &getFrontTrainPos;  // [REVISIT] (reviewed 2026-09-12) host no-op
    d::s_inGuide = &inGuide;                    // [REVISIT] (reviewed 2026-09-12) host no-op
    d::s_flushoffGuide = &flushoffGuide;
    d::s_setCommonSpeedLimNext = &setCommonSpeedLimNext;
    // bool vs int return — same register; const void* vs u32 param — the
    // host event pointer is the zero-extended 32-bit pointer.
    d::s_checkTriggerPass =
        reinterpret_cast<d::CheckTriggerPassFn>(&checkTriggerPass);
    d::s_getJudgeDist = &getJudgeDist;
    d::s_judgeAtcOverSpeed = &judgeAtcOverSpeed;
    d::s_atcLectPass = &ATCLect_Pass;  // the [REVISIT (reviewed 2026-09-12: ATCLect_Pass 0x1c737d confirmed) entryLecture] forwarder
    d::s_setAtcLimit = &setAtcLimit;
    // ── _put_atclimit navi-icon seams ──
    d::s_getAtcLimit =
        reinterpret_cast<d::GetAtcLimitFn>(&getAtcLimit);  // float(void*) vs float(u32)
    d::s_getTxmDatHead =
        reinterpret_cast<d::GetTxmDatHeadFn>(&getTxmDatHead);  // const void* vs void*
    d::s_entrySprite1 =
        reinterpret_cast<d::EntrySprite1Fn>(&entrySprite1Ledger);  // int vs void* return
    d::s_entryFastBox1 = &entryFastBox1;
    d::p_gamespman = s->comMem;
    d::p_naviBdb34 = &physatc_detail::naviIconBdb34;
    d::p_naviBdb38 = &physatc_detail::naviIconBdb38;
    d::p_naviBdb3c = &physatc_detail::naviIconBdb3c;
    d::p_naviBdb40 = &physatc_detail::naviIconBdb40;
    d::p_frameCounter = &physatc_detail::naviFrameCounter;
    d::p_depthTbl =
        reinterpret_cast<const uint8_t*>(physatc_detail::kAtcDepthTbl);
    d::p_digitPosTbl =
        reinterpret_cast<const uint8_t*>(physatc_detail::kAtcDigitPosTbl);
    // ── INTENTIONALLY UNBOUND (documented) ──
    // set_atc_detail::p_runDir — the original _RunDir (0x6f0458) is an int
    // stride multiplier; the host train.runDir is a FLOAT (1.0f/-1.0f).
    // Reinterpreting the bits as int32 would corrupt the stride; only the
    // dormant setAtcEventPointTop writer family consumes it.
    // set_atc_detail::s_getEventGrpPointAddr / s_checkEventListUse /
    // s_setAtcEvent — the setAtcEventPointTop writer family reads EVENT_TAG
    // records through the +0x20 source_rail_trig chain, and the host event
    // table (event_system.h EventTag, flattened .type @+0x00) is NOT the
    // original byte layout. atcSigBuf therefore stays empty on the host;
    // controlAtc's fallback walk + frontChk still operate on the zeroed
    // mirror (the original's cold-start state).
}

}  // namespace dgf
