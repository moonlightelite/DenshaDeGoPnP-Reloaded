// sig_probe.cpp - the signal heads of a line map (route audit 2026-10-27, signal lamps).
//
// The map.dat's sigtrig table (entry 7, _MapTrigMdlRinkData: 0x1c-byte records {event type, route, dist, model, x, y, z}) names the signal heads by
// position; GetSigAnimNo (0x213c20) matches an OKI record to a trigger by its exact XYZ and returns the bridge's animation number; trRilRendOki
// then draws the model token + animNo * 8 (EMIT_B: assembleTable[model] + (animId << 3)). This probe lists, per area pack, the OKI records
// whose XYZ equals a trigger's, the model token and the variants token + 8 * k with their .ams mesh sizes and texture ids.
//   sig_probe DataDir MAPDIR [triggers | areaNN...]     e.g. sig_probe /path/Data chuoa_d 3 4
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include "assets/allz.h"
#include "assets/alar.h"
#include "assets/ams_oki.h"
#include "assets/dat_loader.h"
#include "assets/map_data.h"
using namespace dgf;

static std::vector<uint8_t> readFile(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

int main(int argc, char** argv) {
    if (argc < 3) { std::fprintf(stderr, "usage: %s DataDir MAPDIR [triggers | areaNN...]\n", argv[0]); return 2; }
    const std::string data = argv[1], mapDir = argv[2];
    const std::string base = data + "/cddata/mapdata/" + mapDir;
    auto raw = readFile(base + "/map.dat");
    auto us = allzHeaderCheck(raw.data(), raw.size());
    std::vector<uint8_t> dec = us > 0 ? allzDecompress(raw.data(), raw.size()) : raw;
    MapData md = parseMapData(parseDat(dec.data(), dec.size()));
    const auto& trig = md.sigTriggers.entries;
    std::printf("sigtrig records %zu (base start route %d)\n", trig.size(), md.routeTable.baseStartRoute);
    const bool listOnly = argc >= 4 && std::string(argv[3]) == "triggers";
    for (size_t i = 0; i < trig.size(); ++i) {
        const auto& t = trig[i];
        if (SigTriggerTable::isTerminator(t)) break;
        if (listOnly || argc < 4) std::printf("trig %3zu type 0x%02x route %5d dist %8.3f model %5d xyz (%.3f, %.3f, %.3f)\n", i, t.eventType, t.routeId, t.routeDistance, t.modelId, t.triggerPosX, t.triggerPosY, t.triggerPosZ);
    }
    if (listOnly) return 0;
    OkiLine line = OkiLine::Chuo;
    const char* aar = kChuoModelAar;
    if (mapDir.rfind("osakaa", 0) == 0) { line = OkiLine::OsakaA; aar = kOsakaModelAar; }
    else if (mapDir.rfind("osakab", 0) == 0) { line = OkiLine::OsakaB; aar = kOsakaModelAar; }
    else if (mapDir.rfind("tokaido", 0) == 0) { line = OkiLine::Tokaido; aar = kTokaidoModelAar; }
    const std::string aarPath = data + "/" + aar;
    std::vector<uint8_t> aarBytes = readFile(aarPath);
    std::vector<ArchiveEntry> entries;
    if (!aarBytes.empty()) { try { entries = loadAlar(aarBytes.data(), aarBytes.size()); } catch (...) {} }
    std::printf("%s: %zu entries\n", aarPath.c_str(), entries.size());
    std::vector<int> only;
    for (int i = 3; i < argc; ++i) only.push_back(std::atoi(argv[i]));
    const OkiLineTokenTable& tt = kOkiLineTokenTables[static_cast<int>(line)];
    std::vector<std::string> packs;
    for (auto& e : std::filesystem::directory_iterator(base)) {
        const std::string n = e.path().filename().string();
        if (n.rfind("areapac", 0) == 0 && e.path().extension() == ".dat") packs.push_back(e.path().string());
    }
    std::sort(packs.begin(), packs.end());
    for (const std::string& p : packs) {
        const std::string fn = std::filesystem::path(p).filename().string();
        const int area = std::atoi(fn.c_str() + 7);
        if (!only.empty() && std::find(only.begin(), only.end(), area) == only.end()) continue;
        auto praw = readFile(p);
        if (allzHeaderCheck(praw.data(), praw.size()) <= 0) continue;
        auto pdec = allzDecompress(praw.data(), praw.size());
        AreaPackData ap = parseAreaPack(parseDat(pdec.data(), pdec.size()));
        const auto& rec = ap.okiTable.entries;
        const auto& remap = ap.okiModelTable.entries;
        for (size_t r = 0; r < rec.size(); ++r) {
            int ti = -1;
            for (size_t i = 0; i < trig.size(); ++i) {
                if (SigTriggerTable::isTerminator(trig[i])) break;
                if (trig[i].triggerPosX == rec[r].x && trig[i].triggerPosY == rec[r].y && trig[i].triggerPosZ == rec[r].z) { ti = static_cast<int>(i); break; }
            }
            if (ti < 0) continue;
            const uint16_t raw13 = rec[r].modelCatalogIndex();
            const int model = (raw13 != 0x7fffu && raw13 < remap.size()) ? static_cast<int>(remap[raw13]) : -1;
            std::printf("area %2d rec %4zu xyz (%.3f, %.3f, %.3f) rawModel %u model %d -> trigger %d (type 0x%02x model %d)\n", area, r, rec[r].x, rec[r].y, rec[r].z, raw13, model,
                        ti, trig[static_cast<size_t>(ti)].eventType, trig[static_cast<size_t>(ti)].modelId);
            if (area >= tt.areaCount || model < 0 || model >= tt.areaSizes[area]) { std::printf("   (no token)\n"); continue; }
            long off = 0;
            for (int i = 0; i < area; ++i) off += tt.areaSizes[i];
            const uint32_t tok = tt.tokens[off + model];
            std::printf("   token 0x%08x\n", tok);
            for (int k = 0; k < 8; ++k) {
                const uint32_t id = 0x44000000u | ((tok + 8u * static_cast<uint32_t>(k)) & 0xffffffu);
                const ArchiveEntry* ae = nullptr;
                for (const auto& e : entries) if (e.id == id) { ae = &e; break; }
                if (!ae) { std::printf("   variant %d id 0x%08x: no entry\n", k, id); continue; }
                std::vector<uint8_t> block = extractAlarEntry(aarBytes.data(), aarBytes.size(), *ae);
                AmsOkiMesh m = decodeAmsOkiBlock(block.data(), block.size());
                std::printf("   variant %d id 0x%08x: %zu bytes, %d tris, texid0 %06x\n", k, id, block.size(), m.triangles, m.textureIds.empty() ? 0u : (m.textureIds[0] & 0xffffffu));
            }
        }
    }
    return 0;
}
