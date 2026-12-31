// wall_quad_probe.cpp — 2026-08-12p: emit the EXACT quads gl_renderer.h's
// sight-wall pass builds, at real Yamanote poses, and measure how close they
// come to the camera and how much screen they cover.
//
// The strip PATHS were already measured sane (tools/wall_strip_probe.cpp:
// uniform 10.0 m point spacing, 20-50 m AABB diagonals, no garbage records),
// so the oversize wedge must come from the EMITTER, not the decode. The
// emitter currently mirrors every segment to BOTH flanks at
// +/-(kTrackHalfWidth + 3.0) of the wall's OWN authored path — an invention
// with no counterpart in trRilRendWall2 @0x00206b0c, which places ONE model
// per segment at the record position with a purely ALONG-PATH (0,0,5) offset.
#include <algorithm>
#include <cmath>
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
#include "render/scene_camera.h"
using namespace dgf;

static constexpr float kTrackHalfWidth = 1.435f;

static std::vector<uint8_t> readFile(const std::string& p) {
  std::ifstream f(p, std::ios::binary);
  return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)),
                              std::istreambuf_iterator<char>());
}

struct Pack { std::string name; int32_t start = 0, end = 0; AreaPackData data; };

// gl_renderer.h's current emitter, verbatim, parameterised on the lateral
// offset so the fix can be A/B'd headlessly. off < 0 selects the
// Ghidra-faithful single-wall-on-path mode.
static void emitQuads(const std::vector<float>& pts, float height, float off,
                      std::vector<float>* out) {
  for (size_t i = 0; i + 3 < pts.size(); i += 3) {
    const float dx = pts[i + 3] - pts[i];
    const float dz = pts[i + 5] - pts[i + 2];
    const float hl = std::sqrt(dx * dx + dz * dz);
    if (hl < 1e-4f) continue;
    const float sx = -dz / hl, sz = dx / hl;
    const int sides = (off < 0.0f) ? 1 : 2;
    for (int sidei = 0; sidei < sides; ++sidei) {
      const float s = (off < 0.0f) ? 0.0f : (sidei ? off : -off);
      const float ax = pts[i] + sx * s, az = pts[i + 2] + sz * s;
      const float ay = pts[i + 1];
      const float bx = pts[i + 3] + sx * s, bz = pts[i + 5] + sz * s;
      const float by = pts[i + 4];
      const float q[18] = { ax, ay, az, bx, by, bz, bx, by + height, bz,
                            ax, ay, az, bx, by + height, bz,
                            ax, ay + height, az };
      for (float v : q) out->push_back(v);
    }
  }
}

