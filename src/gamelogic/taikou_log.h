// src/gamelogic/taikou_log.h - DGF_TAIKOU_LOG=<path> (audit tooling, default off): the other-train system's timeline in the same shape as the
// ORIGINAL's fast sampler (tools/lane/orig_route_multi_otr.sh, TLINE=1), so that the two can be compared train by train.
//
// One JSON line per sim frame in which anything of the following changed:
//   {"sf":<sim frame>,"gc":<GameCondition>,"mode":<MainMapMode>,"secs":<game clock secs>,"tcnt":<timecnt>,"rr":[route,dist],"runDist":m,"speed":km/h,
//    "stn":<activeStation>,"rend":0|1,"slots":[[k,used,neg,moveMode,runState,speed,posB,cum,accel,route,dist,trainType,ncar,ready],...],
//    "arm":[entry indices whose trigger is armed],"tr":[[entry,slot,state,phase],...]}
// and one {"build":gen,"table":name,"entries":[[i,row,key,sel,aux,form,kind,spd,route,dist,dir,hasStop,stopPos,mode],...]} line per list build.
// runState: 1 = __readwait (the model is being read), 3 = running (the original's value after __readwait 0x1b5524), 0 = free.
// Pure observation: it reads the state and never writes it.
#pragma once

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "taikou_run.h"

namespace dgf {
namespace tklog {

struct Log {
    std::FILE* f = nullptr;
    std::string last;
    long frame = 0;
    uint32_t builtGen = 0;
    long lines = 0;
    Log() {
        const char* p = std::getenv("DGF_TAIKOU_LOG");
        if (p != nullptr && *p != '\0') f = std::fopen(p, "w");
    }
    ~Log() { if (f != nullptr) std::fclose(f); }
};
inline Log& log() { static Log l; return l; }
inline bool enabled() { return log().f != nullptr; }

// One sim frame (call after tkrun::step, every sim frame).
inline void frame(const tkrun::Sys& S, int gc, int mode, int secs, int tcnt, int route, float dist, float runDist, float speedKmh, int activeStation, bool rend) {
    Log& L = log();
    if (L.f == nullptr) return;
    ++L.frame;
    if (S.built && S.gen != L.builtGen) {
        L.builtGen = S.gen;
        std::fprintf(L.f, "{\"sf\":%ld,\"build\":%u,\"table\":\"%s\",\"file\":\"%s\",\"tlist\":%zu,\"entries\":[", L.frame, S.gen, S.table != nullptr ? S.table->name : "", S.tlistName.c_str(),
                     S.tlist != nullptr ? S.tlist->size() : static_cast<size_t>(0));
        for (size_t i = 0; i < S.list.size(); ++i) {
            const tkrun::Entry& e = S.list[i];
            std::fprintf(L.f, "%s[%zu,%d,%d,%u,%u,%d,%d,%d,%d,%.3f,%d,%d,%.2f,%u]", i ? "," : "", i, e.rowIdx, e.row->stationKey, e.row->selector, e.row->auxId,
                         e.row->trainForm, e.ext->kind, e.ext->speedKmh, e.trigRoute, e.trigDist, e.trigDir, e.hasStop ? 1 : 0, e.stopPos, e.row->mode);
        }
        std::fprintf(L.f, "]}\n");
    }
    char buf[4096];
    int n = std::snprintf(buf, sizeof buf, "\"gc\":%d,\"mode\":%d,\"secs\":%d,\"tcnt\":%d,\"rr\":[%d,%.4f],\"runDist\":%.4f,\"speed\":%.4f,\"stn\":%d,\"rend\":%d,\"slots\":[",
                          gc, mode, secs, tcnt, route, dist, runDist, speedKmh, activeStation, rend ? 1 : 0);
    for (int k = 1; k < 3; ++k) {
        const tkrun::Train& t = S.tr[k];
        int ncar = 0;
        if (t.used) {
            std::vector<tkrun::CarLayout> lay;
            if (tkrun::layoutTrain(t, lay)) ncar = static_cast<int>(lay.size());
        }
        n += std::snprintf(buf + n, sizeof buf - static_cast<size_t>(n), "%s[%d,%d,%d,%d,%d,%.5f,%.5f,%.3f,%.3f,%d,%.3f,%d,%d,%d]", k > 1 ? "," : "", k, t.used ? 1 : 0, t.neg,
                           t.moveMode, !t.used ? 0 : (t.modelReady ? 3 : 1), t.speed, t.posB, t.cum, t.accel, t.route.routeId, t.route.dist, t.trainType, ncar,
                           t.used && t.modelReady ? 2 : (t.used ? 1 : 0));
    }
    n += std::snprintf(buf + n, sizeof buf - static_cast<size_t>(n), "],\"arm\":[");
    bool first = true;
    for (size_t i = 0; i < S.list.size() && n < 3500; ++i)
        if (S.list[i].trigArmed) { n += std::snprintf(buf + n, sizeof buf - static_cast<size_t>(n), "%s%zu", first ? "" : ",", i); first = false; }
    n += std::snprintf(buf + n, sizeof buf - static_cast<size_t>(n), "],\"tr\":[");
    first = true;
    for (size_t i = 0; i < S.list.size() && n < 3900; ++i)
        if (S.list[i].slot >= 0 || S.list[i].state != 0 || S.list[i].phase != 0) {
            n += std::snprintf(buf + n, sizeof buf - static_cast<size_t>(n), "%s[%zu,%d,%d,%d]", first ? "" : ",", i, S.list[i].slot, S.list[i].state, S.list[i].phase);
            first = false;
        }
    n += std::snprintf(buf + n, sizeof buf - static_cast<size_t>(n), "]");
    const std::string body(buf, static_cast<size_t>(n));
    // The change test keys on the discrete state only (slot used / ready / neg / moveMode, the armed set, the entry states, the main map mode, the render flag);
    // the moving values are written every 10th sim frame (the original's sampler sees about 5 frames per 0.2 s).
    std::string key;
    for (int k = 1; k < 3; ++k) {
        const tkrun::Train& t = S.tr[k];
        key += std::to_string(t.used ? 1 : 0) + "," + std::to_string(t.modelReady ? 1 : 0) + "," + std::to_string(t.neg) + "," + std::to_string(t.moveMode) + ";";
    }
    key += body.substr(body.find("\"arm\""));
    key += "|" + std::to_string(mode) + "|" + std::to_string(rend ? 1 : 0);
    if (key == L.last && (L.frame % 10) != 0) return;
    L.last = key;
    std::fprintf(L.f, "{\"sf\":%ld,%s}\n", L.frame, body.c_str());
    if ((++L.lines % 64) == 0) std::fflush(L.f);
}

}  // namespace tklog
}  // namespace dgf
