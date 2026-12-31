// ams_block_census.cpp - census of every ALMS mesh block of the given .aar archives, in the terms of the original's block class
// (ALAmsMeshBlockV9Imp::CreateWork 0x332fc0 / ALMeshBlockImp::GetPos 0x32fb8c ...: the per-attribute stream descriptor).
//   ams_block_census [-v] <Archive.aar>...
// Without -v: one summary line per block KIND (signature) with its count and whether decodeAmsV10CarMesh reads it.
// With -v: one line per block (archive, entry id, name, model version, block no, signature, record size).
// Block kind signature = model version class (V5 < 6, V6 6..8, V9 >= 9), flags, primitive, then per attribute group
// (pos / normal / colour / uv / blend / extra): format nibble, index mode, channel count, element stride byte.
#include "assets/alar.h"
#include "assets/texture_mesh.h"
#include "assets/file_slurp.h"
#include "assets/ams_oki.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <string>
#include <vector>

using namespace dgf;

namespace {
struct Group { int fmt = 0, idxMode = 0, ch = 0, shift = 0, stride = 0, idxStride = 0, firstWord = -1; };
struct Desc {
    int prim = 0, flags = 0, posFmtByte = 0, tableLen = 0, nwords = 0;
    Group pos, nrm, col, uv, blend, ext;
    uint32_t w[24] = {};
    int wcount = 0;
};
uint32_t rd32(const uint8_t* p) { uint32_t v; std::memcpy(&v, p, 4); return v; }
// ALAmsMeshBlockV9Imp::CreateWork 0x332fc0, line for line
Desc decodeDesc(const uint8_t* b, size_t size) {
    Desc d;
    d.prim = b[1]; d.flags = b[2]; d.posFmtByte = b[3];
    const int tl = b[0x1e] | (b[0x1f] << 8);
    d.tableLen = tl;
    const size_t base = tl ? static_cast<size_t>(tl) : ((d.flags & 1) ? 0x30 : 0x20);
    auto word = [&](int i) -> uint32_t {
        const size_t o = base + 4u * i;
        return o + 4 <= size ? rd32(b + o) : 0;
    };
    for (int i = 0; i < 24; ++i) d.w[i] = word(i);
    d.pos.fmt = b[7] & 0xf; d.pos.idxMode = b[7] >> 4; d.pos.ch = b[6] & 0xf; d.pos.shift = b[6] >> 4;
    d.pos.firstWord = 0;
    d.pos.stride = word(0) >> 24;
    int it = 1;
    if (d.pos.idxMode) { d.pos.idxStride = word(1) >> 24; it = d.pos.ch + 1; }
    auto grp = [&](Group& g, int fmt, int idxm, int ch, int shift) {
        g.fmt = fmt; g.idxMode = idxm; g.ch = ch; g.shift = shift;
        if (!fmt) return;
        g.firstWord = it;
        g.stride = word(it) >> 24;
        int nx = it + 1;
        if (idxm) { g.idxStride = word(it + 1) >> 24; nx = it + 1 + ch; }
        it = nx;
    };
    grp(d.nrm, b[0xb] & 0xf, b[0xb] >> 4, b[0xa] & 0xf, b[0xa] >> 4);
    grp(d.col, b[0xf] & 0xf, b[0xf] >> 4, b[0xe] & 0xf, b[0xe] >> 4);
    grp(d.uv, b[0x13] & 0xf, b[0x13] >> 4, b[0x12] & 0xf, b[0x12] >> 4);
    // blend group (0x16 / 0x17): driven by the hi nibble of 0x17
    {
        const int idxm = b[0x17] >> 4, ch = b[0x16] & 0xf;
        d.blend.idxMode = idxm; d.blend.ch = ch;
        if (idxm) { d.blend.firstWord = it; d.blend.stride = word(it) >> 24; it += ch; }
    }
    // extra group (0x1a / 0x1b)
    {
        const int fmt = b[0x1b] & 0xf, ch = b[0x1a] & 0xf;
        d.ext.fmt = fmt; d.ext.idxMode = b[0x1b] >> 4; d.ext.ch = ch;
        if (fmt) { d.ext.firstWord = it; d.ext.stride = word(it) >> 24; it += ch; }
    }
    d.nwords = it;
    return d;
}
std::string sig(int verClass, const Desc& d) {
    char buf[400];
    std::snprintf(buf, sizeof buf,
        "V%d fl=%02x prim=%d tl=%d | P f%d i%d c%d s%d st%d is%d | N f%d i%d c%d st%d is%d | C f%d i%d c%d st%d is%d | U f%d i%d c%d st%d is%d | B i%d c%d st%d | E f%d i%d c%d st%d",
        verClass, d.flags, d.prim, d.tableLen ? 1 : 0,
        d.pos.fmt, d.pos.idxMode, d.pos.ch, d.pos.shift, d.pos.stride, d.pos.idxStride,
        d.nrm.fmt, d.nrm.idxMode, d.nrm.ch, d.nrm.stride, d.nrm.idxStride,
        d.col.fmt, d.col.idxMode, d.col.ch, d.col.stride, d.col.idxStride,
        d.uv.fmt, d.uv.idxMode, d.uv.ch, d.uv.stride, d.uv.idxStride,
        d.blend.idxMode, d.blend.ch, d.blend.stride,
        d.ext.fmt, d.ext.idxMode, d.ext.ch, d.ext.stride);
    return buf;
}
}  // namespace

