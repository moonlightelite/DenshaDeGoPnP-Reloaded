#pragma once
// ── Tablemenu_Create (0x2230f0) — the train-mode menu table builder ──────────
//
// Original train-mode menu table builder (builds the menu tables
// for the YAMANOTE / CHUO / OSAKA / TOKAIDO / CONDUCTOR modes). The outer loop
// builds the YAMANOTE tables (the _T_entry_command_11 / _T_loot_pointstation /
// _T_loot_entryname / permit_MODETRAIN_YAMANOTE / perflg_MODETRAIN_YAMANOTE
// rows, from the getGameData_direct/getTimeZone diagram data); at the 11th
// row it recurses into the CHUO tables (_T_entry_command_12 + the nested
// 0x55-mask loop), then the OSAKA tables (_T_entry_command_13), then at the
// 13th row the TOKAIDO tables (_T_entry_command_14), and at the 18th row the
// CONDUCTOR tables (_T_entry_command_15, 4 rows, then RETURN).
//
// Source of truth (DUAL decompiler, per the port contract):
//   Ghidra program "dgf" (Tablemenu_Create @ 0x2230f0) + BinaryNinja
//   "dgf.bndb" (_Z16Tablemenu_Createv @ 0x2230f0). The two agree on the 5-mode
//   table build (the OT_statin_* arrays, the _T_entry_command_* rows, the
//   _T_loot_pointstation / _T_loot_entryname columns, the permit/perflg
//   MODETRAIN flags, the 0x55-mask CHUO loop, the Tableset_Statin_Con call).
//
// The diagram data (the DGF_DiagramMetadata at getGameData_direct(i)+0x24) is
// the source of truth for the per-train fields (the train_metadata_2_source_04
// / train_no_source_0c / line_family_first_entry_flag_00 / bg_light_no_08 /
// boundary_0_20..boundary_5_34 fields). The OT_statin_* arrays + the
// _T_entry_command_* / _T_loot_pointstation / _T_loot_entryname / _T_daiya_muki
// tables + the permit/perflg MODETRAIN flags are bindable seams (the host
// binds the production mirrors). The host must supply diagram-indexed
// metadata/time-zone callbacks and directionRows before enabling this path.
// Native GameState is not layout-compatible with the packed ARM game data.
#include <cstdint>
#include <cstring>
#include "route_menu_data.h"

#include "native_ports.h"
#include "game_loop.h"  // nativeGameSession, _game_data

