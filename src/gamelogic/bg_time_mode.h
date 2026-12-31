// ─────────────────────────────────────────────────────────────────────────────
// bg_time_mode.h — the `bg_unitenv` time-of-day mode words (2026-08-11g).
//
// Split out of `render/bg_renderer.h` because `OffTrainLight`
// (native_ports.h, 0x001db934) needs `GetBgTrainTimeMode` and the renderer
// header sits above the ports in the include order.
//
// 0x00567398 `bg_unitenv`: **FIFTEEN** records of 0x28 stride running
// 0x00567398..0x005675f0, which is exactly where the `lightdat_*` tables
// begin — the self-proving bound.  Read at the addresses
// `GetBgTrainTimeMode` (0x001a5008) itself uses, `&DAT_005673ac + no*0x28`.
//
// This CORRECTS the earlier clean-room note that the array is "10 slots,
// runtime-populated, file bytes are zero": that read the shipped-ELF image,
// whose copy of this data sits 0x3000 above the Ghidra project's addresses
// (the same offset 2026-08-11f measured for `carTypeDef`).  Cross-check that
// this is the right array: record 7 — the slot `bg_light_no == 0` defaults
// to — has +0x00 == 0x00567908 == `lightdat_bg_noon_1`, which is exactly the
// default `BgReadData` documents.
//
//   +0x14 train time mode: 1 == night.  `startMapFunc` (0x001e9b80) calls
//         `ForceOnTrainLight` when this is 1, and `OffTrainLight`
//         (0x001db93a) refuses to switch the cab headlight patch off unless
//         it is 0 — so at night the lights stay lit between tunnels.
//   +0x18 map time mode: the _D / _N map asset selector.
//   +0x1c scroll rate: 1 = fixed, 2 = fast, else slow.
// ─────────────────────────────────────────────────────────────────────────────
#pragma once

#include "diagram_meta_data.h"

namespace dgf {

inline constexpr int kBgUnitenvCount = 15;
inline constexpr int kBgTrainTimeMode[kBgUnitenvCount] = {0, 0, 0, 0, 0, 1, 0, 0,
                                                          0, 0, 1, 1, 0, 0, 1};
inline constexpr int kBgMapTimeMode[kBgUnitenvCount] = {0, 0, 0, 0, 0, 1, 0, 0,
                                                        0, 0, 1, 1, 0, 0, 1};
inline constexpr int kBgScrollRate[kBgUnitenvCount] = {0, 0, 0, 0, 0, 0, 0, 0,
                                                       0, 0, 1, 1, 0, 2, 1};

// `bg_light_no` is authored data and the original indexes the array
// unguarded; clamp out-of-range to the 7 default rather than read past it.
inline int bgLightEnvIndex(int lightNo) {
    if (lightNo == 0) lightNo = 7;          // GetBgTrainTimeMode's own default
    if (lightNo < 0 || lightNo >= kBgUnitenvCount) lightNo = 7;
    return lightNo;
}

// The three `Get*` accessors take a GLOBAL diagram index and resolve
// `getGameData_direct(param)->diagram_metadata_ptr_24->bg_light_no_08`
// themselves — they do NOT read the running session's value.  That matters
// because `inLootMenu` (0x001f8938) calls `GetBgTrainTimeMode(iVar34)` to
// preview a menu train for a diagram other than the one being driven.
// Returns 0 when the index is out of the 78-diagram corpus; `bgLightEnvIndex`
// then maps that to the noon default slot 7, which is exactly the original's
// `pDVar1 == NULL -> iVar2 = 7` path.
inline int bgLightNoForDiagram(int diagramIndex) {
    if (diagramIndex < 0 || diagramIndex >= kDiagramCount) return 0;
    return kDiagramBgLightNo[diagramIndex];
}

}  // namespace dgf
