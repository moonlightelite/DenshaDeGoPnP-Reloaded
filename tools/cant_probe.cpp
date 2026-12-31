// cant_probe.cpp — 2026-08-12u: does the shipped RailTable actually carry a
// non-zero cant field (+0x0c, signed Q8 degrees per trRilGetRouteCantAngle
// @0x00208e40)?  Prints, per areapacNN.dat, the nonzero count, the min/max
// raw sample, and the rail index (and hence global metre position, rail*1.25)
// of the strongest bank, so the screenshot capture position is measured
// rather than guessed.
#include <algorithm>
#include <cstdio>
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
  std::string dir = argc > 1 ? argv[1]
                             : "$HOME/code/dgtyp3zzzz.tar/Data/yamanote";
  std::vector<std::string> packs;
  for (auto& e : std::filesystem::directory_iterator(dir)) {
    std::string n = e.path().filename().string();
    if (n.rfind("areapac", 0) == 0 && e.path().extension() == ".dat")
      packs.push_back(e.path().string());
  }
  std::sort(packs.begin(), packs.end());
  long long grandNonzero = 0, grandTotal = 0;
  int grandMax = 0;
  std::string grandWhere;
  for (auto& p : packs) {
    auto raw = readFile(p);
    if (allzHeaderCheck(raw.data(), raw.size()) <= 0) continue;
    auto dec = allzDecompress(raw.data(), raw.size());
    AreaPackData ap = parseAreaPack(parseDat(dec.data(), dec.size()));
    int nz = 0, mn = 0, mx = 0;
    size_t mxIdx = 0;
    for (size_t i = 0; i < ap.railTable.entries.size(); i++) {
      int c = ap.railTable.entries[i].cantDegQ8;
      if (c != 0) nz++;
      if (c < mn) mn = c;
      if (c > mx || -c > mx) {
        if (std::abs(c) > mx) { mx = std::abs(c); mxIdx = i; }
      }
    }
    grandNonzero += nz;
    grandTotal += (long long)ap.railTable.entries.size();
    const int globalRail = ap.railStart + (int)mxIdx;
    if (mx > grandMax) {
      grandMax = mx;
      char buf[256];
      snprintf(buf, sizeof(buf), "%s rail %d (%.2f m) raw %d",
               std::filesystem::path(p).filename().string().c_str(), globalRail,
               globalRail * 1.25, mx);
      grandWhere = buf;
    }
    printf("%-16s rails=%5zu nonzeroCant=%5d (%.1f%%) min=%d max|c|=%d "
           "at local %zu global %d (%.2f m) = %.3f deg\n",
           std::filesystem::path(p).filename().string().c_str(),
           ap.railTable.entries.size(), nz,
           ap.railTable.entries.empty()
               ? 0.0
               : 100.0 * nz / (double)ap.railTable.entries.size(),
           mn, mx, mxIdx, globalRail, globalRail * 1.25, mx / 256.0);
  }
  printf("\nTOTAL rails=%lld nonzeroCant=%lld (%.1f%%)  strongest: %s = %.3f deg\n",
         grandTotal, grandNonzero,
         grandTotal ? 100.0 * grandNonzero / (double)grandTotal : 0.0,
         grandWhere.c_str(), grandMax / 256.0);
  return 0;
}
