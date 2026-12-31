// tr_st_through_main_station.h — trStThroughMainStation (0x210b40), the
// through-station resolve, byte-exact port.
//
// trStThroughMainStation():
//   Resolves the next main-station transition: advances the StationList stop
//   keys (data_6ec144 main=next, station_flags++), computes _RunDir+data_6ec158
//   (the next stop index), and sets _NextPos (trStGetStationStopPos or +0x58 by
//   schedule mode 0-3) + _NextRoutePos (trStGetStationStopRoutePos or +0x27c).
//
// The station-state words (data_6ec140/144/154/158/188) and the _SerchDirNext/
// _SerchDirStop globals are module state the clean-room does not carry —
// modelled as file-static mirrors (the original's zero-init state). The
// _RunDir / _StationList / trainMax / _NextRoutePos reuse the existing
// GameState fields.

#pragma once
#include <cstdint>

namespace dgf {

namespace trst {

// ── The station-state word mirrors (data_6ec140/144/154/158/188) ───────────
// data_6ec140: the schedule-stop index (r0).
inline int32_t& stThrough_6ec140() { static int32_t v = 0; return v; }
// data_6ec144: the StationList stop key (r2, advanced by 1).
inline int32_t& stThrough_6ec144() { static int32_t v = 0; return v; }
// data_6ec154: the saved stop index (r3, = _RunDir + data_6ec158 before the
// advance).
inline int32_t& stThrough_6ec154() { static int32_t v = 0; return v; }
// data_6ec158: the StationList stop offset (r3, = _RunDir + old 6ec158).
inline int32_t& stThrough_6ec158() { static int32_t v = 0; return v; }
// data_6ec188: the _NextRoutePos second word (r2_5 = result[1]).
inline int32_t& stThrough_6ec188() { static int32_t v = 0; return v; }
// _SerchDirNext / _SerchDirStop (the search-direction globals, = _RunDir).
inline int32_t& stThrough_SerchDirNext() { static int32_t v = 0; return v; }
inline int32_t& stThrough_SerchDirStop() { static int32_t v = 0; return v; }

// ── The host-bindable seams for the station-state globals the port reads/writes
//    (the clean-room's GameState does not carry data_6ec140/144/154/158/188 or
//    the _SerchDir globals). The host binds the real pointers; unbound -> the
//    mirrors (zero-init). ─────────────────────────────────────────────────────
inline int32_t* p_stThrough_6ec140 = nullptr;
inline int32_t* p_stThrough_6ec144 = nullptr;
inline int32_t* p_stThrough_6ec154 = nullptr;
inline int32_t* p_stThrough_6ec158 = nullptr;
inline int32_t* p_stThrough_6ec188 = nullptr;
inline int32_t* p_stThrough_SerchDirNext = nullptr;
inline int32_t* p_stThrough_SerchDirStop = nullptr;
inline void bindStThroughGlobals(int32_t* r6ec140, int32_t* r6ec144,
                                 int32_t* r6ec154, int32_t* r6ec158,
                                 int32_t* r6ec188, int32_t* serchDirNext,
                                 int32_t* serchDirStop) {
    p_stThrough_6ec140 = r6ec140;
    p_stThrough_6ec144 = r6ec144;
    p_stThrough_6ec154 = r6ec154;
    p_stThrough_6ec158 = r6ec158;
    p_stThrough_6ec188 = r6ec188;
    p_stThrough_SerchDirNext = serchDirNext;
    p_stThrough_SerchDirStop = serchDirStop;
}
inline int32_t& stWord(int32_t* host, int32_t& mirror) {
    return host ? *host : mirror;
}

// _NextPos (the next stop position, = q0 from the trStGetStationStopPos or
// +0x58 compute). The clean-room does not carry it; mirror it.
inline float& stThrough_NextPos() { static float v = 0.0f; return v; }
inline float* p_stThrough_NextPos = nullptr;
inline float& stWordF(float* host, float& mirror) {
    return host ? *host : mirror;
}
}  // namespace trst

// The port uses the GameState for _RunDir/_StationList/trainMax/_NextRoutePos
// (bound via the existing seams) and the host-bindable mirrors for the
// station-state words. The function is declared here; the body is in the
// integration point (native_ports.h) where the GameState + the schedule/station
// seams are in scope. This header provides the mirrors + the bind.

}  // namespace dgf
