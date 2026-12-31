// aod_probe3.cpp — per-block header float census vs raw i16 extents.
#include <cstdio>
#include <cstring>
#include <cmath>
#include <fstream>
#include <iterator>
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
static float F(const std::vector<uint8_t>& b, size_t o) {
  float f=0; if (o+4<=b.size()) std::memcpy(&f,b.data()+o,4); return f;
}

int main(int argc, char** argv) {
  std::string path = argc > 1 ? argv[1]
                              : "$HOME/code/dgtyp3zzzz.tar/Data/Yam15_1.aar";
  int wantSlot = argc > 2 ? atoi(argv[2]) : 0;
  auto raw = readFile(path);
  auto entries = loadAlar(raw.data(), raw.size());
  printf("%-24s %-4s | hdr floats @0x20 0x24 0x28 0x2c        | raw i16 min/max per axis\n","part","blk");
  for (auto& e : entries) {
    int slot=-1; std::string part;
    if (!parseTrainCarAmsName(e.name, slot, part)) continue;
    if (slot != wantSlot) continue;
    std::vector<uint8_t> payload;
    try { payload = extractAlarEntry(raw.data(), raw.size(), e); } catch(...) { continue; }
    if (payload.size()<4 || std::memcmp(payload.data(),"ALMS",4)!=0) continue;
    AmsResource res;
    try { res = parseAmsResource(payload.data(), payload.size()); } catch(...) { continue; }
    for (size_t bi=0; bi<res.blocks.size(); ++bi) {
      const auto& b = res.blocks[bi].raw;
      uint32_t w0=0,w1=0; if (b.size()<0x40) continue;
      std::memcpy(&w0,b.data()+0x30,4); std::memcpy(&w1,b.data()+0x34,4);
      uint32_t voff=w0&0xfffff, ioff=w1&0xfffff;
      if ((w0>>20)!=0x0d0 || ioff<=voff || ioff>b.size()) continue;
      int n=(ioff-voff)/13;
      int32_t mn[3]={1<<30,1<<30,1<<30}, mx[3]={-(1<<30),-(1<<30),-(1<<30)};
      for (int v=0;v<n;++v){ for(int a=0;a<3;++a){ int16_t c; std::memcpy(&c,b.data()+voff+13*v+2*a,2);
        if(c<mn[a])mn[a]=c; if(c>mx[a])mx[a]=c; } }
      printf("%-24s %-4zu | %10.5f %10.5f %10.5f %10.5f | n=%4d x[%7d,%6d] y[%7d,%6d] z[%7d,%6d]\n",
             part.c_str(), bi, F(b,0x20),F(b,0x24),F(b,0x28),F(b,0x2c), n,
             mn[0],mx[0],mn[1],mx[1],mn[2],mx[2]);
    }
  }
  return 0;
}
