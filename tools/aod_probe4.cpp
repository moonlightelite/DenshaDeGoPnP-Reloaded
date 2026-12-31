// aod_probe4.cpp — ALOD ParentNodeID/MeshID census + AMS position-attribute
// shift census (ALAmsMeshBlockV9Imp::CreateWork: shift = blockHeader[6] >> 4).
#include <cstdio>
#include <cstring>
#include <cmath>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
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
  bool verbose = argc > 2;
  std::vector<std::string> files;
  if (argc > 1 && std::string(argv[1]) != "ALL") files.push_back(argv[1]);
  else if (argc > 1) {
    FILE* fp = popen("ls $HOME/code/dgtyp3zzzz.tar/Data/*.aar", "r");
    char buf[512];
    while (fp && fgets(buf, sizeof buf, fp)) {
      std::string s(buf); while (!s.empty() && (s.back()=='\n'||s.back()=='\r')) s.pop_back();
      if (s.find("Tex") != std::string::npos) continue;
      files.push_back(s);
    }
    if (fp) pclose(fp);
  } else files.push_back("$HOME/code/dgtyp3zzzz.tar/Data/Yam15_1.aar");

  // global tallies
  std::map<uint32_t,int> parentIds;      // ALOD ParentNodeID values
  std::map<size_t,int> aodSizes;
  std::map<int,int> posShift, posFmt, uvShift, uvFmt, nrmShift, nrmFmt;
  int aodTotal=0, blockTotal=0;

  for (auto& path : files) {
    auto raw = readFile(path);
    if (raw.empty()) { printf("MISSING %s\n", path.c_str()); continue; }
    std::vector<ArchiveEntry> entries;
    try { entries = loadAlar(raw.data(), raw.size()); } catch(...) { printf("bad %s\n",path.c_str()); continue; }
    for (auto& e : entries) {
      bool isAod = e.name.size()>4 && e.name.compare(e.name.size()-4,4,".aod")==0;
      if (isAod) {
        std::vector<uint8_t> p;
        try { p = extractAlarEntry(raw.data(), raw.size(), e); } catch(...) { continue; }
        ++aodTotal; aodSizes[p.size()]++;
        // "ND  " chunk at 0x30 carries ParentNodeID; "MD  " at 0x3c carries MeshID
        for (size_t i=0;i+8<=p.size();++i) {
          if (std::memcmp(p.data()+i,"ND  ",4)==0) {
            uint32_t v; std::memcpy(&v,p.data()+i+4,4); parentIds[v]++;
            if (verbose) printf("  %-32s ParentNodeID=%u\n", e.name.c_str(), v);
            break;
          }
        }
        continue;
      }
      int slot=-1; std::string part;
      if (!parseTrainCarAmsName(e.name, slot, part)) continue;
      std::vector<uint8_t> payload;
      try { payload = extractAlarEntry(raw.data(), raw.size(), e); } catch(...) { continue; }
      if (payload.size()<4 || std::memcmp(payload.data(),"ALMS",4)!=0) continue;
      AmsResource res;
      try { res = parseAmsResource(payload.data(), payload.size()); } catch(...) { continue; }
      for (auto& blk : res.blocks) {
        const auto& b = blk.raw;
        if (b.size() < 0x20) continue;
        ++blockTotal;
        posShift[b[6]>>4]++;  posFmt[b[7]&0xf]++;
        nrmShift[b[10]>>4]++; nrmFmt[b[11]&0xf]++;
        uvShift[b[18]>>4]++;  uvFmt[b[19]&0xf]++;
      }
    }
  }
  auto dump=[&](const char*n, std::map<int,int>&m){ printf("%-10s:",n); for(auto&kv:m) printf(" %d:%d",kv.first,kv.second); printf("\n"); };
  printf("aod=%d blocks=%d\n", aodTotal, blockTotal);
  printf("aod sizes:"); for(auto&kv:aodSizes) printf(" %zu:%d",kv.first,kv.second); printf("\n");
  printf("ParentNodeID:"); for(auto&kv:parentIds) printf(" %u:%d",kv.first,kv.second); printf("\n");
  dump("posShift",posShift); dump("posFmt",posFmt);
  dump("nrmShift",nrmShift); dump("nrmFmt",nrmFmt);
  dump("uvShift",uvShift);   dump("uvFmt",uvFmt);
  return 0;
}