int main(int argc, char** argv) {
  const std::string dataDir =
      argc > 1 ? argv[1] : "$HOME/code/dgtyp3zzzz.tar/Data";
  const float off = argc > 2 ? static_cast<float>(std::atof(argv[2]))
                             : (kTrackHalfWidth + 3.0f);
  const std::string routeDir = dataDir + "/cddata/mapdata/yamanotea_d";
  auto mraw = readFile(routeDir + "/map.dat");
  auto mdec = allzDecompress(mraw.data(), mraw.size());
  MapData lineMap = parseMapData(parseDat(mdec.data(), mdec.size()));

  std::vector<Pack> packs;
  std::vector<std::string> paths;
  for (auto& e : std::filesystem::directory_iterator(routeDir)) {
    std::string n = e.path().filename().string();
    if (n.rfind("areapac", 0) == 0 && e.path().extension() == ".dat")
      paths.push_back(e.path().string());
  }
  std::sort(paths.begin(), paths.end());
  for (auto& p : paths) {
    auto raw = readFile(p);
    if (allzHeaderCheck(raw.data(), raw.size()) <= 0) continue;
    auto dec = allzDecompress(raw.data(), raw.size());
    Pack pk;
    pk.name = std::filesystem::path(p).filename().string();
    pk.data = parseAreaPack(parseDat(dec.data(), dec.size()));
    pk.start = pk.data.railStart;
    pk.end = pk.start + static_cast<int32_t>(pk.data.railTable.count);
    packs.push_back(std::move(pk));
  }
  std::sort(packs.begin(), packs.end(),
            [](const Pack& a, const Pack& b) { return a.start < b.start; });
  const int32_t loopRails = packs.back().end;

  printf("lateral offset mode: %s\n",
         off < 0.0f ? "NONE (single wall on authored path, Ghidra-faithful)"
                    : "MIRRORED both flanks");
  const float aspect = 1280.0f / 720.0f;
  // Poses are given as GLOBAL rails. A Yamanote dia-1 run starts at rail
  // 3168, so a "4500 m" run distance is global rail
  // 3168 + 4500/1.25 = 6768 — NOT 3600. Probing by run metres alone would
  // describe a different place than the screenshots.
  for (int32_t rail : { 3168 + 3200, 3168 + 3600, 3168 + 4160 }) {
    const float meters = (rail - 3168) * 1.25f;
    rail %= loopRails;
    const Pack* active = nullptr;
    for (const auto& p : packs)
      if (rail >= p.start && rail < p.end) active = &p;
    if (!active) { printf("m=%.0f: no window\n", meters); continue; }

    AreaRouteBinding binding;
    binding.lineMap = &lineMap;
    binding.activeArea = &active->data;
    RoutePosition rp = routePositionAtChainMeters(lineMap, meters);
    float pos[3], ah[3];
    if (!binding.samplePosition(rp.routeId, rp.dist, pos) ||
        !binding.samplePosition(rp.routeId, rp.dist + 5.0f, ah)) {
      const size_t idx = static_cast<size_t>(rail - active->start);
      if (idx + 5 >= active->data.railTable.entries.size()) continue;
      const auto& h = active->data.railTable.entries[idx];
      const auto& a = active->data.railTable.entries[idx + 4];
      pos[0] = h.x; pos[1] = h.y; pos[2] = h.z;
      ah[0] = a.x; ah[1] = a.y; ah[2] = a.z;
    }
    const SceneCameraPose cam = sceneCameraPose(SceneViewKind::Cockpit, /*cockpitType=*/0, pos, ah);
    const Mat4 mvp = sceneViewProj(cam, aspect);

    // Rank + budget exactly as buildWallStripsFor does.
    // Cursor-recovery audit (advisor item 3): main.cpp recovers the
    // pack-local cursor by NEAREST RAIL RECORD to the anchor rather than
    // plumbing (globalRail - railStart). On a loop line with adjacent
    // parallel track a nearest-in-3D search could snap to the wrong stretch,
    // selecting a run far from the train. Compare the two here.
    const int plumbedCursor = rail - active->start;
    int railCursor = 0; { float best=1e30f;
      for (uint32_t i=0;i<active->data.railTable.count;++i){const auto&r=active->data.railTable.entries[i];
        float dx=r.x-pos[0],dy=r.y-pos[1],dz=r.z-pos[2];float d=dx*dx+dy*dy+dz*dz;
        if(d<best){best=d;railCursor=(int)i;}}}
    auto spans = std::getenv("WQP_FLAT")
        ? collectSightWallSpans(active->data)
        : collectSightWallSpansForRail(active->data, railCursor);
    printf("        cursor: nearest-record %d vs plumbed %d (delta %d "
           "records, %s)\n", railCursor, plumbedCursor,
           railCursor - plumbedCursor,
           std::abs(railCursor - plumbedCursor) <= 16 ? "SAME SLOT"
                                                      : "DIFFERENT SLOT");
    const uint32_t railCount = active->data.railTable.count;
    auto d2 = [&](const SightWallSpan& s) {
      const uint32_t u = static_cast<uint32_t>(s.startRecord);
      float q[3];
      if (u < railCount) {
        const auto& r = active->data.railTable.entries[u];
        q[0] = r.x; q[1] = r.y; q[2] = r.z;
      } else {
        const size_t si = u - railCount;
        const auto& sr = active->data.subRailTable.entries;
        if (si >= sr.size()) return 0.0f;
        q[0] = sr[si].x; q[1] = sr[si].y; q[2] = sr[si].z;
      }
      const float dx = q[0] - pos[0], dy = q[1] - pos[1], dz = q[2] - pos[2];
      return dx * dx + dy * dy + dz * dz;
    };
    std::stable_sort(spans.begin(), spans.end(),
                     [&](const SightWallSpan& a, const SightWallSpan& b) {
                       return d2(a) < d2(b);
                     });
    std::vector<float> quads;
    size_t kept = 0;
    for (const auto& sp : spans) {
      if (kept >= 256) break;
      std::vector<float> pts;
      appendWallSpanPath(active->data, sp, pts, 64);
      if (pts.size() < 6) continue;
      emitQuads(pts, sp.height, off, &quads);
      ++kept;
    }
    // Camera-relative measurements.
    float minD = 1e30f;
    int within3 = 0, within10 = 0, inFrustum = 0, total = 0;
    for (size_t i = 0; i + 2 < quads.size(); i += 3) {
      const float dx = quads[i] - cam.eye[0], dy = quads[i + 1] - cam.eye[1],
                  dz = quads[i + 2] - cam.eye[2];
      const float d = std::sqrt(dx * dx + dy * dy + dz * dz);
      minD = std::min(minD, d);
      if (d < 3.0f) ++within3;
      if (d < 10.0f) ++within10;
      if (pointInFrustum(mvp, quads[i], quads[i + 1], quads[i + 2]))
        ++inFrustum;
      ++total;
    }
    printf("m=%6.0f rail %5d pack %-14s strips=%3zu verts=%6d  "
           "nearest vert %6.2f m  <3m %5d  <10m %5d  inFrustum %5d (%.1f%%)\n",
           meters, rail, active->name.c_str(), kept, total, minD, within3,
           within10, inFrustum, total ? 100.0 * inFrustum / total : 0.0);

    // Vertical placement relative to the eye — a wall whose whole body sits
    // above the eye cannot be a trackside barrier.
    float yMin = 1e30f, yMax = -1e30f;
    int aboveEye = 0;
    for (size_t i = 0; i + 2 < quads.size(); i += 3) {
      const float dy = quads[i + 1] - cam.eye[1];
      yMin = std::min(yMin, dy); yMax = std::max(yMax, dy);
      if (dy > 0.0f) ++aboveEye;
    }
    printf("        eye y=%.2f | quad y-eye range [%.2f, %.2f]  "
           "aboveEye %d/%d (%.1f%%)\n",
           cam.eye[1], yMin, yMax, aboveEye, total,
           total ? 100.0 * aboveEye / total : 0.0);
    // Height-class histogram over the kept strips.
    int hh[8] = {0};
    size_t k2 = 0;
    for (const auto& sp : spans) {
      if (k2 >= 256) break;
      std::vector<float> pts;
      appendWallSpanPath(active->data, sp, pts, 64);
      if (pts.size() < 6) continue;
      int b = static_cast<int>(sp.height);
      hh[std::min(7, std::max(0, b))]++;
      ++k2;
    }
    printf("        height classes (m, floor):");
    for (int b = 0; b < 8; ++b) if (hh[b]) printf(" %d:%d", b, hh[b]);
    printf("\n");

    // Nearest 8 spans in detail: authored record y vs the track y here, the
    // lateral distance from the track centreline, and the wallType together
    // with the ORIGINAL's model index, ((wallType-2)>>1)+2 (trRilRendWall2
    // @0x00206b0c line 46), which is NOT the raw wallType the earlier
    // "model hop is degenerate" verdict indexed with.
    float fwd[3] = { ah[0] - pos[0], ah[1] - pos[1], ah[2] - pos[2] };
    vec3Normalize(fwd);
    float upv[3] = { 0.0f, 1.0f, 0.0f }, sidev[3];
    vec3Cross(fwd, upv, sidev); vec3Normalize(sidev);
    // How much of the 256-strip budget is spent on DUPLICATE spans? The
    // original walks SightPtrTable entry points and stops at the bit-15
    // terminator; collectSightWallSpans instead scans every row of both
    // sight tables, so directory rows that repeat a (start,count) pair are
    // emitted once each.
    {
      std::vector<std::pair<int32_t, int32_t>> seen;
      size_t k3 = 0;
      for (const auto& sp : spans) {
        if (k3 >= 256) break;
        std::vector<float> pts;
        appendWallSpanPath(active->data, sp, pts, 64);
        if (pts.size() < 6) continue;
        seen.push_back({sp.startRecord, sp.endRecord});
        ++k3;
      }
      auto uq = seen;
      std::sort(uq.begin(), uq.end());
      uq.erase(std::unique(uq.begin(), uq.end()), uq.end());
      printf("        budget 256 strips -> %zu DISTINCT spans (%.1f%% "
             "duplicates)\n",
             uq.size(), seen.empty() ? 0.0
                                     : 100.0 * (seen.size() - uq.size()) /
                                           seen.size());
      // Whole-pack duplicate rate, for the record.
      std::vector<std::pair<int32_t, int32_t>> all;
      for (const auto& sp : spans) all.push_back({sp.startRecord, sp.endRecord});
      std::sort(all.begin(), all.end());
      const size_t before = all.size();
      all.erase(std::unique(all.begin(), all.end()), all.end());
      printf("        whole pack: %zu spans -> %zu distinct (%.1f%% "
             "duplicates)\n",
             before, all.size(), 100.0 * (before - all.size()) / before);
    }
    printf("        nearest spans (track y=%.2f):\n", pos[1]);
    size_t shown = 0;
    for (const auto& sp : spans) {
      if (shown >= 8) break;
      std::vector<float> pts;
      appendWallSpanPath(active->data, sp, pts, 64);
      if (pts.size() < 6) continue;
      const float lat = (pts[0] - pos[0]) * sidev[0] +
                        (pts[2] - pos[2]) * sidev[2];
      const int modelIdx = ((static_cast<int>(sp.wallType) - 2) >> 1) + 2;
      printf("          rec %6d..%-6d type 0x%04x (modelIdx %5d) "
             "y=%8.2f (dy %+7.2f) lateral %+8.2f m  pts %zu\n",
             sp.startRecord, sp.endRecord, sp.wallType, modelIdx, pts[1],
             pts[1] - pos[1], lat, pts.size() / 3);
      ++shown;
    }
  }
  return 0;
}
