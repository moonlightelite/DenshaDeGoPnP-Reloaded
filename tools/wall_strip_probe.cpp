// wall_strip_probe.cpp — 2026-08-12p: measure the sight-wall strip geometry
// that reaches the renderer, to discriminate the "oversized grey wedge" and
// the "sparse flanks" symptoms (survey 2026-08-12o).
//
// Per built strip (mirroring main.cpp's buildWallStripsFor + gl_renderer's
// emitter) it reports: consecutive path-point spacing, world AABB diagonal,
// nearest vertex distance to the train pose, and the height class. It also
// checks the DAT-level question that decides whether the clean-room's
// "combined [Rail|SubRail] index stream" model is even legal: are the nested
// rail and subrail payloads actually contiguous in the mapped image?
#include <algorithm>
#include <cmath>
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

  for (const auto& p : packs) {
    auto raw = readFile(p);
    if (allzHeaderCheck(raw.data(), raw.size()) <= 0) continue;
    auto dec = allzDecompress(raw.data(), raw.size());
    DatContainer outer = parseDat(dec.data(), dec.size());
    AreaPackData ap = parseAreaPack(outer);
    const std::string name =
        std::filesystem::path(p).filename().string();

    // ── contiguity check: nested entry 1 (Rail) vs entry 2 (SubRail) ──
    // The original's fixup is RailTable_base + units*0x10 unconditionally
    // (GameMappingDataMap @0x001eeabc: `*piVar6 = iVar5 + *piVar6 * 0x10`,
    // iVar5 = RailTable). Indices past RailTableMax therefore read whatever
    // memory follows RailTable. The clean room models that as "the combined
    // stream", which is only equivalent if SubRail immediately follows Rail.
    long gap = -1;
    if (outer.entryCount > 0) {
      auto e0 = outer.getEntryData(0);
      uint32_t nestedMagic = 0;
      if (e0.size() >= 8) std::memcpy(&nestedMagic, e0.data() + 4, 4);
      if (nestedMagic == kDatMagic) {
        DatContainer nest = parseDat(e0.data() + 4, e0.size() - 4);
        if (nest.entryCount > 2) {
          const auto& d1 = nest.entries[1];
          const auto& d2 = nest.entries[2];
          gap = static_cast<long>(d2.offset) -
                (static_cast<long>(d1.offset) + static_cast<long>(d1.size));
        }
      }
    }

    auto spans = collectSightWallSpans(ap);
    const uint32_t railCount = ap.railTable.count;
    const uint32_t combined = railCount + ap.subRailTable.count;
    size_t inRail = 0, inSub = 0, straddle = 0;
    for (const auto& s : spans) {
      if (static_cast<uint32_t>(s.endRecord) <= railCount) ++inRail;
      else if (static_cast<uint32_t>(s.startRecord) >= railCount) ++inSub;
      else ++straddle;
    }
    printf("\n=== %s  rail=%u sub=%u combined=%u  railSubGap=%ld\n",
           name.c_str(), railCount, ap.subRailTable.count, combined, gap);
    printf("    spans=%zu  allInRail=%zu allInSub=%zu straddling=%zu\n",
           spans.size(), inRail, inSub, straddle);

    // Rank exactly as buildWallStripsFor does, anchored at the pack's first
    // rail record (a stand-in train pose that is guaranteed in-window).
    if (railCount == 0 || spans.empty()) continue;
    float anchor[3] = { ap.railTable.entries[0].x, ap.railTable.entries[0].y,
                        ap.railTable.entries[0].z };
    auto spanPos = [&](const SightWallSpan& s, float q[3]) -> bool {
      const uint32_t u = static_cast<uint32_t>(s.startRecord);
      if (u < railCount) {
        q[0] = ap.railTable.entries[u].x; q[1] = ap.railTable.entries[u].y;
        q[2] = ap.railTable.entries[u].z; return true;
      }
      const size_t si = u - railCount;
      if (si >= ap.subRailTable.entries.size()) return false;
      q[0] = ap.subRailTable.entries[si].x;
      q[1] = ap.subRailTable.entries[si].y;
      q[2] = ap.subRailTable.entries[si].z;
      return true;
    };
    auto d2 = [&](const SightWallSpan& s) {
      float q[3];
      if (!spanPos(s, q)) return 0.0f;
      const float dx = q[0] - anchor[0], dy = q[1] - anchor[1],
                  dz = q[2] - anchor[2];
      return dx * dx + dy * dy + dz * dz;
    };
    std::stable_sort(spans.begin(), spans.end(),
                     [&](const SightWallSpan& a, const SightWallSpan& b) {
                       return d2(a) < d2(b);
                     });

    size_t kept = 0, near200 = 0, worstIdx = 0;
    float worstDiag = 0.0f, worstGap = 0.0f, maxPointGap = 0.0f;
    double gapSum = 0.0; size_t gapN = 0;
    std::vector<float> diags;
    for (const auto& sp : spans) {
      if (kept >= 256) break;
      std::vector<float> pts;
      appendWallSpanPath(ap, sp, pts, 64);
      if (pts.size() < 6) continue;
      float mn[3] = { pts[0], pts[1], pts[2] }, mx[3] = { pts[0], pts[1], pts[2] };
      float nearest = 1e30f, biggestGap = 0.0f;
      for (size_t i = 0; i + 2 < pts.size(); i += 3) {
        for (int k = 0; k < 3; ++k) {
          mn[k] = std::min(mn[k], pts[i + k]);
          mx[k] = std::max(mx[k], pts[i + k]);
        }
        const float dx = pts[i] - anchor[0], dy = pts[i + 1] - anchor[1],
                    dz = pts[i + 2] - anchor[2];
        nearest = std::min(nearest, std::sqrt(dx * dx + dy * dy + dz * dz));
        if (i + 5 < pts.size()) {
          const float ex = pts[i + 3] - pts[i], ey = pts[i + 4] - pts[i + 1],
                      ez = pts[i + 5] - pts[i + 2];
          const float g = std::sqrt(ex * ex + ey * ey + ez * ez);
          biggestGap = std::max(biggestGap, g);
          gapSum += g; ++gapN;
        }
      }
      const float diag = std::sqrt((mx[0] - mn[0]) * (mx[0] - mn[0]) +
                                   (mx[1] - mn[1]) * (mx[1] - mn[1]) +
                                   (mx[2] - mn[2]) * (mx[2] - mn[2]));
      diags.push_back(diag);
      if (diag > worstDiag) { worstDiag = diag; worstIdx = kept; worstGap = biggestGap; }
      maxPointGap = std::max(maxPointGap, biggestGap);
      if (nearest < 200.0f) ++near200;
      ++kept;
    }
    std::sort(diags.begin(), diags.end());
    printf("    kept=%zu  within200m=%zu (%.0f%%)  medianDiag=%.1f m "
           "maxDiag=%.1f m (strip #%zu, worst point gap %.1f m)\n",
           kept, near200, kept ? 100.0 * near200 / kept : 0.0,
           diags.empty() ? 0.0f : diags[diags.size() / 2], worstDiag, worstIdx,
           worstGap);
    printf("    mean consecutive point spacing = %.2f m over %zu edges, "
           "max = %.1f m\n",
           gapN ? gapSum / gapN : 0.0, gapN, maxPointGap);
  }
  return 0;
}
