// ams_untex_world - the world vertices of every placed UNTEXTURED .ams block (the stride-9 kind, AmsOkiMesh::triUntextured) of the six lines, through the original's DrawBind bake
// (src/graphics/oki_bake.h), for looking them up in a recorded frame of the original (ams_untex_lookup.py): one line per vertex
//     <line> <area> <slot> <entry id> <entry name> <placement x y z> <world x y z> <tri index> <corner>
// (BaseVector = the placement itself: the bake is pos + R * local, BaseVector only moves the rounding).
//   ams_untex_world DATA_ROOT > world.txt
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "assets/alar.h"
#include "assets/allz.h"
#include "assets/ams_oki.h"
#include "assets/dat_loader.h"
#include "assets/file_slurp.h"
#include "assets/map_data.h"
#include "graphics/oki_bake.h"
using namespace dgf;

static std::vector<uint8_t> readFile(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return slurp(f);
}

int main(int argc, char** argv) {
    if (argc < 2) { std::printf("usage: ams_untex_world DATA_ROOT [all]\n"); return 1; }
    const bool all = argc > 2 && std::string(argv[2]) == "all";   // all: the textured triangles too (last column = 1 untextured, 0 textured)
    const std::string root = argv[1];
    struct L { const char* dir; OkiLine line; const char* aar; };
    const L lines[] = {{"chuoa_d", OkiLine::Chuo, "ChuoModel.aar"},          {"yamanotea_d", OkiLine::YamanoteA, "YamanoteAModel.aar"}, {"yamanoteb_d", OkiLine::YamanoteB, "YamanoteBModel.aar"},
                       {"osakaa_d", OkiLine::OsakaA, "OsakaModel.aar"},       {"osakab_d", OkiLine::OsakaB, "OsakaModel.aar"},           {"tokaido_d", OkiLine::Tokaido, "TokaidoModel.aar"}};
    for (const L& ln : lines) {
        const auto aarBytes = readFile(root + "/" + ln.aar);
        const auto ents = loadAlar(aarBytes.data(), aarBytes.size());
        std::vector<std::string> packs;
        for (auto& e : std::filesystem::directory_iterator(root + "/cddata/mapdata/" + ln.dir)) {
            const std::string n = e.path().filename().string();
            if (n.rfind("areapac", 0) == 0 && e.path().extension() == ".dat") packs.push_back(e.path().string());
        }
        std::sort(packs.begin(), packs.end());
        for (auto& p : packs) {
            auto raw = readFile(p);
            if (allzHeaderCheck(raw.data(), raw.size()) <= 0) continue;
            auto dec = allzDecompress(raw.data(), raw.size());
            const AreaPackData ap = parseAreaPack(parseDat(dec.data(), dec.size()));
            const int nn = std::atoi(std::filesystem::path(p).filename().string().c_str() + 7);
            for (const OkiPlacement& pl : resolveOkiPlacementsAllSlots(ap, 0, nn)) {
                const ArchiveEntry* ae = amsOkiEntry(ents, ln.line, nn, pl.modelId, 0);
                if (!ae) continue;
                const auto blk = extractAlarEntry(aarBytes.data(), aarBytes.size(), *ae);
                const AmsOkiMesh m = decodeAmsOkiBlock(blk.data(), blk.size());
                if (!m.rawValid) continue;
                bool any = false;
                for (uint8_t u : m.triUntextured) any = any || u;
                if (!any) continue;   // only the entries that own an untextured block (all: their textured triangles too)
                const float pos[3] = {pl.x, pl.y, pl.z};
                gfx::OkiBake C;
                gfx::okiBakeObject(pos, pl.rotY, pos, m.posScale, m.posOff, C);
                for (size_t t = 0; t < m.triUntextured.size(); ++t) {
                    if (!m.triUntextured[t] && !all) continue;
                    for (int c = 0; c < 3; ++c) {
                        const size_t v = 3 * t + c;
                        const int16_t r3[3] = {m.rawPos[3 * v], m.rawPos[3 * v + 1], m.rawPos[3 * v + 2]};
                        float w[3];
                        gfx::okiBakeVertex(C, r3, w);
                        std::printf("%s %d %d %08x %s %.3f %.3f %.3f %.4f %.4f %.4f %zu %d %d\n", ln.dir, nn, pl.slot, ae->id, ae->name.c_str(), pl.x, pl.y, pl.z, w[0], w[1], w[2], t, c, static_cast<int>(m.triUntextured[t]));
                    }
                }
            }
        }
    }
    return 0;
}
