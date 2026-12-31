// dump_modelwork.cpp — one-shot: parse yamanotea_d/map.dat entry[2] (ModelWork),
// dump the nested DAT layout + first model's raw bytes, to pin down the TDB
// rail-model format for the rail-path port. Not a test; a research tool.
#include "../src/assets/map_data.h"
#include "../src/assets/dat_loader.h"
#include "../src/assets/allz.h"
#include <cstdio>
#include <cstdint>
#include <vector>
#include <fstream>
using namespace dgf;

int main() {
    const char* paths[] = {
        "Data/cddata/mapdata/yamanotea_d/map.dat",
        "dgtyp3zzzz.tar/Data/cddata/mapdata/yamanotea_d/map.dat",
    };
    std::vector<uint8_t> raw;
    const char* found = nullptr;
    for (const char* p : paths) {
        std::ifstream f(p, std::ios::binary);
        if (f) { raw.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()); found = p; break; }
    }
    if (raw.empty()) { printf("could not find map.dat\n"); return 1; }
    printf("read %s (%zu bytes)\n", found, raw.size());

    auto decompressed = allzDecompress(raw.data(), raw.size());
    if (decompressed.empty()) { printf("ALLZ decompress failed\n"); return 1; }
    printf("decompressed %zu bytes\n", decompressed.size());

    auto container = parseDat(decompressed.data(), decompressed.size());
    printf("outer DAT entryCount=%u\n", container.entryCount);

    // entry[2] = ModelWork
    if (!container.isNestedDat(2)) { printf("entry[2] not a nested DAT\n"); return 1; }
    auto mwData = container.getEntryData(2);
    printf("ModelWork raw size=%zu, head=%02x %02x %02x %02x\n",
           mwData.size(), mwData[0], mwData[1], mwData[2], mwData[3]);
    auto mw = parseDat(mwData.data(), mwData.size());
    printf("ModelWork DAT entryCount=%u\n", mw.entryCount);

    // Dump each entry's head + size; flag nested DATs
    for (uint32_t i = 0; i < mw.entryCount && i < 64; ++i) {
        auto ed = mw.getEntryData(i);
        printf("  mw[%u]: size=%zu head=", i, ed.size());
        for (size_t k = 0; k < ed.size() && k < 16; ++k) printf("%02x ", ed[k]);
        printf("| nestedDat=%d\n", (int)mw.isNestedDat(i));
    }

    // Dump the display-list region for several models to cross-check the format
    const uint32_t idxs[] = {0u, 1u, 4u, 8u, 36u};
    for (uint32_t mi : idxs) {
        if (mi >= mw.entryCount) break;
        auto m0 = mw.getEntryData(mi);
        const uint32_t* passTable = reinterpret_cast<const uint32_t*>(m0.data()) + 2;
        uint32_t ptr = passTable[0]; uint32_t size = passTable[1];
        const uint8_t* p = m0.data() + ptr;
        uint32_t header = (p[1]*6u + 0x11u) & 0xff0u;
        if ((p[0] & 1u) == 0u) header += 0x80u;
        const uint8_t* dl = p + header;
        printf("\n=== model[%u] size=%zu pass[0]=(%u,%u) hdr=0x%x dl at 0x%x ===\n",
               mi, m0.size(), ptr, size, header, (unsigned)(dl - m0.data()));
        // header words (first 8) then the vertex region start
        printf("  hdr: ");
        for (int k = 0; k < 8; ++k) printf("%02x ", p[k]);
        printf("\n");
        for (size_t off = 0; dl + off < m0.data() + m0.size() && off < 128; off += 16) {
            printf("  dl+%03zx: ", off);
            for (size_t k = 0; k < 16 && dl + off + k < m0.data() + m0.size(); ++k) printf("%02x ", dl[off+k]);
            printf("\n");
        }
    }
    return 0;
}
