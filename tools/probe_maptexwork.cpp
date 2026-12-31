// probe_maptexwork.cpp — dump the yamanoteb map.dat's _TextureWork DAT:
// the tile records' (offset, w, h, texID, id0e) + the per-record BYTE offsets,
// so the TDB texIdx (388/181/395/84/171/178) can be matched to either the
// record's texID or its byte/word offset. Builds against the repo headers.
#include "../src/assets/map_data.h"
#include "../src/assets/alar.h"
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <vector>
#include <string>

int main(int argc, char** argv) {
    const char* path = argc > 1 ? argv[1]
        : "$HOME/code/dgtyp3zzzz.tar/Data/cddata/mapdata/yamanoteb_d/map.dat";
    std::FILE* f = std::fopen(path, "rb");
    if (!f) { std::printf("no map.dat\n"); return 1; }
    std::fseek(f, 0, SEEK_END);
    long fsz = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    std::vector<uint8_t> raw(static_cast<size_t>(fsz));
    if (std::fread(raw.data(), 1, raw.size(), f) != raw.size()) { std::fclose(f); return 1; }
    std::fclose(f);

    // ALLZ wrapper (the same law as the impl: allzDecompress)
    std::vector<uint8_t> dat;
    try {
        dat = dgf::allzDecompress(raw.data(), raw.size());
    } catch (const std::exception& e) {
        std::printf("allz fail: %s\n", e.what()); return 1;
    }
    std::printf("map.dat decompressed: %zu bytes\n", dat.size());
    if (dat.size() < 8) return 1;
    uint32_t cnt = 0;
    std::memcpy(&cnt, dat.data() + 4, 4);
    std::printf("DAT entries: %u\n", cnt);
    // pairs at +8: (ptr u32, size u32) — the ptr = the file-relative offset?
    // In the shipped form the ptrs are runtime; offline we walk the raw
    // payload sequentially instead. Print the pair sizes as a sanity check.
    for (uint32_t i = 0; i < cnt && i < 24; ++i) {
        uint32_t p = 0, s = 0;
        std::memcpy(&p, dat.data() + 8 + i * 8, 4);
        std::memcpy(&s, dat.data() + 8 + i * 8 + 4, 4);
        std::printf("entry %u: ptr=0x%08x size=0x%x\n", i, p, s);
    }
    // Entry [1] = the _TextureWork tile DAT (the oki atlas build reads
    // container.getRawData(1)). Use the impl's DatContainer parse.
    try {
        dgf::DatContainer cont = dgf::parseDat(dat.data(), dat.size());
        for (uint32_t e = 0; e < cont.entryCount && e < 8; ++e) {
            auto raw1 = cont.getRawData(e);
            std::printf("getRawData(%u): %zu bytes, magic=%02x%02x%02x%02x\n",
                        e, raw1.size(),
                        raw1.size() > 3 ? raw1[0] : 0, raw1.size() > 3 ? raw1[1] : 0,
                        raw1.size() > 3 ? raw1[2] : 0, raw1.size() > 3 ? raw1[3] : 0);
            if (e == 1 && raw1.size() > 8 &&
                raw1[0] == 'D' && raw1[1] == 'A' && raw1[2] == 'T') {
                uint32_t icnt = 0;
                std::memcpy(&icnt, raw1.data() + 4, 4);
                std::printf("  nested TextureWork DAT: %u tiles\n", icnt);
                // walk the nested entries; print each tile's (offset, w, h, texID, id0e)
                size_t off = 0;  // approximate: walk the nested container's pairs
                dgf::DatContainer nested = dgf::parseDat(raw1.data(), raw1.size());
                size_t acc = 0;
                for (uint32_t t = 0; t < nested.entryCount; ++t) {
                    auto traw = nested.getRawData(t);
                    if (traw.size() < 16) continue;
                    uint16_t tw = 0, th = 0; int16_t tid = 0; uint16_t id0e = 0;
                    std::memcpy(&tw, traw.data() + 2, 2);
                    std::memcpy(&th, traw.data() + 4, 2);
                    std::memcpy(&tid, traw.data() + 6, 2);
                    std::memcpy(&id0e, traw.data() + 0x0e, 2);
                    std::printf("  tile %u: bytes=%zu accBytes=%zu accWords=%zu"
                                " w=%u h=%u texID=%d id0e=0x%04x\n",
                                t, traw.size(), acc, acc / 4, tw, th, tid, id0e);
                    acc += traw.size();
                }
            }
        }
    } catch (const std::exception& e) {
        std::printf("dat parse fail: %s\n", e.what()); return 1;
    }
    return 0;
}