namespace dgf {

namespace tablemenu_detail {

// ── Diagram-metadata offsets (the DGF_DiagramMetadata at +0x24) ──────────────
inline constexpr uint32_t kDiagTrainMetadata2Source04 = 0x04;
inline constexpr uint32_t kDiagTrainNoSource0c = 0x0c;
inline constexpr uint32_t kDiagLineFamilyFlag00 = 0x3c; // second 0x3c-byte metadata record
inline constexpr uint32_t kDiagTrainInfo40 = 0x40;
inline constexpr uint32_t kDiagBgLightNo08 = 0x44;
inline constexpr uint32_t kDiagBoundary0_20 = 0x20;
inline constexpr uint32_t kDiagEndStation1c = 0x1c;
inline constexpr uint32_t kDiagBoundary1_24 = 0x24;
inline constexpr uint32_t kDiagBoundary2_28 = 0x28;
inline constexpr uint32_t kDiagBoundary3_2c = 0x2c;
inline constexpr uint32_t kDiagBoundary4_30 = 0x30;
inline constexpr uint32_t kDiagBoundary5_34 = 0x34;

// ── Global-data seams (bindable; host binds the production mirrors) ──────────
inline int* p_OT_statin_yam = nullptr;
inline int* p_OT_statin_chu = nullptr;
inline int* p_OT_statin_osa = nullptr;
inline int* p_OT_statin_tok = nullptr;
inline void bindOT_statin_yam(int* p) { p_OT_statin_yam = p; }
inline void bindOT_statin_chu(int* p) { p_OT_statin_chu = p; }
inline void bindOT_statin_osa(int* p) { p_OT_statin_osa = p; }
inline void bindOT_statin_tok(int* p) { p_OT_statin_tok = p; }

inline int* p_OT_weather = nullptr;
inline int* p_OT_enginform = nullptr;
inline int* p_OT_traininfo = nullptr;
inline void bindOT_weather(int* p) { p_OT_weather = p; }
inline void bindOT_enginform(int* p) { p_OT_enginform = p; }
inline void bindOT_traininfo(int* p) { p_OT_traininfo = p; }

inline int* p_DAT_00432b4c = nullptr;
inline int* p_DAT_00432b74 = nullptr;
inline int* p_T_daiya_muki = nullptr;
inline void bindDAT_00432b4c(int* p) { p_DAT_00432b4c = p; }
inline void bindDAT_00432b74(int* p) { p_DAT_00432b74 = p; }
inline void bindT_daiya_muki(int* p) { p_T_daiya_muki = p; }

inline char* p_T_entry_command_11 = nullptr;
inline char* p_T_entry_command_12 = nullptr;
inline char* p_T_entry_command_13 = nullptr;
inline char* p_T_entry_command_14 = nullptr;
inline char* p_T_entry_command_15 = nullptr;
inline char* p_T_loot_pointstation = nullptr;
inline char* p_T_loot_entryname = nullptr;
inline void bindT_entry_command_11(char* p) { p_T_entry_command_11 = p; }
inline void bindT_entry_command_12(char* p) { p_T_entry_command_12 = p; }
inline void bindT_entry_command_13(char* p) { p_T_entry_command_13 = p; }
inline void bindT_entry_command_14(char* p) { p_T_entry_command_14 = p; }
inline void bindT_entry_command_15(char* p) { p_T_entry_command_15 = p; }
inline void bindT_loot_pointstation(char* p) { p_T_loot_pointstation = p; }
inline void bindT_loot_entryname(char* p) { p_T_loot_entryname = p; }

inline short* p_permit_MODETRAIN_YAMANOTE = nullptr;
inline short* p_permit_MODETRAIN_CHUO = nullptr;
inline short* p_permit_MODETRAIN_OSAKA = nullptr;
inline short* p_permit_MODETRAIN_TOKAIDO = nullptr;
inline short* p_permit_MODETRAIN_CONDUCTOR = nullptr;
inline short* p_perflg_MODETRAIN_YAMANOTE = nullptr;
inline short* p_perflg_MODETRAIN_CHUO = nullptr;
inline short* p_perflg_MODETRAIN_OSAKA = nullptr;
inline short* p_perflg_MODETRAIN_TOKAIDO = nullptr;
inline short* p_perflg_MODETRAIN_CONDUCTOR = nullptr;
inline void bindPermitMODETRAIN_YAMANOTE(short* p) { p_permit_MODETRAIN_YAMANOTE = p; }
inline void bindPermitMODETRAIN_CHUO(short* p) { p_permit_MODETRAIN_CHUO = p; }
inline void bindPermitMODETRAIN_OSAKA(short* p) { p_permit_MODETRAIN_OSAKA = p; }
inline void bindPermitMODETRAIN_TOKAIDO(short* p) { p_permit_MODETRAIN_TOKAIDO = p; }
inline void bindPermitMODETRAIN_CONDUCTOR(short* p) { p_permit_MODETRAIN_CONDUCTOR = p; }
inline void bindPerflgMODETRAIN_YAMANOTE(short* p) { p_perflg_MODETRAIN_YAMANOTE = p; }
inline void bindPerflgMODETRAIN_CHUO(short* p) { p_perflg_MODETRAIN_CHUO = p; }
inline void bindPerflgMODETRAIN_OSAKA(short* p) { p_perflg_MODETRAIN_OSAKA = p; }
inline void bindPerflgMODETRAIN_TOKAIDO(short* p) { p_perflg_MODETRAIN_TOKAIDO = p; }
inline void bindPerflgMODETRAIN_CONDUCTOR(short* p) { p_perflg_MODETRAIN_CONDUCTOR = p; }

inline int* p_gameStatus = nullptr;
inline int* p_playerData = nullptr;
inline void bindGameStatus(int* p) { p_gameStatus = p; }
inline void bindPlayerData(int* p) { p_playerData = p; }

inline int* p_data_61bf08 = nullptr;
inline int* p_data_61b8c4 = nullptr;
inline int* p_data_617488 = nullptr;
inline int* p_data_616b78 = nullptr;
inline void bindData_61bf08(int* p) { p_data_61bf08 = p; }
inline void bindData_61b8c4(int* p) { p_data_61b8c4 = p; }
inline void bindData_617488(int* p) { p_data_617488 = p; }
inline void bindData_616b78(int* p) { p_data_616b78 = p; }

inline int* p_T_daiya_muki_0x9c = nullptr;
inline int* p_T_daiya_muki_0xec = nullptr;
inline int* p_T_daiya_muki_0x13c = nullptr;
inline void bindT_daiya_muki_0x9c(int* p) { p_T_daiya_muki_0x9c = p; }
inline void bindT_daiya_muki_0xec(int* p) { p_T_daiya_muki_0xec = p; }
inline void bindT_daiya_muki_0x13c(int* p) { p_T_daiya_muki_0x13c = p; }

}  // namespace tablemenu_detail

// ── The per-train row builder (the YAMANOTE/CHUO/OSAKA/TOKAIDO/CONDUCTOR
//     shared row: byte offsets in the original ARM structures.
static inline void buildTrainRow(
    uint32_t row, const int* diag, const int* station, char* command, char* points,
    char* names, short* permit, short* flags, uint32_t pointOffset, uint32_t nameOffset,
    uint32_t flagOffset, const int* direction, int*, bool conductor,
    int diagramIndex = -1, int timeZone = 0) {
    namespace d = tablemenu_detail;
    if (!diag || !station || !command || !points || !names || !permit || !flags ||
        !direction || !d::p_OT_weather || !d::p_OT_enginform || !d::p_OT_traininfo ||
        !d::p_DAT_00432b4c || !d::p_DAT_00432b74 ||
        !d::p_gameStatus || !d::p_playerData) return;
    if (diagramIndex < 0) diagramIndex = static_cast<int>(row);
    const auto read = [&](unsigned offset) { return diag[offset / 4]; };
    const auto put = [](char* base, unsigned offset, int value) {
        std::memcpy(base + offset, &value, sizeof(value));
    };
    char* point = points + pointOffset;
    char* name = names + nameOffset;
    const int weather = read(0x04), info = read(0x3c);
    permit[flagOffset / 2] = static_cast<short>(read(0x0c) + 1);
    put(command, 0x1c, d::p_OT_weather[weather * 2]);
    put(name, 0x10, d::p_DAT_00432b4c[weather * 2]);
    put(command, 0x10, d::p_OT_enginform[info * 2]);
    put(name, 8, d::p_DAT_00432b74[info * 2]);
    put(command, 0x14, d::p_OT_traininfo[read(0x40)]);
    d::p_gameStatus[0x354 / 4] = timeZone;
    put(command, 0x18, timeZone + 0x1c9);
    put(name, 0xc, timeZone + 0x11a);
    put(command, 0x20, direction[1] + 0x29f);
    put(command, 8, read(0x44));
    if (!conductor) {
        put(command, 0xc, static_cast<int>(row) + 0x1b4);
        put(command, 0x28, 0x244);
    }
    // station points are 32-bit writes at byte offsets. Six occupied
    // boundaries intentionally reach the following 0x18-stride record.
    put(command, 0x24, station[read(0x20)]);
    put(name, 0, station[read(0x20)]);
    for (unsigned boundary = 0; boundary < 6; ++boundary) {
        const int stationIndex = read(0x20 + boundary * 4);
        if (stationIndex == -1) {
            put(point, 0, static_cast<int>(boundary));
            const int last = station[read(0x1c + boundary * 4)];
            put(command, 0x2c, last);
            put(name, 4, last);
            break;
        }
        put(point, 4 + boundary * 4, station[stationIndex]);
    }
    const int* player = d::p_playerData + diagramIndex * (0x4c / 4);
    switch (player[0x48 / 4]) {
    case 0: case 1: flags[flagOffset / 2] = 0; break;
    case 2: flags[flagOffset / 2] = -2; break;
    case 3:
        flags[flagOffset / 2] = -1;
        put(command, 8, 0x1a9);
        for (unsigned offset = 0xc; offset <= (conductor ? 0x2cu : 0x30u); offset += 4)
            put(command, offset, 0x285);
        break;
    }
    if (!conductor && row == 0) {
        put(command, 0x10, 0x229);
        put(command, 0x14, 0x285);
    } else {
        put(command, 0x30, player[0x4c / 4] ? 0x157 : 0x285);
    }
}

// Host adapters must return the requested diagram, never reinterpret the
// host GameState as the original packed _game_data at offset 0x24.
namespace tablemenu_detail {
using MetadataFn = const int* (*)(int diagram);
using TimeZoneFn = int (*)(int diagram);
inline MetadataFn getMetadata = nullptr;
inline TimeZoneFn getTimeZoneDirect = nullptr;
// Original direction-array bases: 0x432e30, 0x432e80, 0x432ed0,
// 0x432f20, 0x432f70. Each pointer is to the first row's word.
inline const int* directionRows[5]{};
}

// getTimeZone_direct(0, diagram): menu classification of the first arrival,
// not the selected session's clock or its background lighting mode.
inline constexpr int routeMenuTimeClass(uint32_t policy, unsigned hour, unsigned minute) {
    if (hour >= 4 && hour <= 9) return 0;
    if (hour == 10) return policy < 2 ? 1 : int(minute > 29);
    if (hour >= 11 && hour <= 14) return 1;
    if (hour == 15) return minute < 30 ? 1 : 2;
    return hour >= 16 && hour <= 18 ? 2 : 3;
}

// Bind only immutable authored inputs. The caller still owns the writable
// output tables, current player records, and game-status mirror.
inline void bindOriginalRouteTableSources() {
    namespace d = tablemenu_detail;
    namespace r = route_menu_data;
    d::getMetadata = [](int diagram) -> const int* {
        return diagram >= 0 && diagram < 78 ? r::kMetadata[diagram] : nullptr;
    };
    d::getTimeZoneDirect = [](int diagram) {
        if (diagram < 0 || diagram >= 78) return 0;
        const auto* t = r::kTimeInputs[diagram];
        return routeMenuTimeClass(t[0], t[1], t[2]);
    };
    // Legacy lookup seams are mutable pointers but the builder only reads them.
    d::p_OT_weather = const_cast<int32_t*>(r::kWeather);
    d::p_DAT_00432b4c = const_cast<int32_t*>(r::kWeather + 1);
    d::p_OT_enginform = const_cast<int32_t*>(r::kEnglish);
    d::p_DAT_00432b74 = const_cast<int32_t*>(r::kEnglish + 1);
    d::p_OT_traininfo = const_cast<int32_t*>(r::kTrainInfo);
    d::p_OT_statin_yam = const_cast<int32_t*>(r::kStationsYamanote + 1);
    d::p_OT_statin_chu = const_cast<int32_t*>(r::kStationsChuo + 1);
    d::p_OT_statin_osa = const_cast<int32_t*>(r::kStationsOsaka + 1);
    d::p_OT_statin_tok = const_cast<int32_t*>(r::kStationsTokaido + 1);
    for (int mode = 0; mode < 5; ++mode) d::directionRows[mode] = r::kDirection[mode];
}

inline void impl_Tablemenu_Create() {
    namespace d = tablemenu_detail;
    if (!d::getMetadata || !d::getTimeZoneDirect) return;
    char* commands[] = {d::p_T_entry_command_11, d::p_T_entry_command_12,
        d::p_T_entry_command_13, d::p_T_entry_command_14, d::p_T_entry_command_15};
    short* permits[] = {d::p_permit_MODETRAIN_YAMANOTE, d::p_permit_MODETRAIN_CHUO,
        d::p_permit_MODETRAIN_OSAKA, d::p_permit_MODETRAIN_TOKAIDO, d::p_permit_MODETRAIN_CONDUCTOR};
    short* flags[] = {d::p_perflg_MODETRAIN_YAMANOTE, d::p_perflg_MODETRAIN_CHUO,
        d::p_perflg_MODETRAIN_OSAKA, d::p_perflg_MODETRAIN_TOKAIDO, d::p_perflg_MODETRAIN_CONDUCTOR};
    const int* stations[] = {d::p_OT_statin_yam, d::p_OT_statin_chu,
        d::p_OT_statin_osa, d::p_OT_statin_tok};
    constexpr int counts[] = {11, 15, 13, 18, 4};
    constexpr int bases[] = {0, 11, 30, 43, 61};
    constexpr int chuo[] = {0, 2, 4, 6, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18};
    for (int mode = 0; mode < 5; ++mode) {
        if (!commands[mode] || !permits[mode] || !flags[mode] || !d::directionRows[mode]) return;
        for (int row = 0; row < counts[mode]; ++row) {
            const int diagram = bases[mode] + (mode == 1 ? chuo[row] : row);
            const int* metadata = d::getMetadata(diagram);
            if (!metadata) return;
            // buildTrainRow consumes direction[1], matching original preincrement.
            const int direction[] = {0, d::directionRows[mode][row]};
            buildTrainRow(row, metadata, stations[mode == 4 ? row : mode],
                commands[mode] + row * 0x50, d::p_T_loot_pointstation, d::p_T_loot_entryname,
                permits[mode], flags[mode], mode * 0x1e0 + row * 0x18,
                mode * 0x190 + row * 0x14, row * 2, direction, nullptr,
                mode == 4, diagram, d::getTimeZoneDirect(diagram));
        }
    }
}

}  // namespace dgf
