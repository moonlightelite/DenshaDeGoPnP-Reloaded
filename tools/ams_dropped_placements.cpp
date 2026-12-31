// ams_dropped_placements - where the .ams blocks of the non-13-byte kinds (stride 9 / 15 / 17: ALAmsMeshBlockV9Imp::CreateWork 0x332fc0, the stride byte is the top byte of
// stride word 0) are placed along the six lines. Every shipped model reference is walked:
//   * oki placements  : every OkiTable record of every areapac (OkiPtrTable slots, trRilRendOki 0x206ff4) -> (area, model) -> token -> Model.aar entry (amsOkiEntry),
//   * wall references : every wall span of the two sight tables -> WallModelTable[((id - 2) >> 1) + 2] -> model -> entry (trRilRendWall2 0x206b0c),
//   * rail models     : the line's _AssembleRailModelTable tokens (rail_model_tokens.h),
//   * trains          : the car archives' parts (JoinModel / YamNN_*, TokNN_*, ChuNN_*, OsaNN_*: every entry with such a block).
// Output per line: the entries that own such a block, how many placements / wall spans / rail ids reference each, and the areapac packs and OkiPtrTable slots they stand in
// (slot * 8 = the rail cursor the window walk keys on, + the pack's RailStart = the global rail tag).
//   ams_dropped_placements DATA_ROOT [-v]       (-v: one line per placement)
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "assets/alar.h"
#include "assets/allz.h"
#include "assets/ams_oki.h"
#include "assets/dat_loader.h"
#include "assets/file_slurp.h"
#include "assets/map_data.h"
#include "assets/rail_model_tokens.h"
#include "assets/texture_mesh.h"
using namespace dgf;

enum class RailLineKind { Chuo, Yamanote, Osaka, Tokaido };
static const std::uint32_t* railTokenTable(RailLineKind k, int* count) {
    switch (k) {
        case RailLineKind::Yamanote: *count = kYamanoteRailTokenCount; return kYamanoteRailTokens;
        case RailLineKind::Chuo: *count = kChuoRailTokenCount; return kChuoRailTokens;
        case RailLineKind::Osaka: *count = kOsakaRailTokenCount; return kOsakaRailTokens;
        case RailLineKind::Tokaido: *count = kTokaidoRailTokenCount; return kTokaidoRailTokens;
    }
    *count = 0;
    return nullptr;
}

static std::vector<uint8_t> readFile(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return slurp(f);
}

// the position stream's stride byte of one block record (stride word 0 top byte, CreateWork 0x332fc0)
static int blockStride(const uint8_t* rec, size_t rs) {
    if (rs < 0x34) return 0;
    const int tl = rec[0x1e] | (rec[0x1f] << 8);
    const size_t base = tl ? static_cast<size_t>(tl) : ((rec[2] & 1) ? 0x30 : 0x20);
    if (base + 4 > rs) return 0;
    uint32_t w;
    std::memcpy(&w, rec + base, 4);
    return static_cast<int>(w >> 24);
}

// strides of all blocks of an ALMS entry (0 = none)
static std::vector<int> entryStrides(const std::vector<uint8_t>& blk) {
    std::vector<int> out;
    if (blk.size() < 40 || std::memcmp(blk.data(), "ALMS", 4) != 0) return out;
    uint32_t offs[16];
    const int nb = amsBlockOffsets(blk.data(), blk.size(), offs);
    for (int i = 0; i < nb; ++i) {
        const uint32_t o = offs[i];
        const size_t rs = (i + 1 < nb) ? (offs[i + 1] - o) : (blk.size() - o);
        if (o == 0 || rs < 0x50) continue;
        out.push_back(blockStride(blk.data() + o, rs));
    }
    return out;
}

