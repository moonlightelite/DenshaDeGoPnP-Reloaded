// probe_scenex.cpp — dump a scenery Tex archive's ALAR structure: the entry
// count, the entry ids, the first entries' ALTX/ALIG dims — to size the
// scenery-Tex-pair load implementation.
#include "../src/assets/alar.h"
#include "../src/assets/texture_mesh.h"
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <vector>

int main(int argc, char** argv) {
    const char* path = argc > 1 ? argv[1]
        : "$HOME/code/dgtyp3zzzz.tar/Data/Chu02_2TexD.aar";
    std::FILE* f = std::fopen(path, "rb");
    if (!f) { std::printf("no file\n"); return 1; }
    std::fseek(f, 0, SEEK_END);
    long fsz = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    std::vector<uint8_t> raw(static_cast<size_t>(fsz));
    if (std::fread(raw.data(), 1, raw.size(), f) != raw.size()) { std::fclose(f); return 1; }
    std::fclose(f);
    std::printf("%s: %ld bytes\n", path, fsz);

    std::vector<uint8_t> dec;
    try {
        dec = dgf::allzDecompress(raw.data(), raw.size());
    } catch (const std::exception& e) {
        std::printf("allz fail: %s\n", e.what()); return 1;
    }
    std::printf("decompressed: %zu bytes\n", dec.size());

    std::vector<dgf::ArchiveEntry> entries;
    try {
        entries = dgf::loadAlar(dec.data(), dec.size());
    } catch (const std::exception& e) {
        std::printf("alar fail: %s\n", e.what()); return 1;
    }
    std::printf("ALAR entries: %zu\n", entries.size());
    for (size_t i = 0; i < entries.size() && i < 12; ++i) {
        std::printf("  [%zu] id=0x%08x name=%s csize=%u\n", i, entries[i].id,
                    entries[i].name.c_str(), entries[i].compressedSize);
    }
    // the first entry's payload: the ALTX walk → the ALIG dims
    if (!entries.empty()) {
        std::vector<uint8_t> atx;
        try {
            atx = dgf::extractAlarEntry(dec.data(), dec.size(), entries[0]);
        } catch (const std::exception& e) {
            std::printf("extract fail: %s\n", e.what()); return 1;
        }
        std::printf("entry[0] payload: %zu bytes magic=%c%c%c%c\n",
                    atx.size(),
                    atx.size() > 3 ? atx[0] : '?', atx.size() > 3 ? atx[1] : '?',
                    atx.size() > 3 ? atx[2] : '?', atx.size() > 3 ? atx[3] : '?');
        auto children = dgf::walkAltxChildren(atx.data(), atx.size());
        std::printf("ALTX children: %zu\n", children.size());
        for (size_t c = 0; c < children.size() && c < 8; ++c) {
            dgf::AligEtc1Image img;
            if (dgf::parseAligEtc1Image(atx.data(), atx.size(),
                                        children[c].aligOffset, img)) {
                std::printf("  child %zu: ETC1 %dx%d mips=%d\n", c, img.width,
                            img.height, img.mipCount);
            } else {
                dgf::AligEtc1Image ec;
                if (dgf::parseAligEc1aImage(atx.data(), atx.size(),
                                            children[c].aligOffset, ec)) {
                    std::printf("  child %zu: EC1A %dx%d mips=%d\n", c, ec.width,
                                ec.height, ec.mipCount);
                } else {
                    std::printf("  child %zu: UNPARSEABLE\n", c);
                }
            }
        }
    }
    return 0;
}
