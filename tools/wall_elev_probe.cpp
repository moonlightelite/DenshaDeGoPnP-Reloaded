// wall_elev_probe.cpp — 2026-08-12r: is the sight-wall base y an authored
// elevation or a placement defect?
//
// For every pack of a line, at every sight-pointer slot cursor, this reports
//   * railTable[cursor].y  — the same field samplePosition() interpolates
//   * the resolved wall-span record y values (rail|subrail combined stream)
//   * delta = median(span y) - rail y
//   * the LATERAL agreement |dx,dz| of each span point to the nearest rail
//     centerline record — the discriminator between "wrong record" (span is
//     hundreds of metres away) and "right record, different y".
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include "assets/allz.h"
#include "assets/dat_loader.h"
#include "assets/map_data.h"
using namespace dgf;

static std::vector<uint8_t> readFile(const std::string& p) {
  std::ifstream f(p, std::ios::binary);
  return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)),
                              std::istreambuf_iterator<char>());
}

int main(int argc, char** argv) {
  const std::string dir =
      argc > 1 ? argv[1]
               : "$HOME/code/dgtyp3zzzz.tar/Data/cddata/mapdata/"
                 "yamanotea_d";
  std::vector<std::string> packs;
  for (auto& e : std::filesystem::directory_iterator(dir)) {
    std::string n = e.path().filename().string();
    if (n.rfind("areapac", 0) == 0 && e.path().extension() == ".dat")
      packs.push_back(e.path().string());
  }
  std::sort(packs.begin(), packs.end());

  std::vector<float> allDelta;
  std::vector<float> allLateral;
  for (const auto& p : packs) {
    auto raw = readFile(p);
    if (allzHeaderCheck(raw.data(), raw.size()) <= 0) continue;
    auto dec = allzDecompress(raw.data(), raw.size());
    DatContainer outer = parseDat(dec.data(), dec.size());
    AreaPackData ap = parseAreaPack(outer);
    if (!ap.hasSceneryTables) continue;
    const std::string name = std::filesystem::path(p).filename().string();

    std::vector<float> packDelta, packLat;
    const int32_t railCount = static_cast<int32_t>(ap.railTable.count);
    for (int cursor = 0; cursor < railCount; cursor += 16) {
      auto spans = collectSightWallSpansForRail(ap, cursor);
      if (spans.empty()) continue;
      const float railY = ap.railTable.entries[static_cast<size_t>(cursor)].y;
      std::vector<float> ys;
      for (const auto& s : spans) {
        std::vector<float> xyz;
        appendWallSpanPath(ap, s, xyz, 64);
        for (size_t i = 0; i + 2 < xyz.size(); i += 3) {
          ys.push_back(xyz[i + 1]);
          // nearest rail centerline record in x/z
          float best = 1e30f;
          for (int32_t r = 0; r < railCount; ++r) {
            const auto& e = ap.railTable.entries[static_cast<size_t>(r)];
            const float dx = e.x - xyz[i], dz = e.z - xyz[i + 2];
            const float d = dx * dx + dz * dz;
            if (d < best) best = d;
          }
          packLat.push_back(std::sqrt(best));
        }
      }
      if (ys.empty()) continue;
      std::sort(ys.begin(), ys.end());
      const float med = ys[ys.size() / 2];
      packDelta.push_back(med - railY);
    }
    if (packDelta.empty()) continue;
    std::vector<float> d = packDelta, l = packLat;
    std::sort(d.begin(), d.end());
    std::sort(l.begin(), l.end());
    std::printf(
        "%-14s slots=%zu  dY min/med/max = %7.2f /%7.2f /%7.2f   "
        "lateral med/p95/max = %6.2f /%6.2f /%6.2f\n",
        name.c_str(), d.size(), d.front(), d[d.size() / 2], d.back(),
        l[l.size() / 2], l[static_cast<size_t>(l.size() * 0.95)], l.back());
    allDelta.insert(allDelta.end(), d.begin(), d.end());
    allLateral.insert(allLateral.end(), l.begin(), l.end());
  }
  std::sort(allDelta.begin(), allDelta.end());
  std::sort(allLateral.begin(), allLateral.end());
  if (allDelta.empty()) return 0;
  std::printf("\nLINE TOTAL slots=%zu  dY: ", allDelta.size());
  for (double q : {0.0, 0.05, 0.25, 0.5, 0.75, 0.95, 1.0}) {
    size_t i = static_cast<size_t>(q * (allDelta.size() - 1));
    std::printf("p%02.0f=%.2f ", q * 100, allDelta[i]);
  }
  std::printf("\n           lateral: ");
  for (double q : {0.0, 0.5, 0.95, 1.0}) {
    size_t i = static_cast<size_t>(q * (allLateral.size() - 1));
    std::printf("p%02.0f=%.2f ", q * 100, allLateral[i]);
  }
  // histogram of dY
  std::printf("\n           dY histogram (1 m bins):\n");
  for (int b = -10; b <= 12; ++b) {
    size_t c = 0;
    for (float v : allDelta)
      if (v >= b && v < b + 1) ++c;
    if (c) std::printf("             [%3d,%3d) %6zu %5.1f%%\n", b, b + 1, c,
                       100.0 * c / allDelta.size());
  }
  return 0;
}
