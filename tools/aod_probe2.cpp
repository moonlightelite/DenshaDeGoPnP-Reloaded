// aod_probe2.cpp — AMS block header census for train sub-object parts.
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

int main(int argc, char** argv) {
  std::string path = argc > 1 ? argv[1]
                              : "$HOME/code/dgtyp3zzzz.tar/Data/Yam15_1.aar";
  int wantSlot = argc > 2 ? atoi(argv[2]) : 0;
  auto raw = readFile(path);
  auto entries = loadAlar(raw.data(), raw.size());
  for (auto& e : entries) {
    int slot=-1; std::string part;
    if (!parseTrainCarAmsName(e.name, slot, part)) continue;
    if (slot != wantSlot) continue;
    std::vector<uint8_t> payload;
    try { payload = extractAlarEntry(raw.data(), raw.size(), e); } catch(...) { continue; }
    if (payload.size()<4 || std::memcmp(payload.data(),"ALMS",4)!=0) continue;
    AmsResource res;
    try { res = parseAmsResource(payload.data(), payload.size()); } catch(...) { continue; }
    printf("\n### %s  payloadsz=%zu blocks=%zu\n", e.name.c_str(), payload.size(), res.blocks.size());
    for (size_t bi=0; bi<res.blocks.size(); ++bi) {
      const auto& b = res.blocks[bi].raw;
      printf("  block %zu size=%zu\n", bi, b.size());
      size_t hdr = b.size() < 0x60 ? b.size() : 0x60;
      for (size_t i=0;i<hdr;i+=16) {
        printf("   %04zx: ", i);
        for (size_t j=0;j<16 && i+j<hdr;++j) printf("%02x ", b[i+j]);
        printf("\n");
      }
      auto d = decodeAmsBlockStreamDescriptor(b.data(), b.size());
      printf("   desc: prim=%u flags=%02x posFmt=%u fmtA=%u/%u fmtB=%u/%u fmtC=%u/%u fmtD=%u/%u fmtE=%u/%u uvch=%u tableLen=%u strides=%u,%u,%u,%u,%u,%u hdrsz=%zu\n",
             d.primitive,d.flags,d.posFormat,d.fmtA,d.cntA,d.fmtB,d.cntB,d.fmtC,d.cntC,
             d.fmtD,d.cntD,d.fmtE,d.cntE,d.uvChannels,d.tableLen,
             d.stride[0],d.stride[1],d.stride[2],d.stride[3],d.stride[4],d.stride[5], d.streamHeaderSize);
      uint32_t w0=0,w1=0; if (b.size()>=0x38){std::memcpy(&w0,b.data()+0x30,4);std::memcpy(&w1,b.data()+0x34,4);}
      uint32_t voff=w0&0xfffff, ioff=w1&0xfffff;
      printf("   tags w0=%08x w1=%08x voff=%u ioff=%u span=%u  n13=%u\n",w0,w1,voff,ioff,ioff-voff,(ioff-voff)/13);
      // dump raw vertex records
      auto m = decodeAmsV10CarMesh(b.data(), b.size());
      int show = m.vertexCount < 8 ? m.vertexCount : 8;
      for (int v=0; v<show; ++v) {
        const uint8_t* r = b.data()+voff+13*v;
        printf("   v%02d raw:", v);
        for (int k=0;k<13;++k) printf(" %02x", r[k]);
        int16_t x,y,z; std::memcpy(&x,r,2);std::memcpy(&y,r+2,2);std::memcpy(&z,r+4,2);
        uint16_t u,vv; std::memcpy(&u,r+9,2);std::memcpy(&vv,r+11,2);
        printf("  i16=(%6d,%6d,%6d) /4096=(%7.3f,%7.3f,%7.3f) uv=(%5u,%5u)\n",
               x,y,z, x/4096.0f,y/4096.0f,z/4096.0f, u,vv);
      }
    }
  }
  return 0;
}
