// taikou_stop_probe - the stop marker (setTrainEventTbl 0x1c0c30 / searchTaikouStop 0x1c0fb4) every other-train list entry gets, per area pack bank.
//
// The port builds the list (tkrun::build, gamelogic/taikou_run.h) against the AreaRouteBinding of the area pack that is active at the run start; the original builds it
// against its one RouteTable. If the route walk (RilGetRoutePosDistForword 0x209104) depended on the pack bound at build time, the same entry would get a different stop
// position per pack. This tool builds the list once per areapacNN.dat of a map directory and prints the entries whose stop position (hasStop / stopPos) differs between the
// packs, and with `-v` the whole candidate list of the given entries.
//
//   taikou_stop_probe MAPDIR "TOK D01" [-v ENTRY,ENTRY,...]       (MAPDIR contains map.dat and areapacNN.dat; the title selects the pass table)
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>
#include "assets/allz.h"
#include "assets/dat_loader.h"
#include "assets/map_data.h"
#include "gamelogic/taikou_run.h"
using namespace dgf;

static std::vector<uint8_t> readFile(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

int main(int argc, char** argv) {
    if (argc < 3) { std::printf("usage: taikou_stop_probe MAPDIR TITLE [-v ENTRY,...]\n"); return 1; }
    const std::string dir = argv[1];
    const char* title = argv[2];
    std::set<int> verbose;
    if (argc >= 5 && std::string(argv[3]) == "-v") {
        std::stringstream ss(argv[4]);
        std::string t;
        while (std::getline(ss, t, ',')) verbose.insert(std::atoi(t.c_str()));
    }
    auto raw = readFile(dir + "/map.dat");
    if (allzHeaderCheck(raw.data(), raw.size()) <= 0) { std::printf("%s/map.dat unreadable\n", dir.c_str()); return 2; }
    auto dec = allzDecompress(raw.data(), raw.size());
    MapData m = parseMapData(parseDat(dec.data(), dec.size()));
    std::vector<std::string> packs;
    for (auto& e : std::filesystem::directory_iterator(dir)) {
        const std::string n = e.path().filename().string();
        if (n.rfind("areapac", 0) == 0 && e.path().extension() == ".dat") packs.push_back(e.path().string());
    }
    std::sort(packs.begin(), packs.end());
    struct Res { bool has; float stop; size_t nev; };
    std::map<int, std::map<std::string, Res>> byEntry;
    size_t entries = 0;
    for (const std::string& p : packs) {
        auto r2 = readFile(p);
        if (allzHeaderCheck(r2.data(), r2.size()) <= 0) continue;
        auto d2 = allzDecompress(r2.data(), r2.size());
        AreaPackData ap = parseAreaPack(parseDat(d2.data(), d2.size()));
        AreaRouteBinding b{&m, &ap};
        if (!b.isValid()) continue;
        tkrun::Sys S;
        tkrun::build(S, b, title);
        entries = S.list.size();
        const std::string pn = std::filesystem::path(p).filename().string();
        for (size_t i = 0; i < S.list.size(); ++i) {
            const tkrun::Entry& e = S.list[i];
            byEntry[static_cast<int>(i)][pn] = Res{e.hasStop, e.stopPos, e.events.size()};
            if (verbose.count(static_cast<int>(i)) && p == packs.front()) {
                std::printf("%s entry %zu key %d trig %d/%.3f dir %d hasStop %d stop %.2f events:", pn.c_str(), i, static_cast<int>(e.row->stationKey), e.trigRoute, static_cast<double>(e.trigDist),
                            e.trigDir, e.hasStop ? 1 : 0, static_cast<double>(e.stopPos));
                for (const auto& ev : e.events) std::printf(" [0x%x %.2f]", ev.selector, static_cast<double>(ev.pos));
                std::printf("\n");
            }
        }
    }
    // -sweep: the stop of each verbose entry for every PointPack selector 0..31 (pointSel = the row's +0x18 word), on the first pack
    if (!verbose.empty() && !packs.empty() && argc >= 6 && std::string(argv[5]) == "-sweep") {
        auto r2 = readFile(packs.front());
        auto d2 = allzDecompress(r2.data(), r2.size());
        AreaPackData ap = parseAreaPack(parseDat(d2.data(), d2.size()));
        AreaRouteBinding b{&m, &ap};
        tkrun::Sys S;
        tkrun::build(S, b, title);
        for (int idx : verbose) {
            if (idx < 0 || idx >= static_cast<int>(S.list.size())) continue;
            const tkrun::Entry& e = S.list[static_cast<size_t>(idx)];
            std::printf("entry %d (row pointPack %u):", idx, e.row->pointPack);
            for (int sel = 0; sel < 32; ++sel) {
                float pos = 0.0f;
                std::vector<tkrun::TrainEvent> ev;
                const bool ok = tkrun::searchStop(b, e, sel, &pos, &ev);
                std::printf(" %d:%s%.1f", sel, ok ? "" : "-/", static_cast<double>(pos));
            }
            std::printf("\n");
        }
    }
    std::printf("%zu packs, %zu entries\n", packs.size(), entries);
    int differing = 0;
    for (const auto& kv : byEntry) {
        bool diff = false;
        const Res* first = nullptr;
        for (const auto& pr : kv.second) {
            if (first == nullptr) first = &pr.second;
            else if (pr.second.has != first->has || pr.second.stop != first->stop) diff = true;
        }
        if (!diff) continue;
        ++differing;
        std::printf("entry %d differs between packs:", kv.first);
        for (const auto& pr : kv.second) std::printf(" %s=%s%.2f(%zu ev)", pr.first.c_str(), pr.second.has ? "" : "none/", static_cast<double>(pr.second.stop), pr.second.nev);
        std::printf("\n");
    }
    std::printf("%d of %zu entries have a pack-dependent stop\n", differing, byEntry.size());
    return 0;
}
