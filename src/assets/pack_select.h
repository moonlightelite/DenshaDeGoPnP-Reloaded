// pack_select.h - the in-run area-pack selection (host side of the original's bank flip).
//
// The original keeps ONE area resident per bank (_MapArea / MapBank) and moves it from the rail tag alone, with hysteresis:
// MainGameMapCheck 0x1edd48 (Ghidra + Binary Ninja agree), every frame, with _MainRailTagID:
//   _RunMove > 0 (after pre-loading area + 1 into the other bank): _MapHead[_MapArea].+8 < tag  ->  _MapArea += 1, ChangeMapBank()
//   _RunMove < 0 and _MapArea > 0:                                 tag < _MapHead[_MapArea - 1].+8  ->  _MapArea -= 1, ChangeMapBank()
//   _RunMove == 0: nothing moves (a parked train never flips).
// (+8 = the area's midpoint threshold that setMapData 0x1ed7e8 writes into map.dat entry 5; PosToMapArea 0x209600 is the same
// partition without the hysteresis.) Route boundaries play no part: a route that straddles two areas is served by the pack of
// the CURRENT area, and an areapacNN window spans the areas NN - 1 .. NN + 1 (osakab_d areapac13 = rails 6617..8660 =
// _MapHead[12].lower .. _MapHead[14].upper), so the resident pack always holds the rails around the cab.
//
// The host samples the route with window-local rail indices (AreaRouteBinding::samplePosition), so the active window must also
// hold the rails of the cursor route. The 2026-11-02 fix (Yamanote d06, reverse loop: the partition names areapac27, whose
// window starts at rail 11285, while the cursor route 1133 starts below it) anchored the pack on the route's own start rail
// ALWAYS. That kept the previous pack until the cursor ENTERED the next route: on Osaka 31 leg 2 (route 519 = rails 7387..7554,
// area 12 at its start, area 13 from rail 7465) the cab stood at rail 7553 with areapac12 resident, 90 rails after the
// original's flip, and the buildings that only areapac13 authors ahead of the cab were missing. The route-start rule is now the
// FALLBACK, taken only when the pack of the original's _MapArea does not cover the cursor route.
#pragma once
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace dgf {

// A pack's rail window in global rail indices, [start, end) (end = railStart + RailTable count).
struct PackSelWindow {
    int32_t start = 0;
    int32_t end = 0;
};

// True when the window holds every rail of the route [routeStartRail, routeEndRail] (both inclusive: RouteTableEntry
// railStartIdx / railEndIdx).
inline bool packWindowCoversRoute(const PackSelWindow& w, int32_t routeStartRail, int32_t routeEndRail) {
    return routeStartRail >= w.start && routeEndRail >= routeStartRail && routeEndRail < w.end;
}

// MainGameMapCheck 0x1edd48's area step. `mid[k]` = _MapHead[k].+8 for the `nAreas` valid records; `moveSign` = the sign of
// _RunMove (the direction of the move along the rail axis, 0 = parked). The original takes one step per frame (the other
// bank holds area +- 1 already); a jump of the cursor (teleport, pin) walks as many steps as the tag is past.
inline int mapCheckArea(int area, int32_t tag, int moveSign, const int32_t* mid, int nAreas) {
    if (mid == nullptr || area < 0 || area >= nAreas) return area;
    if (moveSign > 0) {
        while (area + 1 < nAreas && mid[area] < tag) ++area;
    } else if (moveSign < 0) {
        while (area > 0 && tag < mid[area - 1]) --area;
    }
    return area;
}

// "areapac13.dat" -> 13, anything else -> -1 (GameLoadDataMap loads GetAreaPacTbl()[area]: pack NN == area NN).
inline int areaOfPackFileName(const char* name) {
    if (name == nullptr || std::strncmp(name, "areapac", 7) != 0) return -1;
    const char* p = name + 7;
    if (*p < '0' || *p > '9') return -1;
    return std::atoi(p);
}

}  // namespace dgf