int main(int argc, char** argv) {
    bool verbose = false;
    std::map<std::string, long> kindCount, kindDecoded;
    std::map<std::string, std::string> kindExample;
    std::map<std::string, std::map<std::string, long>> kindByArchive;
    std::map<int, long> verHist, repeatHist;
    std::map<std::string, long> consistency;   // header counts against the stream geometry
    long nested = 0, models = 0, blocks = 0;
    for (int a = 1; a < argc; ++a) {
        if (std::string(argv[a]) == "-v") { verbose = true; continue; }
        std::ifstream f(argv[a], std::ios::binary);
        if (!f) continue;
        std::vector<uint8_t> raw = slurp(f);
        std::vector<ArchiveEntry> entries;
        try {
            if (allzHeaderCheck(raw.data(), raw.size()) > 0) raw = allzDecompress(raw.data(), raw.size());
            entries = loadAlar(raw.data(), raw.size());
        } catch (...) { continue; }
        std::string arch = argv[a];
        arch = arch.substr(arch.find_last_of('/') + 1);
        for (const auto& e : entries) {
            std::vector<uint8_t> p;
            try { p = extractAlarEntry(raw.data(), raw.size(), e); } catch (...) { continue; }
            if (p.size() < 40 || std::memcmp(p.data(), "ALMS", 4) != 0) continue;
            ++models;
            const int ver = p[4];
            verHist[ver]++;
            repeatHist[p[10]]++;
            const int verClass = ver >= 9 ? 9 : (ver >= 6 ? 6 : 5);
            uint32_t offs[16];
            const int nb = amsBlockOffsets(p.data(), p.size(), offs);
            for (int i = 0; i < nb; ++i) {
                const uint32_t o = offs[i];
                const size_t rs = (i + 1 < nb) ? (offs[i + 1] - o) : (p.size() - o);
                if (o == 0 || rs < 0x20 || o + rs > p.size()) continue;
                auto handle = [&](const uint8_t* rec, size_t rsz, int bi, bool isNested) {
                    ++blocks;
                    if (isNested) ++nested;
                    const Desc d = decodeDesc(rec, rsz);
                    const std::string s = sig(verClass, d);
                    const AmsCarMesh m = decodeAmsV10CarMesh(rec, rsz);
                    kindCount[s]++;
                    if (m.vertexCount > 0) kindDecoded[s]++;
                    kindByArchive[s][arch]++;
                    {   // the original's counts (ALAmsMeshBlockV6Imp::GetPosCount 0x333e88 = u16 @ +8, GetStripCount 0x331ef0 = u16 @ +4,
                        // GetStripVertexCount 0x331f6c = u16 @ (work+0x56 & ~1) = the end of the stride-word table)
                        const size_t base = d.tableLen ? static_cast<size_t>(d.tableLen) : ((d.flags & 1) ? 0x30 : 0x20);
                        const size_t hdr = base + 4u * d.nwords;
                        uint16_t posCount = 0, strips = 0, idxN = 0;
                        std::memcpy(&posCount, rec + 8, 2);
                        std::memcpy(&strips, rec + 4, 2);
                        if (hdr + 2 <= rsz) std::memcpy(&idxN, rec + (hdr & ~size_t(1)), 2);
                        const size_t voff = d.w[0] & 0xffffffu, ioff = d.w[1] & 0xffffffu;
                        char kb[200];
                        std::snprintf(kb, sizeof kb, "strips=%u", strips);
                        consistency[kb]++;
                        const int st = d.pos.stride ? d.pos.stride : 1;
                        const size_t nByStride = ioff > voff ? (ioff - voff) / st : 0;
                        std::snprintf(kb, sizeof kb, "posCount(+8) %s (ioff-voff)/stride [stride %d]", posCount == nByStride ? "==" : "!=", d.pos.stride);
                        consistency[kb]++;
                        const long tail = ioff <= rsz ? static_cast<long>((rsz - ioff) / 2) : -1;
                        const char* rel = tail == static_cast<long>(idxN) ? "==" : (tail == static_cast<long>(idxN) + 1 ? "+1 (pad)" : (tail > static_cast<long>(idxN) ? ">" : "<"));
                        std::snprintf(kb, sizeof kb, "index count (hdr end u16) vs (recsize-ioff)/2: %s", rel);
                        consistency[kb]++;
                        std::snprintf(kb, sizeof kb, "data starts %s", (voff == hdr + 4) ? "at hdr+4" : "elsewhere");
                        consistency[kb]++;
                        if (std::string(rel) != "==" && std::string(rel) != "+1 (pad)" && verbose)
                            std::printf("# %s %s blk %d idxN=%u tail=%ld\n", arch.c_str(), e.name.c_str(), bi, idxN, tail);
                    }
                    if (!kindExample.count(s)) {
                        char buf[200];
                        std::snprintf(buf, sizeof buf, "%s id=0x%08x %s blk %d", arch.c_str(), e.id, e.name.c_str(), bi);
                        kindExample[s] = buf;
                    }
                    if (verbose)
                        std::printf("%s\t0x%08x\t%s\tver=%d\tblk=%d/%d%s\trs=%zu\tdec=%d\t%s\n", arch.c_str(), e.id, e.name.c_str(), ver, bi, nb,
                                    isNested ? "n" : "", rsz, m.vertexCount > 0 ? 1 : 0, s.c_str());
                };
                const uint8_t* sub = p.data() + o;
                if (std::memcmp(sub, "ALMS", 4) == 0) {
                    uint32_t offs2[16];
                    const int nb2 = amsBlockOffsets(sub, rs, offs2);
                    for (int j = 0; j < nb2; ++j) {
                        const uint32_t o2 = offs2[j];
                        const size_t r2 = (j + 1 < nb2) ? (offs2[j + 1] - o2) : (rs - o2);
                        if (o2 == 0 || r2 < 0x20 || o2 + r2 > rs) continue;
                        handle(sub + o2, r2, i * 100 + j, true);
                    }
                } else {
                    handle(sub, rs, i, false);
                }
            }
        }
    }
    std::printf("models %ld blocks %ld nested %ld\n", models, blocks, nested);
    std::printf("model version histogram:");
    for (auto& kv : verHist) std::printf(" v%d=%ld", kv.first, kv.second);
    std::printf("\nmesh_block_repeat byte histogram:");
    for (auto& kv : repeatHist) std::printf(" %d=%ld", kv.first, kv.second);
    std::printf("\n");
    for (auto& kv : consistency) std::printf("%8ld  %s\n", kv.second, kv.first.c_str());
    if (!verbose) {
        for (auto& kv : kindCount) {
            std::printf("%7ld dec=%7ld  %s\n        e.g. %s\n        archives:", kv.second, kindDecoded[kv.first], kv.first.c_str(), kindExample[kv.first].c_str());
            for (auto& ak : kindByArchive[kv.first]) std::printf(" %s=%ld", ak.first.c_str(), ak.second);
            std::printf("\n");
        }
    }
    return 0;
}
