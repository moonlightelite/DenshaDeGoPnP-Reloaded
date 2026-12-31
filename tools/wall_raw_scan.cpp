// wall_raw_scan - corpus scan of the wall models' raw s16 grid (the input of the exact wire-strip chain, src/graphics/wall_strip_chain.h).
//
// For every areapacNN.dat of the given map-data directories, every wall model id its two sight tables use (WallModelTable[((id - 2) >> 1) + 2], the hop of trRilRendWall2) is resolved through the
// line's token table and Model.aar (amsOkiEntry) and decoded with decodeAmsOkiBlock, exactly like the renderer's wall mesh build (main.cpp). Reported per line: the models seen,
// how many have their integers and the position law (AmsOkiMesh::rawValid, scale = boundsF[3] * 0x38000100, tris = round(round(raw * scale) + offset)), the ones that do not (they keep the legacy float path), the distinct
// bounds / vertex counts, and the pack / wall-id census.
// (The oki .ams branch's loader keeps the s16 integers, `rawPos`, and the position law in AmsOkiMesh; the check is the renderer's `rawValid`.)
//
//   wall_scan DATA_ROOT        DATA_ROOT = the game's Data directory (cddata/mapdata/<line>/areapacNN.dat + *Model.aar)
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "assets/alar.h"
#include "assets/allz.h"
#include "assets/ams_oki.h"
#include "assets/dat_loader.h"
#include "assets/map_data.h"
#include "assets/texture_mesh.h"
using namespace dgf;

static std::vector<uint8_t> readFile(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

int main(int argc, char** argv) {
    if (argc < 2) { std::printf("usage: wall_scan DATA_ROOT\n"); return 1; }
    const std::string root = argv[1];
    struct L { const char* dir; OkiLine line; const char* aar; };
    const L lines[] = {{"chuoa_d", OkiLine::Chuo, "ChuoModel.aar"},          {"yamanotea_d", OkiLine::YamanoteA, "YamanoteAModel.aar"}, {"yamanoteb_d", OkiLine::YamanoteB, "YamanoteBModel.aar"},
                       {"osakaa_d", OkiLine::OsakaA, "OsakaModel.aar"},       {"osakab_d", OkiLine::OsakaB, "OsakaModel.aar"},           {"tokaido_d", OkiLine::Tokaido, "TokaidoModel.aar"}};
    int allModels = 0, allOk = 0;
    for (const L& ln : lines) {
        auto aarBytes = readFile(root + "/" + ln.aar);
        auto ents = loadAlar(aarBytes.data(), aarBytes.size());
        std::vector<std::string> packs;
        for (auto& e : std::filesystem::directory_iterator(root + "/cddata/mapdata/" + ln.dir)) {
            const std::string n = e.path().filename().string();
            if (n.rfind("areapac", 0) == 0 && e.path().extension() == ".dat") packs.push_back(e.path().string());
        }
        std::sort(packs.begin(), packs.end());
        std::set<std::pair<int, int>> seen;          // (area, model)
        std::map<std::string, int> shapes;           // "bounds/verts" -> count
        int models = 0, ok = 0, noEntry = 0, wallSpans = 0;
        std::vector<std::string> bad;
        for (auto& p : packs) {
            auto raw = readFile(p);
            if (allzHeaderCheck(raw.data(), raw.size()) <= 0) continue;
            auto dec = allzDecompress(raw.data(), raw.size());
            const AreaPackData ap = parseAreaPack(parseDat(dec.data(), dec.size()));
            const int nn = std::atoi(std::filesystem::path(p).filename().string().c_str() + 7);
            std::set<uint16_t> wallIds;
            for (const SightTable* st : {&ap.sightTable, &ap.sightTable2})
                for (const auto& we : st->entries)
                    if (we.isWall()) { wallIds.insert(we.flags & 0x3fffu); wallSpans += we.railTagCount > 0; }
            for (const uint16_t wid : wallIds) {
                if (wid < 2) continue;
                const size_t widx = static_cast<size_t>(((int(wid) - 2) >> 1) + 2);
                if (widx >= ap.wallModelTable.entries.size()) continue;
                const int model = ap.wallModelTable.entries[widx];
                if (model < 0 || !seen.insert({nn, model}).second) continue;
                ++models;
                const ArchiveEntry* ae = amsOkiEntry(ents, ln.line, nn, model);
                if (!ae) { ++noEntry; continue; }
                const auto blk = extractAlarEntry(aarBytes.data(), aarBytes.size(), *ae);
                const AmsOkiMesh m = decodeAmsOkiBlock(blk.data(), blk.size());
                if (m.tris.size() < 9) { ++noEntry; continue; }
                const AlmsHeader ah = parseAlmsHeader(blk.data(), blk.size());
                // the renderer's rawValid contract: the mesh has its s16 integers, the scale is boundsF[3] * 0x38000100 and every local float is round(round(raw * scale) + offset)
                bool good = m.rawValid && m.rawPos.size() == m.tris.size() && m.posScale == amsPosScale(ah.boundsF[3]);
                for (size_t k = 0; good && k < m.tris.size(); ++k) {
                    volatile float pr = static_cast<float>(m.rawPos[k]) * m.posScale;
                    good = (pr + m.posOff[k % 3]) == m.tris[k];
                }
                if (good) {
                    ++ok;
                    char key[160];
                    std::snprintf(key, sizeof key, "%s bounds (%g, %g, %g, %g) %zu tris", ae->name.c_str(), ah.boundsF[0], ah.boundsF[1], ah.boundsF[2], ah.boundsF[3], m.tris.size() / 9);
                    ++shapes[key];
                } else {
                    char key[160];
                    std::snprintf(key, sizeof key, "area %d model %d %s (%zu tris, bounds %g %g %g %g)", nn, model, ae->name.c_str(), m.tris.size() / 9, ah.boundsF[0], ah.boundsF[1], ah.boundsF[2], ah.boundsF[3]);
                    bad.push_back(key);
                }
            }
        }
        std::printf("%-12s packs %zu, wall spans %d, distinct (area, model) wall meshes %d: raw grid OK %d, no entry / empty %d, FAIL %zu\n", ln.dir, packs.size(), wallSpans, models, ok, noEntry, bad.size());
        for (auto& kv : shapes) std::printf("    %4d x %s\n", kv.second, kv.first.c_str());
        for (auto& b : bad) std::printf("    FAIL %s\n", b.c_str());
        allModels += models - noEntry;
        allOk += ok;
    }
    std::printf("TOTAL decoded wall meshes %d, raw grid OK %d\n", allModels, allOk);
    return 0;
}
