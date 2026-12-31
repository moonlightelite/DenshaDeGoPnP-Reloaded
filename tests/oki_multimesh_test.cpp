// oki_multimesh_test.cpp - multi-mesh oki models (src/assets/ams_oki.h amsOkiExtraMeshIds, along-route census 2026-11-11).
//
// What it locks, from the shipped model archives (needs DGF_DATA_DIR; skipped without):
//   - a model whose ALOD object definition (.aod, id 0x43000000 | token) is 160 bytes lists a second `MD  ` mesh node whose MeshID is the ALMS entry token + 1 (<name>_1.ams);
//     pcomg_s010 -> pcomg_s010_1.ams (0x44140661), the white 4-storey building of the Yamanote 01 frame at 3300 m that the original draws and the port did not;
//   - the single-mesh .aod (84 bytes, e.g. pcom_h010) lists no extra mesh;
//   - the counts of models with extra meshes per line archive: Yamanote B 4, Yamanote A 4, Chuo 27, Osaka 9, Tokaido 11 (the .aod size census of tools/aod_probe4.cpp: 160-byte
//     .aod 4 / 4 / 25 + two larger / 9 / 11), and every extra id resolves to an entry named *_N.ams.
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "../src/assets/alar.h"
#include "../src/assets/ams_oki.h"

using namespace dgf;

static int g_fail = 0;
static void check(bool ok, const char* what) {
    std::printf("[%s] %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) ++g_fail;
}

static std::string findDataDir() {
    if (const char* env = std::getenv("DGF_DATA_DIR")) return env;
    const char* cands[] = {"Data", "../dgtyp3zzzz.tar/Data", "$HOME/code/dgtyp3zzzz.tar/Data"};
    for (const char* c : cands) {
        std::ifstream probe(std::string(c) + "/YamanoteBModel.aar", std::ios::binary);
        if (probe) return c;
    }
    return "";
}

static bool endsWith(const std::string& s, const char* suf) {
    const std::string t(suf);
    return s.size() >= t.size() && s.compare(s.size() - t.size(), t.size(), t) == 0;
}

// models of an archive with extra meshes: (.aod name stem, extra ids)
static int census(const std::string& path, std::vector<std::pair<std::string, std::vector<uint32_t>>>* out, bool* allNamed) {
    std::ifstream f(path, std::ios::binary);
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (raw.size() < 1000) return -1;
    auto entries = loadAlar(raw.data(), raw.size());
    int n = 0;
    *allNamed = true;
    for (const auto& e : entries) {
        if (!endsWith(e.name, ".aod")) continue;
        const uint32_t tok = e.id & 0xffffffu;
        auto extra = amsOkiExtraMeshIdsTok(entries, raw.data(), raw.size(), tok);
        if (extra.empty()) continue;
        ++n;
        for (uint32_t id : extra) {
            const ArchiveEntry* x = amsOkiEntryById(entries, id);
            if (!x || !endsWith(x->name, ".ams") || x->name.find("_0.ams") != std::string::npos) *allNamed = false;
        }
        if (out) out->push_back({e.name, extra});
    }
    return n;
}

int main() {
    const std::string dir = findDataDir();
    if (dir.empty()) {
        std::printf("SKIP: no Data dir (set DGF_DATA_DIR)\n");
        return 77;
    }
    std::vector<std::pair<std::string, std::vector<uint32_t>>> yb;
    bool named = true;
    const int nyb = census(dir + "/YamanoteBModel.aar", &yb, &named);
    check(nyb == 4, "Yamanote B: 4 models with an extra mesh");
    check(named, "Yamanote B: every extra id is an *_N.ams entry (not a _0 mesh)");
    bool foundPcomg = false, foundH = false;
    for (const auto& m : yb) {
        if (m.first == "pcomg_s010.aod") foundPcomg = (m.second.size() == 1 && m.second[0] == 0x44140661u);
        if (m.first == "pcom_h010.aod") foundH = true;
    }
    check(foundPcomg, "pcomg_s010.aod lists pcomg_s010_1.ams (0x44140661) as its second mesh");
    check(!foundH, "pcom_h010.aod (84 bytes) lists no extra mesh");
    const struct { const char* aar; int want; } lines[] = {{"YamanoteAModel.aar", 4}, {"ChuoModel.aar", 27}, {"OsakaModel.aar", 9}, {"TokaidoModel.aar", 11}};
    for (const auto& l : lines) {
        const int n = census(dir + "/" + l.aar, nullptr, &named);
        std::printf("  %s: %d models with an extra mesh (want %d)\n", l.aar, n, l.want);
        check(n == l.want, l.aar);
    }
    std::printf("oki_multimesh_test: %s\n", g_fail ? "FAILED" : "OK");
    return g_fail ? 1 : 0;
}
