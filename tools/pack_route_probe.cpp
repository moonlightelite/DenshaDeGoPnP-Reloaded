// pack_route_probe.cpp — V26 investigation: does an area pack's RouteTable
// mirror the line map's RouteTable (same index space), and does a given
// global rail always resolve to a route whose rail span the loaded window
// covers? Prints, per areapacNN.dat, the window, the route count, and for a
// sweep of global rails the route id that contains them plus whether
// AreaRouteBinding::samplePosition() succeeds there.
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include "assets/allz.h"
#include "assets/dat_loader.h"
#include "assets/map_data.h"
#include "assets/route_loader.h"
using namespace dgf;

static std::vector<uint8_t> readFile(const std::string& p) {
  std::ifstream f(p, std::ios::binary);
  return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)),
                              std::istreambuf_iterator<char>());
}

int main(int argc, char** argv) {
  std::string dir = argc > 1 ? argv[1]
                             : "$HOME/code/dgtyp3zzzz.tar/Data/yamanote";
  std::string linePath = argc > 2 ? argv[2] : "";
  MapData lineMap{};
  if (!linePath.empty()) {
    auto raw = readFile(linePath);
    auto us = allzHeaderCheck(raw.data(), raw.size());
    std::vector<uint8_t> dec =
        us > 0 ? allzDecompress(raw.data(), raw.size()) : raw;
    lineMap = parseMapData(parseDat(dec.data(), dec.size()));
    printf("line map %s: routes=%u\n", linePath.c_str(),
           lineMap.routeTable.count);
  }
  std::vector<std::string> packs;
  for (auto& e : std::filesystem::directory_iterator(dir)) {
    std::string n = e.path().filename().string();
    if (n.rfind("areapac", 0) == 0 && e.path().extension() == ".dat")
      packs.push_back(e.path().string());
  }
  std::sort(packs.begin(), packs.end());
  for (auto& p : packs) {
    auto raw = readFile(p);
    if (allzHeaderCheck(raw.data(), raw.size()) <= 0) continue;
    auto dec = allzDecompress(raw.data(), raw.size());
    AreaPackData ap = parseAreaPack(parseDat(dec.data(), dec.size()));
    printf("%s window %d..%d routes=%zu tagged=%d\n",
           std::filesystem::path(p).filename().string().c_str(), ap.railStart,
           ap.railStart + (int)ap.railTable.count, ap.routeTable.entries.size(),
           [&] {
             int t = 0;
             for (auto& r : ap.routeTable.entries)
               if (r.railTagStartIdx >= 0) ++t;
             return t;
           }());
    if (lineMap.hasRouteTable) {
      // Mirror check: same count and same railStartIdx per index?
      size_t n = std::min<size_t>(lineMap.routeTable.count,
                                  ap.routeTable.entries.size());
      size_t mismatch = 0;
      for (size_t i = 0; i < n; i++)
        if (lineMap.routeTable.entries[i].railStartIdx !=
            ap.routeTable.entries[i].railStartIdx)
          ++mismatch;
      printf("   mirror: shared=%zu railStartIdx mismatches=%zu\n", n,
             mismatch);
      AreaRouteBinding b;
      b.lineMap = &lineMap;
      b.activeArea = &ap;
      // Sweep rails across the window; report sample success per route.
      int ok = 0, bad = 0, firstBad = -1;
      for (int rail = ap.railStart;
           rail < ap.railStart + (int)ap.railTable.count; rail += 50) {
        RoutePosition rp = railRoutePositionAt(lineMap, rail * 1.25f);
        float xyz[3];
        if (rp.routeId >= 0 && b.samplePosition(rp.routeId, rp.dist, xyz))
          ++ok;
        else {
          ++bad;
          if (firstBad < 0) firstBad = rail;
        }
      }
      printf("   sweep(step50): ok=%d bad=%d firstBad=%d\n", ok, bad, firstBad);
    }
  }
  return 0;
}
