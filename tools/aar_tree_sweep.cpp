// aar_tree_sweep.cpp - decode EVERY *.aar / *.atx of a Data tree with the reimplementation's own loaders and count what fails.
// Used by the progressive aar integration tests (tools/pc_assets/aar/val_trees.py): a start frame loads only a handful of the
// 93 car archives and 186 atlases, this sweep reads all of them.
//   aar_tree_sweep DATA_DIR [-v] [ARCHIVE.aar ...]
// Per archive: the container (ALLZ wrapper + ALAR directory + extraction), per .ams entry the ALMS blocks through decodeAmsV10CarMesh
// (vertex count > 0, every index < vertex count, the position decode finite), per .atx entry the ALTX child -> ALIG ETC1 / EC1A mip 0
// decode, per .aod entry the ALOD magic and size.  One summary line per archive (counts of entries / ok / failed) and a TOTAL line;
// -v lists every failing entry.  Exit status 1 when anything failed.
#include "assets/alar.h"
#include "assets/texture_mesh.h"
#include "assets/file_slurp.h"
#include "assets/ams_oki.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <fstream>
#include <string>
#include <vector>

using namespace dgf;

namespace {
struct Count {
    long entries = 0, ams = 0, amsOk = 0, blocks = 0, blocksOk = 0, atx = 0, atxOk = 0, aod = 0, aodOk = 0, other = 0, containerFail = 0;
    void add(const Count& c) {
        entries += c.entries; ams += c.ams; amsOk += c.amsOk; blocks += c.blocks; blocksOk += c.blocksOk; atx += c.atx;
        atxOk += c.atxOk; aod += c.aod; aodOk += c.aodOk; other += c.other; containerFail += c.containerFail;
    }
    long failed() const { return (ams - amsOk) + (blocks - blocksOk) + (atx - atxOk) + (aod - aodOk) + containerFail; }
};

bool blockOk(const uint8_t* rec, size_t rsz) {
    const AmsCarMesh m = decodeAmsV10CarMesh(rec, rsz);
    if (m.vertexCount <= 0) return false;
    for (uint16_t i : m.strip) if (i >= m.vertexCount) return false;
    for (float v : m.xyz) if (!std::isfinite(v)) return false;
    return !m.strip.empty() && m.strip.size() % 3 == 0;
}

bool amsOk(const std::vector<uint8_t>& p, int& nblocks, int& nok) {
    nblocks = nok = 0;
    if (p.size() < 40 || std::memcmp(p.data(), "ALMS", 4) != 0) return false;
    uint32_t offs[16];
    const int nb = amsBlockOffsets(p.data(), p.size(), offs);
    for (int i = 0; i < nb; ++i) {
        const uint32_t o = offs[i];
        const size_t rs = (i + 1 < nb) ? (offs[i + 1] - o) : (p.size() - o);
        if (o == 0 || rs < 0x20 || o + rs > p.size()) { ++nblocks; continue; }
        ++nblocks;
        if (blockOk(p.data() + o, rs)) ++nok;
    }
    return nb > 0 && nok == nblocks;
}

bool atxOk(const std::vector<uint8_t>& p, std::string& why) {
    const auto children = walkAltxChildren(p.data(), p.size());
    if (children.empty()) { why = "no ALTX child"; return false; }
    for (const auto& c : children) {
        AligEtc1Image img;
        if (c.aligOffset + 12 > p.size()) { why = "ALIG offset"; return false; }
        const bool ec1a = std::memcmp(p.data() + c.aligOffset + 8, "EC1A", 4) == 0;
        const bool etc1 = std::memcmp(p.data() + c.aligOffset + 8, "ETC1", 4) == 0;
        const bool bgra = std::memcmp(p.data() + c.aligOffset + 8, "BGRA", 4) == 0;
        if (ec1a) {
            if (!decodeAligEc1aMip0(p.data(), p.size(), c.aligOffset, img)) { why = "EC1A decode"; return false; }
        } else if (etc1) {
            if (!decodeAligEtc1Mip0(p.data(), p.size(), c.aligOffset, img)) { why = "ETC1 decode"; return false; }
        } else if (!bgra) { why = "unknown ALIG format"; return false; }
    }
    return true;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) { std::fprintf(stderr, "usage: aar_tree_sweep DATA_DIR [-v] [ARCHIVE.aar ...]\n"); return 2; }
    const std::string dir = argv[1];
    bool verbose = false;
    std::vector<std::string> names;
    for (int a = 2; a < argc; ++a) {
        if (std::string(argv[a]) == "-v") verbose = true; else names.push_back(argv[a]);
    }
    if (names.empty()) {
        DIR* d = opendir(dir.c_str());
        if (!d) { std::fprintf(stderr, "cannot open %s\n", dir.c_str()); return 2; }
        while (dirent* e = readdir(d)) {
            const std::string n = e->d_name;
            if (n.size() > 4 && (n.compare(n.size() - 4, 4, ".aar") == 0)) names.push_back(n);
        }
        closedir(d);
        std::sort(names.begin(), names.end());
    }
    Count total;
    long fails = 0;
    for (const std::string& name : names) {
        Count c;
        std::ifstream f(dir + "/" + name, std::ios::binary);
        if (!f) { std::printf("%-28s cannot open\n", name.c_str()); ++total.containerFail; continue; }
        std::vector<uint8_t> raw = slurp(f);
        std::vector<ArchiveEntry> entries;
        try {
            if (allzHeaderCheck(raw.data(), raw.size()) > 0) raw = allzDecompress(raw.data(), raw.size());
            entries = loadAlar(raw.data(), raw.size());
        } catch (...) { entries.clear(); }
        if (entries.empty()) { c.containerFail = 1; if (verbose) std::printf("  %s: container does not load\n", name.c_str()); }
        for (const auto& e : entries) {
            ++c.entries;
            std::vector<uint8_t> p;
            try { p = extractAlarEntry(raw.data(), raw.size(), e); } catch (...) { p.clear(); }
            const uint32_t type = e.id >> 24;
            if (type == 0x44) {
                ++c.ams;
                int nb = 0, nok = 0;
                const bool ok = amsOk(p, nb, nok);
                c.blocks += nb; c.blocksOk += nok;
                if (ok) ++c.amsOk; else if (verbose) std::printf("  %s: %s (id 0x%08x) ams fails (%d/%d blocks)\n", name.c_str(), e.name.c_str(), e.id, nok, nb);
            } else if (type == 0x40) {
                ++c.atx;
                std::string why;
                if (!p.empty() && atxOk(p, why)) ++c.atxOk; else if (verbose) std::printf("  %s: %s (id 0x%08x) atx fails: %s\n", name.c_str(), e.name.c_str(), e.id, why.c_str());
            } else if (type == 0x43) {
                ++c.aod;
                if (p.size() >= 20 && std::memcmp(p.data(), "ALOD", 4) == 0) ++c.aodOk; else if (verbose) std::printf("  %s: %s (id 0x%08x) aod fails\n", name.c_str(), e.name.c_str(), e.id);
            } else {
                ++c.other;
            }
        }
        std::printf("%-28s entries %5ld  ams %5ld/%-5ld blocks %5ld/%-5ld atx %3ld/%-3ld aod %5ld/%-5ld%s\n", name.c_str(), c.entries, c.amsOk,
                    c.ams, c.blocksOk, c.blocks, c.atxOk, c.atx, c.aodOk, c.aod, c.containerFail ? "  CONTAINER FAIL" : "");
        if (c.failed()) ++fails;
        total.add(c);
    }
    std::printf("TOTAL archives %zu entries %ld ams %ld/%ld blocks %ld/%ld atx %ld/%ld aod %ld/%ld container-fail %ld; archives with failures: %ld\n",
                names.size(), total.entries, total.amsOk, total.ams, total.blocksOk, total.blocks, total.atxOk, total.atx, total.aodOk, total.aod,
                total.containerFail, fails);
    return fails ? 1 : 0;
}
