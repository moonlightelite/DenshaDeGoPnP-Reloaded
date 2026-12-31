// route_entry_probe.cpp — dump specific RouteTable entries + PointPack masks
// from a line map's map.dat (the route-walk branch diagnosis: the formation-id
// law reads the mask bit (formationId-1); a route whose selected link is -1
// freezes the walk). Usage: route_entry_probe <map.dat> <routeId> [routeId...]
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <set>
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
  if (argc < 3) { std::fprintf(stderr, "usage: %s <map.dat> <routeId>...\n", argv[0]); return 2; }
  const auto raw = readFile(argv[1]);
  auto us = allzHeaderCheck(raw.data(), raw.size());
  std::vector<uint8_t> dec = us > 0 ? allzDecompress(raw.data(), raw.size()) : raw;
  MapData md = parseMapData(parseDat(dec.data(), dec.size()));
  std::printf("routes=%zu pointPack=%zu\n", md.routeTable.count, md.pointPack.size());
  if (argc == 3 && std::string(argv[2]) == "__base") {
    const DatContainer& cc = parseDat(dec.data(), dec.size());
    auto e0 = cc.getEntryData(0);
    uint32_t w0;
    std::memcpy(&w0, e0.data(), 4);
    std::printf("entry0 first word (the base start route): %u\n", w0);
    return 0;
  }
  if (argc == 3 && std::string(argv[2]) == "__sel15") {
    // The sel-0x15 station markers: routeID + dist, ascending rail position.
    struct S { float pos; int route; float dist; };
    std::vector<S> stn;
    for (const auto& r : md.eventTable.entries) {
      if (r.routeID < 0) break;
      if (r.selector != 0x15) continue;
      // railPositionAt without the binding: approximate by routeID ordering
      stn.push_back({(float)r.routeID, r.routeID, r.dist});
    }
    std::sort(stn.begin(), stn.end(), [](const S& a, const S& b){ return a.route < b.route; });
    for (size_t i = 0; i < stn.size() && i < 40; ++i)
      std::printf("sel15[%zu]: r%d d%.2f\n", i, stn[i].route, stn[i].dist);
    std::printf("sel15 count: %zu\n", stn.size());
    return 0;
  }
  if (argc == 3 && std::string(argv[2]) == "__entries") {
    const DatContainer& cc = parseDat(dec.data(), dec.size());
    std::printf("entryCount=%u\n", cc.entryCount);
    for (uint32_t i = 0; i < cc.entryCount; ++i) {
      auto e = cc.getEntryData(i);
      std::printf("  entry %u: %zu bytes%s\n", i, e.size(),
                  e.size() % 8 == 0 ? " (mult-8)" : "");
    }
    return 0;
  }
  if (argc >= 4 && std::string(argv[2]) == "__rawpp") {
    // __rawpp <first> <last>: the raw entry-4 words (each record 8 bytes:
    // +0 and +4) — the +1 size vs the routes suggests a header record.
    const DatContainer& cc = parseDat(dec.data(), dec.size());
    std::vector<uint8_t> e4;
    for (uint32_t i = 0; i < cc.entryCount; ++i) {
      if (i == 4) { e4 = cc.getEntryData(i); break; }
    }
    int first = std::atoi(argv[3]);
    int last = argc > 4 ? std::atoi(argv[4]) : first;
    for (int r = first; r <= last; ++r) {
      size_t off = static_cast<size_t>(r) * 8;
      if (off + 8 > e4.size()) break;
      uint32_t w0, w1;
      std::memcpy(&w0, e4.data() + off, 4);
      std::memcpy(&w1, e4.data() + off + 4, 4);
      std::printf("raw[%d] +0=0x%08x +4=0x%08x\n", r, w0, w1);
    }
    return 0;
  }
  if (argc == 5 && std::string(argv[2]) == "__walk") {
    // __walk <startRoute> <cp>: hop with the mask-bit law until a dead end.
    int r = std::atoi(argv[3]);
    int cp = std::atoi(argv[4]);
    int hops = 0;
    while (r >= 0 && static_cast<size_t>(r) < md.routeTable.count && hops < 200) {
      const RouteTableEntry& e = md.routeTable.entries[static_cast<size_t>(r)];
      const uint32_t fm = static_cast<size_t>(r) < md.pointPack.size()
                              ? md.pointPack[static_cast<size_t>(r)].forwardBranchMask : 0;
      int branch = 0;
      if (cp != 0) {
        const unsigned shift = static_cast<unsigned>(cp - 1) & 31u;
        branch = ((fm >> shift) & 1u) != 0u ? 0 : 1;
      }
      const int next = branch == 0 ? e.forwardLinkAlt0 : e.forwardLinkAlt1;
      std::printf("r%d len=%.1f mask=0x%02x cp=%d -> branch%d = %d\n",
                  r, (e.pointCount - 1) * 1.25f, fm, cp, branch, next);
      if (next < 0) { std::printf("DEAD END at r%d (branch %d)\n", r, branch); break; }
      r = next;
      ++hops;
    }
    return 0;
  }
  if (argc >= 4 && std::string(argv[2]) == "__basewalk") {
    // __basewalk <bank> [route...]: the walk from the base start route with the _CurrentPoint bank (the law of trEvInitMainEventTable's
    // walk, 0x1c1adc): cumulative route-graph metres at the start of every hop; a hop with both forward links -1 ends the walk. The listed
    // routes are flagged (where they sit on the walk, or "off the walk").
    const int bank = std::atoi(argv[3]);
    std::set<int> mark;
    for (int i = 4; i < argc; ++i) mark.insert(std::atoi(argv[i]));
    std::vector<char> seen(md.routeTable.count, 0);
    int r = md.routeTable.baseStartRoute, hop = 0;
    float cum = 0.0f;
    while (r >= 0 && static_cast<size_t>(r) < md.routeTable.count && !seen[static_cast<size_t>(r)]) {
      seen[static_cast<size_t>(r)] = 1;
      const RouteTableEntry& e = md.routeTable.entries[static_cast<size_t>(r)];
      int sel = 0;
      if (bank != 0) sel = ((md.pointPack[static_cast<size_t>(r)].forwardBranchMask >> ((bank - 1) & 0xff)) ^ 1u) & 1u;
      const int next = sel ? e.forwardLinkAlt1 : e.forwardLinkAlt0;
      const float len = (e.pointCount - 1) * 1.25f + (sel ? e.cantDivB : e.cantDivA);
      if (mark.count(r) || next < 0) std::printf("hop %3d r%-4d at %9.2f m len %7.2f -> %d%s\n", hop, r, cum, len, next, next < 0 ? "  (dead end)" : "");
      cum += len;
      r = next;
      ++hop;
    }
    std::printf("walk: %d hops, %.2f m, ended at %d%s\n", hop, cum, r, (r >= 0 && static_cast<size_t>(r) < md.routeTable.count && seen[static_cast<size_t>(r)]) ? " (loop back)" : "");
    for (int m : mark)
      if (m >= 0 && static_cast<size_t>(m) < seen.size() && !seen[static_cast<size_t>(m)]) std::printf("r%d: off the walk\n", m);
    return 0;
  }
  if (argc == 3 && std::string(argv[2]) == "__masks") {
    int nonstd = 0;
    for (size_t r = 0; r < md.routeTable.count && r < md.pointPack.size(); ++r) {
      const uint32_t fm = md.pointPack[r].forwardBranchMask;
      if (fm != 0x1f) {
        const RouteTableEntry& e = md.routeTable.entries[r];
        if (e.forwardLinkAlt0 >= 0 && e.forwardLinkAlt1 >= 0)
          ++nonstd;
        std::printf("r%zu mask=0x%08x alt0=%d alt1=%d%s\n", r, fm,
                    e.forwardLinkAlt0, e.forwardLinkAlt1,
                    (e.forwardLinkAlt0 >= 0 && e.forwardLinkAlt1 >= 0) ? "" : " (single)");
      }
    }
    std::printf("non-0x1f masks: %d (dual-link)\n", nonstd);
    return 0;
  }
  for (int i = 2; i < argc; ++i) {
    const int id = std::atoi(argv[i]);
    if (id < 0 || static_cast<size_t>(id) >= md.routeTable.count) { std::printf("r%d: out of range\n", id); continue; }
    const RouteTableEntry& e = md.routeTable.entries[static_cast<size_t>(id)];
    const uint32_t fm = static_cast<size_t>(id) < md.pointPack.size()
                            ? md.pointPack[static_cast<size_t>(id)].forwardBranchMask : 0xDEAD;
    const uint32_t bm = static_cast<size_t>(id) < md.pointPack.size()
                            ? md.pointPack[static_cast<size_t>(id)].backwardBranchMask : 0xDEAD;
    std::printf("r%d: len=%.1f alt0=%d alt1=%d back0=%d back1=%d "
                "cantA=%.2f cantB=%.2f fwdMask=0x%08x bwdMask=0x%08x\n",
                id, (e.pointCount - 1) * 1.25f, e.forwardLinkAlt0, e.forwardLinkAlt1,
                e.backwardLinkAlt0, e.backwardLinkAlt1, e.cantDivA, e.cantDivB,
                fm, bm);
  }
  return 0;
}
