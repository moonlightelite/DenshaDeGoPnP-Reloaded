// rail_model_probe.cpp — map.dat TextureWork/ModelWork/RailModelTable probe.
//
// Purpose: verify the trRilRendRail @0x00205de4 model chain against real bytes.
//   MappingMap @0x001edad4 binds map.dat's logical entries:
//     [1] _TextureWork  -> _TextureDatTag   (nested DAT of textures)
//     [2] _ModelWork    -> _RailModelDatTag (nested DAT of rail-bed models)
//     [3] _RailModelTable (u16 count + 32-byte-per-rail-type short blocks)
//   trRilRendRail resolves modelShort = block[(bit12?4:0) + min(lod,3)],
//   then _AssembleRailModelTable[modelShort] -> a TDB model instance.
// This probe reports entry sizes/magics and checks EVERY resolvable short
// against _RailModelMax (= the ModelWork DAT's entry count).
#include "../src/assets/dat_loader.h"
#include "../src/assets/map_data.h"
#include "../src/assets/texture_mesh.h"
#include <cstdio>
#include <fstream>
#include <vector>
#include <string>
#include <cstring>
#include <algorithm>

using namespace dgf;

static std::vector<uint8_t> readFile(const char* p) {
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)),
                                std::istreambuf_iterator<char>());
}

static std::string magicOf(const std::vector<uint8_t>& d) {
    std::string m;
    for (int i = 0; i < 4 && i < (int)d.size(); i++)
        m += (d[i] >= 32 && d[i] < 127) ? (char)d[i] : '.';
    return m;
}

int main(int argc, char** argv) {
    for (int a = 1; a < argc; a++) {
        auto raw = readFile(argv[a]);
        if (raw.empty()) { std::printf("%s: EMPTY\n", argv[a]); continue; }
        // NOTE: loadDatFile/getNestedContainer return containers that point at
        // a temporary decompressed buffer, so keep every buffer alive here.
        std::vector<std::vector<uint8_t>> keep;
        uint32_t magic = 0; std::memcpy(&magic, raw.data(), 4);
        if (magic == kAllzMagic) keep.push_back(allzDecompress(raw.data(), raw.size()));
        else keep.push_back(raw);
        DatContainer c = parseDat(keep[0].data(), keep[0].size());
        std::printf("=== %s : %u entries\n", argv[a], c.entryCount);
        for (uint32_t i = 0; i < c.entryCount; i++) {
            auto e = c.getEntryData(i);
            std::printf("  [%u] size=%zu magic=%s\n", i, e.size(), magicOf(e).c_str());
        }
        // ModelWork = entry 2, a nested DAT: entryCount == _RailModelMax
        int railModelMax = -1;
        try {
            keep.push_back(c.getEntryData(2));
            DatContainer mw = parseDat(keep.back().data(), keep.back().size());
            railModelMax = (int)mw.entryCount;
            std::printf("  ModelWork(entry2): %u sub-entries (=_RailModelMax)\n", mw.entryCount);
            // TDB_HEAD: +0x04 float boundBallSize, +0x08 offset of the 8-corner
            // AABB (8 x vec4 float xyzw) -- the authored rail-bed extents.
            float gxmin=1e9f,gxmax=-1e9f;
            for (uint32_t i = 0; i < mw.entryCount; i++) {
                auto e = mw.getEntryData(i);
                if (e.size() < 0xb0) continue;
                uint32_t bboxOff = 0; std::memcpy(&bboxOff, e.data()+8, 4);
                if (bboxOff + 128 > e.size()) continue;
                float xmin=1e9f,xmax=-1e9f,ymin=1e9f,ymax=-1e9f,zmin=1e9f,zmax=-1e9f;
                for (int v = 0; v < 8; v++) {
                    float f[4]; std::memcpy(f, e.data()+bboxOff+v*16, 16);
                    xmin=std::min(xmin,f[0]); xmax=std::max(xmax,f[0]);
                    ymin=std::min(ymin,f[1]); ymax=std::max(ymax,f[1]);
                    zmin=std::min(zmin,f[2]); zmax=std::max(zmax,f[2]);
                }
                gxmin=std::min(gxmin,xmin); gxmax=std::max(gxmax,xmax);
                std::printf("    MODEL %u %.4f %.4f %.4f %.4f %.4f %.4f\n",
                            i, xmin,xmax,ymin,ymax,zmin,zmax);
            }
            std::printf("    ALL %u models: x extent [%.4f, %.4f] -> half-width %.4f m\n",
                        mw.entryCount, gxmin, gxmax, (gxmax-gxmin)*0.5f);
        } catch (const std::exception& ex) {
            std::printf("  ModelWork(entry2): PARSE FAIL %s\n", ex.what());
        }
        try {
            keep.push_back(c.getEntryData(1));
            DatContainer tw = parseDat(keep.back().data(), keep.back().size());
            std::printf("  TextureWork(entry1): %u sub-entries\n", tw.entryCount);
            for (uint32_t i = 0; i < tw.entryCount; i++) {
                auto e = tw.getEntryData(i);
                if (e.size() < 16) { std::printf("    tex[%u] size=%zu (short)\n", i, e.size()); continue; }
                TxmHeader h = parseTxmHeader(e.data(), e.size());
                std::printf("    tex[%u] size=%zu %dx%d imgFmt=0x%02x texFmt=0x%02x levels=0x%02x\n",
                            i, e.size(), h.imageWidth, h.imageHeight,
                            h.imageMemoryFormat, h.textureFormat, h.levelCountFlags);
            }
        } catch (const std::exception& ex) {
            std::printf("  TextureWork(entry1): PARSE FAIL %s\n", ex.what());
        }
        // RailModelTable shorts vs _RailModelMax
        auto e3 = c.getEntryData(3);
        RailModelTable t = parseRailModelTable(e3.data(), e3.size());
        int total = 0, inRange = 0, negOne = 0, out = 0;
        for (size_t b = 0; b < t.blocks.size(); b++) {
            const int16_t* s = (const int16_t*)&t.blocks[b];
            for (int k = 0; k < 8; k++) {   // groups [0..3] normal, [4..7] bit12
                int v = s[k]; total++;
                if (v < 0) negOne++;
                else if (railModelMax >= 0 && v < railModelMax) inRange++;
                else out++;
            }
        }
        std::printf("  RailModelTable: %zu blocks, consumed shorts %d -> in-range %d, "
                    "negative(unused) %d, OUT-OF-RANGE %d\n",
                    t.blocks.size(), total, inRange, negOne, out);
    }
    return 0;
}
