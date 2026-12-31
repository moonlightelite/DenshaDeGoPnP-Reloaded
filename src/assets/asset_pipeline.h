// asset_pipeline.h — High-level data loading pipeline.
// Wires together ALLZ → DAT → MapData → AreaRouteBinding, ALAR → textures/meshes,
// ALSN → OpenAL buffers. This is the entry point for loading all game data.
//
// Spec: BLOCK_G_PROGRESSION.md G5 (asset loading), BLOCK_J_RENDERING.md (textures/meshes),
//       BLOCK_K_SOUND.md (ALSN sounds), PORTING_SPEC.md §3 (data paths).

#pragma once
#include "allz.h"
#include "dat_loader.h"
#include "map_data.h"
#include "alar.h"
#include "alsn.h"
#include "texture_mesh.h"
#include "../gamelogic/physics.h"
#include "../gamelogic/physics_tables.h"
#include <string>
#include <vector>
#include <fstream>
#include <cstdio>

namespace dgf {

// ── Line names and data paths ──
// 4 driver lines: Yamanote (0), Chuo (1), Osaka (2), Tokaido (3)
// Each line has day (d) and night (n) variants.
struct LineInfo {
    const char* name;       // "yamanotea", "chuoa", "osakaa", "tokaido"
    const char* dir;        // "d" or "n"
    const char* path;       // "cddata/mapdata/yamanotea_d"
    int lineId;             // 0=Yamanote, 1=Chuo, 2=Osaka, 3=Tokaido
};

static const LineInfo kLineInfo[] = {
    {"yamanotea", "d", "cddata/mapdata/yamanotea_d", 0},
    {"yamanotea", "n", "cddata/mapdata/yamanotea_n", 0},
    {"yamanoteb", "d", "cddata/mapdata/yamanoteb_d", 0},
    {"yamanoteb", "n", "cddata/mapdata/yamanoteb_n", 0},
    {"chuoa",    "d", "cddata/mapdata/chuoa_d",     1},
    {"chuoa",    "n", "cddata/mapdata/chuoa_n",     1},
    {"osakaa",   "n", "cddata/mapdata/osakaa_n",    2},
    {"osakab",   "n", "cddata/mapdata/osakab_n",    2},
    {"osakaa",   "d", "cddata/mapdata/osakaa_d",    2},
    {"osakab",   "d", "cddata/mapdata/osakab_d",    2},
    {"tokaido",  "n", "cddata/mapdata/tokaido_n",   3},
    {"tokaido",  "d", "cddata/mapdata/tokaido_d",   3},
};
static constexpr int kLineCount = 12;

// ── Loaded route data ──
struct LoadedRoute {
    MapData lineMap;           // map.dat parsed into RouteTable, RailModelTable, PointPack, MapHead, EventTable, SigTriggers
    std::vector<uint8_t> rawMapData;  // raw decompressed map.dat bytes
    bool valid = false;
    int lineId = -1;
    const char* name = nullptr;
    const char* dir = nullptr;
};

// ── Asset pipeline ──
// Loads all game data from the Data/ tree.
struct AssetPipeline {
    std::string dataPath;                    // path to Data/ directory
    std::vector<LoadedRoute> routes;         // all 12 line variants
    MotorPhysicsTableStorage motorTables;    // embedded MotorCapa DC/AC tables
    MotorPhysicsTables motorTablesView;     // persistent view (outlives initRouteState calls)
    bool motorTablesLoaded = false;
    // Load MotorCapa tables (embedded in the binary, no file I/O needed)
    void loadMotorTables() {
        motorTables = loadEmbeddedMotorPhysicsTables();
        motorTablesView = motorTables.view();
        motorTablesLoaded = true;
    }

    // Load a single map.dat file
    bool loadMapDat(const std::string& fullPath, LoadedRoute& route) {
        std::ifstream f(fullPath, std::ios::binary);
        if (!f) return false;
        std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)),
                                  std::istreambuf_iterator<char>());
        if (raw.empty()) return false;

        // ALLZ decompress
        int32_t uncompSize = allzHeaderCheck(raw.data(), raw.size());
        if (uncompSize <= 0) return false;
        auto decompressed = allzDecompress(raw.data(), raw.size());
        if (decompressed.empty()) return false;

        // DAT parse + MapData parse (wrapped to prevent crashes from malformed data)
        try {
            auto container = parseDat(decompressed.data(), decompressed.size());
            if (container.entryCount < 1) return false;
            route.lineMap = parseMapData(container);
            route.rawMapData = decompressed;
            route.valid = route.lineMap.hasRouteTable;
        } catch (...) {
            return false;
        }
        return route.valid;
    }

    // Load all 12 line variants from Data/cddata/mapdata/
    int loadAllRoutes() {
        routes.resize(kLineCount);
        int loaded = 0;
        for (int i = 0; i < kLineCount; ++i) {
            std::string fullPath = dataPath + "/" + kLineInfo[i].path + "/map.dat";
            routes[i].lineId = kLineInfo[i].lineId;
            routes[i].name = kLineInfo[i].name;
            routes[i].dir = kLineInfo[i].dir;
            if (loadMapDat(fullPath, routes[i])) {
                loaded++;
            }
        }
        return loaded;
    }

    // Load a specific line/direction variant
    LoadedRoute* loadRoute(int lineId, const char* dir) {
        for (auto& r : routes) {
            if (r.lineId == lineId && r.dir && dir && r.dir[0] == dir[0]) {
                return &r;
            }
        }
        return nullptr;
    }

    // Get MotorPhysicsTables view
    MotorPhysicsTables motorTableView() const {
        return motorTables.view();
    }
};

// ── Save path resolution ──
// Windows: %APPDATA%/DenshaDeGo/SaveReg.xml
// Linux: ~/.local/share/densha_de_go/SaveReg.xml
// Default: ./save
inline std::string resolveSavePath() {
#ifdef _WIN32
    const char* appdata = std::getenv("APPDATA");
    if (appdata) return std::string(appdata) + "/DenshaDeGo";
    return "save";
#else
    const char* home = std::getenv("XDG_DATA_HOME");
    if (!home) home = std::getenv("HOME");
    if (home) return std::string(home) + "/.local/share/densha_de_go";
    return "save";
#endif
}

// ── Data path resolution ──
// Default: ./Data. Override: argv[1], the -data flag, or the DGF_DATA_DIR
// environment variable (the same variable the test suite reads).
// Fallback: search common locations.
inline std::string resolveDataPath(const std::string& overridePath) {
    if (!overridePath.empty() && overridePath != "Data") {
        return overridePath;
    }
    if (const char* env = std::getenv("DGF_DATA_DIR")) {
        return env;
    }
    const char* candidates[] = {
        "Data",
        "../Data",
    };
    for (auto& path : candidates) {
        std::ifstream f(path);
        if (f) return path;
    }
    return "Data";
}

}  // namespace dgf
