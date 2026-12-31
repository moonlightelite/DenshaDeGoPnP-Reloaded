// aod_probe.cpp — investigate the train `.aod` sub-object records and the
// per-part local-space question (bbox census per part group).
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>
#include "assets/alar.h"
#include "assets/texture_mesh.h"
#include "assets/train_model.h"
using namespace dgf;

static std::vector<uint8_t> readFile(const std::string& p) {
  std::ifstream f(p, std::ios::binary);
  return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)),
                              std::istreambuf_iterator<char>());
}

int main(int argc, char** argv) {
  std::string path = argc > 1 ? argv[1]
                              : "$HOME/code/dgtyp3zzzz.tar/Data/Yam15_1.aar";
  int wantSlot = argc > 2 ? atoi(argv[2]) : 0;
  auto raw = readFile(path);
  if (raw.empty()) { printf("no file %s\n", path.c_str()); return 1; }
  auto entries = loadAlar(raw.data(), raw.size());
  printf("== %s: %zu entries ==\n", path.c_str(), entries.size());

  int aodCount = 0, amsCount = 0;
  std::map<size_t, int> aodSizes;
  for (auto& e : entries) {
    if (e.name.size() > 4 && e.name.compare(e.name.size()-4,4,".aod")==0) {
      ++aodCount;
      auto p = extractAlarEntry(raw.data(), raw.size(), e);
      aodSizes[p.size()]++;
    } else if (e.name.size() > 4 && e.name.compare(e.name.size()-4,4,".ams")==0) ++amsCount;
  }
  printf("aod=%d ams=%d ; aod size histogram:", aodCount, amsCount);
  for (auto& kv : aodSizes) printf(" %zu:%d", kv.first, kv.second);
  printf("\n");

  // Dump the first few .aod payloads fully (hex) + float interpretation.
  int dumped = 0;
  for (auto& e : entries) {
    if (!(e.name.size() > 4 && e.name.compare(e.name.size()-4,4,".aod")==0)) continue;
    auto p = extractAlarEntry(raw.data(), raw.size(), e);
    printf("\n--- %s (%zu bytes, id=%u) ---\n", e.name.c_str(), p.size(), e.id);
    for (size_t i = 0; i < p.size(); i += 16) {
      printf("%04zx: ", i);
      for (size_t j = 0; j < 16; ++j) {
        if (i+j < p.size()) printf("%02x ", p[i+j]); else printf("   ");
      }
      printf(" |");
      for (size_t j = 0; j < 16 && i+j < p.size(); ++j) {
        unsigned char c = p[i+j];
        printf("%c", (c>=32&&c<127)?c:'.');
      }
      printf("|\n");
    }
    // float view
    printf("floats:");
    for (size_t i = 0; i + 4 <= p.size(); i += 4) {
      float f; std::memcpy(&f, p.data()+i, 4);
      if (f != 0.0f && (fabsf(f) < 1e-6f || fabsf(f) > 1e6f)) printf(" [%zx]--", i);
      else printf(" [%zx]%.4f", i, f);
    }
    printf("\n");
    if (++dumped >= 3) break;
  }

  // Per-part bbox census for the requested slot.
  printf("\n== bbox census slot S%02d (source axes x=lat y=up z=along) ==\n", wantSlot);
  for (auto& e : entries) {
    int slot=-1; std::string part;
    if (!parseTrainCarAmsName(e.name, slot, part)) continue;
    if (slot != wantSlot) continue;
    std::vector<uint8_t> payload;
    try { payload = extractAlarEntry(raw.data(), raw.size(), e); } catch(...) { continue; }
    if (payload.size()<4 || std::memcmp(payload.data(),"ALMS",4)!=0) continue;
    AmsResource res;
    try { res = parseAmsResource(payload.data(), payload.size()); } catch(...) { continue; }
    float mn[3]={1e9f,1e9f,1e9f}, mx[3]={-1e9f,-1e9f,-1e9f};
    int verts=0, blocks=0, tris=0;
    for (auto& b : res.blocks) {
      auto m = decodeAmsV10CarMesh(b.raw.data(), b.raw.size());
      if (m.vertexCount<=0) continue;
      ++blocks; verts += m.vertexCount; tris += m.indexCount;
      for (int v=0; v<m.vertexCount; ++v)
        for (int a=0;a<3;++a) {
          float c = m.xyz[3*v+a];
          if (c<mn[a]) mn[a]=c; if (c>mx[a]) mx[a]=c;
        }
    }
    if (!blocks) { printf("%-40s blocks=0\n", e.name.c_str()); continue; }
    printf("%-40s blk=%2d v=%5d si=%5d  x[%7.3f,%7.3f] y[%7.3f,%7.3f] z[%7.3f,%7.3f]\n",
           e.name.c_str(), blocks, verts, tris,
           mn[0],mx[0], mn[1],mx[1], mn[2],mx[2]);
  }
  return 0;
}