int main(int argc, char** argv) {
    if (argc < 2) { std::printf("usage: ams_dropped_placements DATA_ROOT [-v]\n"); return 1; }
    const std::string root = argv[1];
    const bool verbose = argc > 2 && std::string(argv[2]) == "-v";
    struct L { const char* dir; OkiLine line; const char* aar; RailLineKind rail; };
    const L lines[] = {{"chuoa_d", OkiLine::Chuo, "ChuoModel.aar", RailLineKind::Chuo},
                       {"yamanotea_d", OkiLine::YamanoteA, "YamanoteAModel.aar", RailLineKind::Yamanote},
                       {"yamanoteb_d", OkiLine::YamanoteB, "YamanoteBModel.aar", RailLineKind::Yamanote},
                       {"osakaa_d", OkiLine::OsakaA, "OsakaModel.aar", RailLineKind::Osaka},
                       {"osakab_d", OkiLine::OsakaB, "OsakaModel.aar", RailLineKind::Osaka},
                       {"tokaido_d", OkiLine::Tokaido, "TokaidoModel.aar", RailLineKind::Tokaido},
                       // the night maps (same token tables, their own areapacs)
                       {"chuoa_n", OkiLine::Chuo, "ChuoModel.aar", RailLineKind::Chuo},
                       {"yamanotea_n", OkiLine::YamanoteA, "YamanoteAModel.aar", RailLineKind::Yamanote},
                       {"yamanoteb_n", OkiLine::YamanoteB, "YamanoteBModel.aar", RailLineKind::Yamanote},
                       {"osakaa_n", OkiLine::OsakaA, "OsakaModel.aar", RailLineKind::Osaka},
                       {"osakab_n", OkiLine::OsakaB, "OsakaModel.aar", RailLineKind::Osaka},
                       {"tokaido_n", OkiLine::Tokaido, "TokaidoModel.aar", RailLineKind::Tokaido}};
    for (const L& ln : lines) {
        const auto aarBytes = readFile(root + "/" + ln.aar);
        const auto ents = loadAlar(aarBytes.data(), aarBytes.size());
        // entries that own a non-13 block
        std::map<uint32_t, std::vector<int>> odd;   // id -> strides of its blocks
        std::map<uint32_t, std::string> nameOf;
        for (const auto& e : ents) {
            const auto blk = extractAlarEntry(aarBytes.data(), aarBytes.size(), e);
            const auto st = entryStrides(blk);
            bool any = false;
            for (int s : st) any = any || (s != 13 && s != 0);
            if (any) { odd[e.id] = st; nameOf[e.id] = e.name; }
        }
        std::printf("== %s (%s): %zu entries, %zu with a non-13 block\n", ln.dir, ln.aar, ents.size(), odd.size());
        struct Ref { long oki = 0, wall = 0; std::set<int> packs; int slotLo = 1 << 30, slotHi = -1; std::map<int, long> perPack; std::set<std::pair<long, long>> places; };
        std::map<uint32_t, Ref> refs;
        std::vector<std::string> packs;
        for (auto& e : std::filesystem::directory_iterator(root + "/cddata/mapdata/" + ln.dir)) {
            const std::string n = e.path().filename().string();
            if (n.rfind("areapac", 0) == 0 && e.path().extension() == ".dat") packs.push_back(e.path().string());
        }
        std::sort(packs.begin(), packs.end());
        long totalOki = 0, noEntryPlacements = 0, emptyPlacements = 0;
        std::map<uint32_t, long> trisOf;
        std::map<std::string, long> emptyNames;
        for (auto& p : packs) {
            auto raw = readFile(p);
            if (allzHeaderCheck(raw.data(), raw.size()) <= 0) continue;
            auto dec = allzDecompress(raw.data(), raw.size());
            const AreaPackData ap = parseAreaPack(parseDat(dec.data(), dec.size()));
            const int nn = std::atoi(std::filesystem::path(p).filename().string().c_str() + 7);
            for (const OkiPlacement& pl : resolveOkiPlacementsAllSlots(ap, 0, nn)) {
                ++totalOki;
                const ArchiveEntry* ae = amsOkiEntry(ents, ln.line, nn, pl.modelId, 0);
                // every placement's entry: does it decode to any triangle (a placed model that decodes empty is missing geometry)?
                if (!ae) { ++noEntryPlacements; }
                else {
                    auto it = trisOf.find(ae->id);
                    if (it == trisOf.end()) {
                        const auto blk = extractAlarEntry(aarBytes.data(), aarBytes.size(), *ae);
                        it = trisOf.emplace(ae->id, static_cast<long>(decodeAmsOkiBlock(blk.data(), blk.size()).triangles)).first;
                    }
                    if (it->second == 0) { ++emptyPlacements; emptyNames[ae->name]++; }
                }
                if (!ae || !odd.count(ae->id)) continue;
                Ref& r = refs[ae->id];
                ++r.oki; r.places.insert({std::lround(pl.x * 2.0f), std::lround(pl.z * 2.0f)});
                r.packs.insert(nn);
                r.perPack[nn]++;
                r.slotLo = std::min(r.slotLo, pl.slot);
                r.slotHi = std::max(r.slotHi, pl.slot);
                if (verbose)
                    std::printf("   oki  area %2d slot %5d (rail %d + %d) %-28s xyz (%.1f, %.1f, %.1f) rotY %.3f dsc %u\n", nn, pl.slot, ap.railStart, pl.slot * 8, ae->name.c_str(), pl.x, pl.y, pl.z, pl.rotY,
                                (unsigned)pl.distanceScaleClass);
            }
            std::set<uint16_t> wallIds;
            std::map<uint16_t, long> wallSpans;
            for (const SightTable* st : {&ap.sightTable, &ap.sightTable2})
                for (const auto& we : st->entries)
                    if (we.isWall() && we.railTagCount > 0) { wallIds.insert(we.flags & 0x3fffu); wallSpans[we.flags & 0x3fffu]++; }
            for (const uint16_t wid : wallIds) {
                if (wid < 2) continue;
                const size_t widx = static_cast<size_t>(((int(wid) - 2) >> 1) + 2);
                if (widx >= ap.wallModelTable.entries.size()) continue;
                const int model = ap.wallModelTable.entries[widx];
                if (model < 0) continue;
                const ArchiveEntry* ae = amsOkiEntry(ents, ln.line, nn, model, 0);
                if (!ae || !odd.count(ae->id)) continue;
                Ref& r = refs[ae->id];
                r.wall += wallSpans[wid];
                r.packs.insert(nn);
                r.perPack[nn] += 0;
                if (verbose) std::printf("   wall area %2d wall id %u x%ld spans %-28s\n", nn, wid, wallSpans[wid], ae->name.c_str());
            }
        }
        // rail models of the line
        int rc = 0;
        const uint32_t* rt = railTokenTable(ln.rail, &rc);
        std::map<uint32_t, int> railRefs;
        for (int i = 0; i < rc; ++i) {
            const uint32_t id = 0x44000000u | (rt[i] & 0xffffffu);
            if (odd.count(id)) railRefs[id]++;
        }
        std::printf("   oki placements of all slots: %ld; without a Model.aar entry (no token / no ALAR entry): %ld; whose model decodes to no triangle: %ld", totalOki, noEntryPlacements, emptyPlacements);
        for (auto& kv : emptyNames) std::printf(" [%s x%ld]", kv.first.c_str(), kv.second);
        std::printf("\n");
        for (auto& kv : odd) {
            const Ref& r = refs[kv.first];
            std::string st;
            for (int s : kv.second) st += std::to_string(s) + " ";
            std::printf("   %-30s id 0x%08x blocks(strides) %s| oki %ld (distinct places %zu) wall %ld rail %d | packs", nameOf[kv.first].c_str(), kv.first, st.c_str(), r.oki, r.places.size(), r.wall, railRefs.count(kv.first) ? railRefs[kv.first] : 0);
            for (int pk : r.packs) std::printf(" %d", pk);
            if (r.oki) std::printf(" | slots %d..%d", r.slotLo, r.slotHi);
            std::printf("\n");
        }
    }
    return 0;
}
