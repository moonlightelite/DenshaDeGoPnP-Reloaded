#include <cstdio>
#include <fstream>
#include <vector>
#include <cstring>
#include "assets/alar.h"
#include "assets/texture_mesh.h"
using namespace dgf;
int main(){
  std::ifstream f("$HOME/code/dgtyp3zzzz.tar/Data/JoinModel.aar", std::ios::binary);
  std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  auto entries = loadAlar(raw.data(), raw.size());
  int shown = 0;
  for (auto& e : entries) {
    if (e.name.find("cbs02a_0") == std::string::npos) continue;
    auto payload = extractAlarEntry(raw.data(), raw.size(), e);
    auto res = parseAmsResource(payload.data(), payload.size());
    printf("entry %s size=%zu blocks=%zu\n", e.name.c_str(), payload.size(), res.blocks.size());
    for (auto& blk : res.blocks) {
      auto b = blk.raw;
      uint32_t w0=0,w1=0,w2=0,w3=0;
      if (b.size() >= 0x40) { std::memcpy(&w0, b.data()+0x30, 4); std::memcpy(&w1, b.data()+0x34, 4);
                              std::memcpy(&w2, b.data()+0x38, 4); std::memcpy(&w3, b.data()+0x3c, 4); }
      printf(" blk size=%zu tags: %08x %08x | %08x %08x | %08x %08x\n", b.size(),
             w0,w1,w2,w3,w3? ([](uint32_t a,uint32_t d){ (void)a; return d; }(w3, w3)) : w3, w3);
    }
    if (++shown >= 6) break;
  }
  // dump one car block bytes at +0x4c
  for (auto& e : entries) {
    if (e.name.find("cbs02a_0") == std::string::npos) continue;
    auto payload = extractAlarEntry(raw.data(), raw.size(), e);
    auto res = parseAmsResource(payload.data(), payload.size());
    if (res.blocks.empty()) continue;
    auto& b = res.blocks[0].raw;
    const unsigned char* p = b.data() + 0x4c;
    printf("first 64 bytes at +0x4c:\n");
    for (int i = 0; i < 64; ++i) printf("%02x%c", p[i], (i%16==15)?'\n':' ');
    break;
  }
  return 0;
}
