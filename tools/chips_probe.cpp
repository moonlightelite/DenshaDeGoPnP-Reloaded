// chips_probe.cpp - the route (chip) slices of every diagram with their rows, from gamelogic/diagram_leg.h (getStnameToAllSt_Route 0x1a1350).
// Usage: chips_probe [diagram...]   Build (RPi5 lane tree): g++ -std=c++17 -O1 -I src tools/chips_probe.cpp -o chips_probe
#include <cstdio>
#include <cstdlib>
#include <set>
#include "gamelogic/diagram_leg.h"
using namespace dgf;

int main(int argc, char** argv) {
    std::set<int> only;
    for (int i = 1; i < argc; ++i) only.insert(std::atoi(argv[i]));
    for (const DiagramSchedule& d : lineSchedules(-1)) {
        if (!only.empty() && !only.count(d.diagramId)) continue;
        std::printf("diagram %2d %-10s rows %zu stops %zu:", d.diagramId, d.title, d.stationSeqKeys.size(), d.stops.size());
        for (int route = 0; route < 6; ++route) {
            DiagramSchedule leg;
            int seqOff = 0, stopOff = 0;
            if (!diagramLeg(d, route, &leg, &seqOff, &stopOff)) { std::printf("  [chip %d -]", route); continue; }
            std::printf("  [chip %d rows %d..%zu]", route, seqOff, static_cast<size_t>(seqOff) + leg.stationSeqKeys.size() - 1);
        }
        std::printf("\n");
    }
    return 0;
}
