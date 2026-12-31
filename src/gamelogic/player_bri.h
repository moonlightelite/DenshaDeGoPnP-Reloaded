// player_bri.h - the window type (briNo) of each car of the player's own train: the brightness bands under the station roofs.
//
// The original's setMapTrain 0x1ece64 walks the run's EVENT_TAG list once per frame for every car of the player's train (ev_exec, one cursor per car):
// when the car passes a band event (selector 0xb4..0xb7, positions along the run) it calls setBriTrainRgbA(_britrain, car, CSWTCH.4449[selector - 0xb4])
// (getTrainBriNo 0x1ed0ac: {1, 1, 1, 0}), and procBriTrain then steps the car's colour words toward the template of that window type (train_bri.h:
// template 0 body 96 / 128, template 1 body 72, 72, 74 / 128 on the day set). The state persists: the station-result replay (checkSReplay) puts the
// position back along the route, no event is passed again, and the replay draws the cars with the window type of the stop; the original's replay body
// colour reads 0.5625 x LightColor (window type 1, under the platform roof) against 0.75 x LightColor outside (the Yamanote stop at Shinagawa, st2 frames).
//
// Here the state is a function of the position: setTrainEventTbl 0x1c0c30 / setTrainEventTbl_sub 0x1c0a60 (taikou_run.h searchStop) lists the band events
// along the path from the head (negative positions = behind it), and every car takes the window type makeTaikouList 0x1bedd0 gives a train that starts
// there (searchTrainEvent_Top 0x1c0df8 + searchTrainBriNo_back 0x1c0e58, the BriTrain::spawn loop: car i sits at -sum(2 * len_j) behind the head).
// The host evaluates it every frame outside the replay and keeps the last result for the replay frames.
#pragma once

#include <vector>

#include "taikou_run.h"
#include "train_bri.h"

namespace dgf {
namespace tkrun {

// halfLens: trainmdl +0x20 of each car of the train's car list (the CarLayout order). forward: the run direction (_RunDir >= 0), pointSel: the route
// walker's current point (the branch choice of the link walk).
inline std::vector<int> playerBriNos(const AreaRouteBinding& b, const RoutePosition& head, bool forward, int pointSel, const std::vector<float>& halfLens) {
    Entry trig;
    trig.trigRoute = head.routeId;
    trig.trigDist = head.dist;
    trig.trigDir = forward ? 1 : 0;   // entryRilTrain 0x1b5788: trainId = (line_direction == 0) ? -1 : line_direction
    std::vector<TrainEvent> te;
    searchStop(b, trig, pointSel, nullptr, &te);
    std::vector<BriEvent> ev;
    ev.reserve(te.size());
    for (const TrainEvent& t : te) ev.push_back(BriEvent{t.selector, t.pos});
    std::vector<int> out(halfLens.size(), 0);
    float p = 0.0f;
    for (size_t i = 0; i < halfLens.size(); ++i) {
        const float len = halfLens[i];
        const int top = briSearchTrainEventTop(ev, 0, p, len);
        out[i] = briSearchTrainBriNoBack(ev, top, 0, p, len);
        p = p - (len + len);
    }
    return out;
}

}  // namespace tkrun
}  // namespace dgf
