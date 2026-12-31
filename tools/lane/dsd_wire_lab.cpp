// dsd_wire_lab.cpp - bit-exactness lab for the original's overhead-wire strips (trRilRendWall2 direct and merged draws) against the port's chain
// (src/graphics/wall_strip_chain.h), on the frame-synchronous ring frames of the original (tools/lane/orig_cam_sync.sh).
//
//   python3 tools/lane/dsd_direct_dump.py CAMSYNC_UNZIPPED_DIR_ROOT direct.txt merged.txt      (see that script)
//   g++ -O1 -ffp-contract=off -std=c++17 -I src tools/lane/dsd_wire_lab.cpp -o dsd_wire_lab
//   dsd_wire_lab direct.txt merged.txt DATA_ROOT [EMIT.h]          DATA_ROOT = the game's Data directory (cddata/mapdata/<line>/areapacNN.dat + *Model.aar)
//
// Per ring frame: the camera chain (al_camera_chain.h) gives VP and the camera block; every recorded prog-7 direct draw with an int16 position stream is paired with the
// rail-record pair (sight tables, every pack of the line within 160 m of the BaseVector) whose chain reproduces its matrix; the BaseVector (the world matrix pins only its x / z
// bits and a window of y) is then searched +-2 ulp in x / z and +-400 ulp in y for the value that makes the most strips' translation columns exact. Printed per frame:
// strips whose uMVPMatrix is 16 / 16 bit-exact, whose uColor.a is bit-exact, and the merged (alpha 1) strips' baked vertices found among the original's merged positions.
// EMIT.h receives the test data of tests/wall_strip_chain_test.cpp (the frames whose strips are all exact).
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <tuple>
#include <vector>

#include "assets/alar.h"
#include "assets/allz.h"
#include "assets/dat_loader.h"
#include "assets/map_data.h"
#include "assets/ams_oki.h"
#include "assets/texture_mesh.h"
#include "graphics/wall_strip_chain.h"
#include "render/wire_alpha.h"
using namespace dgf;
using namespace dgf::gfx;

static float fb(uint32_t u) { float f; std::memcpy(&f, &u, 4); return f; }
static uint32_t bb(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }
static std::vector<uint8_t> readFile(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

struct Draw { int prog = 0, count = 0; uint32_t col[4] = {}; uint32_t mvp[16] = {}; };
struct Frame { int swap = 0; std::string set; float reg[10] = {}; int bvOk = 0; uint32_t bv[3] = {}; std::vector<Draw> draws; };

static std::vector<Frame> parseFrames(const char* path) {
    std::vector<Frame> out;
    std::ifstream f(path);
    std::string line;
    while (std::getline(f, line)) {
        if (line.size() < 2) continue;
        if (line[0] == 'F') {
            Frame fr; char setb[64]; std::sscanf(line.c_str(), "F %d %63s", &fr.swap, setb); fr.set = setb; out.push_back(fr);
        } else if (line[0] == 'R') {
            std::istringstream is(line.substr(2));
            for (int i = 0; i < 10; ++i) { std::string t; is >> t; out.back().reg[i] = std::strtof(t.c_str(), nullptr); }
        } else if (line[0] == 'B') {
            unsigned a, b, c; int ok; std::sscanf(line.c_str(), "B %d %x %x %x", &ok, &a, &b, &c);
            out.back().bvOk = ok; out.back().bv[0] = a; out.back().bv[1] = b; out.back().bv[2] = c;
        } else if (line[0] == 'D') {
            Draw d; size_t bar = line.find('|');
            std::istringstream h(line.substr(2, bar - 2));
            std::string t; int idx, depth, blend, cull, nv;
            h >> idx >> d.prog >> d.count >> depth >> blend >> cull >> nv >> t;   // t = aref bits
            for (int i = 0; i < 4; ++i) { h >> t; d.col[i] = (uint32_t)std::strtoul(t.c_str(), nullptr, 16); }
            size_t b2 = line.find('|', bar + 1);
            std::istringstream m(line.substr(bar + 1, b2 - bar - 1));
            for (int i = 0; i < 16; ++i) { m >> t; d.mvp[i] = (uint32_t)std::strtoul(t.c_str(), nullptr, 16); }
            out.back().draws.push_back(d);
        }
    }
    return out;
}

struct Pack { int nn; AreaPackData ap; };
struct LineData { OkiLine line; std::vector<Pack> packs; std::vector<ArchiveEntry> ams; std::vector<uint8_t> amsBytes; std::map<std::pair<int, int>, std::array<float, 4>> bounds; };

static void loadLine(LineData& L, const std::string& dataRoot, const std::string& dir, const char* aar) {
    std::string d = dataRoot + "/cddata/mapdata/" + dir;
    std::vector<std::string> names;
    for (auto& e : std::filesystem::directory_iterator(d)) {
        std::string n = e.path().filename().string();
        if (n.rfind("areapac", 0) == 0 && e.path().extension() == ".dat") names.push_back(e.path().string());
    }
    std::sort(names.begin(), names.end());
    for (auto& p : names) {
        auto raw = readFile(p);
        if (allzHeaderCheck(raw.data(), raw.size()) <= 0) continue;
        auto dec = allzDecompress(raw.data(), raw.size());
        Pack pk; pk.nn = std::atoi(std::filesystem::path(p).filename().string().c_str() + 7);
        pk.ap = parseAreaPack(parseDat(dec.data(), dec.size()));
        L.packs.push_back(std::move(pk));
    }
    L.amsBytes = readFile(dataRoot + "/" + aar);
    L.ams = loadAlar(L.amsBytes.data(), L.amsBytes.size());
}

static const std::array<float, 4>& modelBounds(LineData& L, int nn, int model) {
    auto key = std::make_pair(nn, model);
    auto it = L.bounds.find(key);
    if (it != L.bounds.end()) return it->second;
    std::array<float, 4> b{0, 0, 0, 0};
    if (const ArchiveEntry* ae = amsOkiEntry(L.ams, L.line, nn, model)) {
        auto blk = extractAlarEntry(L.amsBytes.data(), L.amsBytes.size(), *ae);
        auto ah = parseAlmsHeader(blk.data(), blk.size());
        for (int i = 0; i < 4; ++i) b[i] = ah.boundsF[i];
    }
    return L.bounds.emplace(key, b).first->second;
}

static bool wpoint(const AreaPackData& ap, uint32_t u, float o[3]) {
    if (u < ap.railTable.count) { o[0] = ap.railTable.entries[u].x; o[1] = ap.railTable.entries[u].y; o[2] = ap.railTable.entries[u].z; return true; }
    size_t s = u - ap.railTable.count;
    if (s < ap.subRailTable.entries.size()) { o[0] = ap.subRailTable.entries[s].x; o[1] = ap.subRailTable.entries[s].y; o[2] = ap.subRailTable.entries[s].z; return true; }
    return false;
}

struct Cand { int nn, wid, model; float pa[3], pb[3]; };
struct Strip { Cand c; ALMatrix L; uint32_t want[16]; uint32_t aWant; std::array<float, 4> bnd; };

// the kasen_new_0 wall model (blocks 0 and 1 of the shipped Osaki / Tokaido / Yamanote / Chuo packs): its raw int16 positions as the traces show them
static const int kRaw0[8][3] = {{0, 1614, -32727}, {0, 1614, 32727}, {0, -1614, 32727}, {0, -1614, -32727}, {0, -1614, 32727}, {0, 1614, 32727}, {0, 1614, -32727}, {0, -1614, -32727}};
static const int kRaw1[4][3] = {{258, -1420, -32727}, {258, -1420, 32727}, {-258, -1420, 32727}, {-258, -1420, -32727}};

int main(int argc, char** argv) {
    if (argc < 4) { std::printf("usage: dsd_wire_lab direct.txt merged.txt DATA_ROOT [EMIT.h]\n"); return 1; }
    auto frames = parseFrames(argv[1]);
    std::map<int, std::set<std::array<uint32_t, 3>>> mrec;
    {
        std::ifstream mf(argv[2]); std::string ln; int cf = -1;
        while (std::getline(mf, ln)) {
            if (ln.empty()) continue;
            if (ln[0] == 'F') cf = std::atoi(ln.c_str() + 2);
            else if (ln[0] == 'M') { int di; unsigned a, b, c; std::sscanf(ln.c_str(), "M %d %x %x %x", &di, &a, &b, &c); mrec[cf].insert({a, b, c}); }
        }
    }
    const std::string root = argv[3];
    FILE* emit = argc > 4 ? std::fopen(argv[4], "w") : nullptr;
    if (emit) {
        std::fprintf(emit, "// tests/wall_strip_chain_data.h - GENERATED by tools/lane/dsd_wire_lab.cpp from the frame-synchronous captures of the original (see tests/wall_strip_chain_test.cpp).\n");
        std::fprintf(emit, "// WallStripFrame: the camera registers of the presented frame (cv0 / cv1 = CameraVec0 / CameraVec1, _MainViewRot.x / .y, _ViewCant, comp_addviewcant) and the BaseVector bits.\n");
        std::fprintf(emit, "// WallStripCase: one strip of that frame: the CUR / NEXT rail records, the wall id parity, the ALMS bounds, and the recorded uMVPMatrix (GL order) and uColor.a of its direct draw.\n");
        std::fprintf(emit, "// WallBakeCase: one merged strip: the raw int16 positions of its blocks and the baked absolute vertices found in the original's merged stream (bit patterns).\n");
        std::fprintf(emit, "#pragma once\n#include <cstdint>\n\nstruct WallStripFrame { int swap; uint32_t cv0[3], cv1[3], mrx, mry, vcant, acomp, bv[3]; };\n");
        std::fprintf(emit, "struct WallStripCase { int frame; uint32_t cur[3], nxt[3]; int odd; uint32_t bounds[4]; uint32_t mvp[16]; uint32_t alpha; };\n");
        std::fprintf(emit, "struct WallBakeCase { int frame; uint32_t cur[3], nxt[3]; int odd; uint32_t bounds[4]; int raw[3]; uint32_t out[3]; };\n\n");
    }
    std::vector<std::string> emFrames, emCases, emBake;
    std::map<std::string, LineData> lines;
    auto lineFor = [&](const std::string& set) -> LineData& {
        const std::string key = set.substr(0, 3);
        auto it = lines.find(key);
        if (it != lines.end()) return it->second;
        LineData& L = lines[key];
        if (key == "t44") { L.line = OkiLine::Tokaido; loadLine(L, root, "tokaido_d", "TokaidoModel.aar"); }
        else if (key == "y01") { L.line = OkiLine::YamanoteB; loadLine(L, root, "yamanoteb_d", "YamanoteBModel.aar"); }
        else { L.line = OkiLine::Chuo; loadLine(L, root, "chuoa_d", "ChuoModel.aar"); }
        return L;
    };
    int totStrips = 0, totMvp = 0, totAlpha = 0;
    for (auto& fr : frames) {
        if (fr.bvOk < 4) continue;
        LineData& L = lineFor(fr.set);
        const float cv0[3] = {fr.reg[0], fr.reg[1], fr.reg[2]}, cv1[3] = {fr.reg[3], fr.reg[4], fr.reg[5]};
        const float rz = fr.reg[8] + fr.reg[9];
        float bv[3] = {fb(fr.bv[0]), fb(fr.bv[1]), fb(fr.bv[2])};
        float world[16];
        CabCameraChainDetail cam;
        alCameraMvpFromVecs(cv0, cv1, fr.reg[6], fr.reg[7], rz, bv, 1280, 720, world, &cam);
        ALMatrix44 view; wallStripViewMatrix(cam, view);
        std::vector<Cand> cands;
        for (auto& pk : L.packs) {
            const AreaPackData& ap = pk.ap;
            for (int tab = 0; tab < 2; ++tab) {
                const SightTable& st = tab ? ap.sightTable2 : ap.sightTable;
                for (const SightTableEntry& e : st.entries) {
                    if (!e.isWall() || e.railTagCount <= 0) continue;
                    const int wid = e.flags & 0x3fff, widx = ((wid - 2) >> 1) + 2;
                    if (wid < 2 || widx < 0 || (size_t)widx >= ap.wallModelTable.entries.size()) continue;
                    const int model = ap.wallModelTable.entries[widx];
                    if (model < 0) continue;
                    for (int k = 0; k < e.railTagCount; ++k) {
                        Cand c; c.nn = pk.nn; c.wid = wid; c.model = model;
                        if (!wpoint(ap, e.railTagOffsetUnits + k, c.pa) || !wpoint(ap, e.railTagOffsetUnits + k + 1, c.pb)) continue;
                        const float dx = c.pa[0] - bv[0], dy = c.pa[1] - bv[1], dz = c.pa[2] - bv[2];
                        if (dx * dx + dy * dy + dz * dz > 160.0f * 160.0f) continue;
                        cands.push_back(c);
                    }
                }
            }
        }
        // the recorded strips: one per distinct uMVPMatrix among the prog-7 draws of the wall model's two blocks (12 and 6 indices)
        std::map<std::vector<uint32_t>, const Draw*> rec;
        for (auto& d : fr.draws)
            if (d.prog == 7 && (d.count == 12 || d.count == 6)) rec.emplace(std::vector<uint32_t>(d.mvp, d.mvp + 16), &d);
        std::vector<Strip> srs;
        for (auto& kv : rec) {
            double bestErr = 1e30; int bestI = -1;
            for (size_t ci = 0; ci < cands.size(); ++ci) {
                const Cand& c = cands[ci];
                ALMatrix M, Lm; wallStripNode(c.pa, c.pb, (c.wid & 1) != 0, bv, M);
                const auto& bn = modelBounds(L, c.nn, c.model); wallStripModelL(bn.data(), Lm);
                float F[16]; wallStripMvp(cam.vp, M, Lm, F);
                double err = 0;
                for (int i = 0; i < 16; ++i) err = std::max(err, std::fabs((double)fb(kv.first[i]) - (double)F[i]) / (std::fabs((double)fb(kv.first[i])) + 1e-3));
                if (err < bestErr) { bestErr = err; bestI = (int)ci; }
            }
            if (bestI < 0 || bestErr > 1e-3) continue;
            Strip s; s.c = cands[bestI]; s.bnd = modelBounds(L, s.c.nn, s.c.model); wallStripModelL(s.bnd.data(), s.L);
            for (int i = 0; i < 16; ++i) s.want[i] = kv.first[i];
            s.aWant = kv.second->col[3];
            srs.push_back(s);
        }
        if (srs.empty()) continue;
        // BaseVector search: the translation column
        auto evalBv = [&](const float b3[3], int* nAll) {
            int tx = 0, all = 0;
            for (auto& s : srs) {
                ALMatrix M; wallStripNode(s.c.pa, s.c.pb, (s.c.wid & 1) != 0, b3, M);
                float F[16]; wallStripMvp(cam.vp, M, s.L, F);
                int n = 0; for (int r = 0; r < 4; ++r) if (bb(F[12 + r]) == s.want[12 + r]) ++n;
                tx += n; if (n == 4) ++all;
            }
            *nAll = all; return tx;
        };
        // exhaustive search over the bit patterns of the BaseVector (a +1 on the pattern is +1 ulp of the magnitude, in either sign), on a subset of the strips
        int bestAll = -1, bestTx = -1, bdx = 0, bdy = 0, bdz = 0;
        {
            const std::vector<Strip> full = srs;
            if (srs.size() > 10) srs.resize(10);
            for (int dx = -4; dx <= 4; ++dx) for (int dz = -4; dz <= 4; ++dz) for (int dy = -800; dy <= 800; ++dy) {
                const float b3[3] = {fb(fr.bv[0] + dx), fb(fr.bv[1] + dy), fb(fr.bv[2] + dz)};
                int all; const int tx = evalBv(b3, &all);
                if (all > bestAll || (all == bestAll && tx > bestTx)) { bestAll = all; bestTx = tx; bdx = dx; bdy = dy; bdz = dz; }
            }
            srs = full;
            const float b3[3] = {fb(fr.bv[0] + bdx), fb(fr.bv[1] + bdy), fb(fr.bv[2] + bdz)};
            int all; evalBv(b3, &all); bestAll = all;
        }
        const float bvb[3] = {fb(fr.bv[0] + bdx), fb(fr.bv[1] + bdy), fb(fr.bv[2] + bdz)};
        int mvpOk = 0, alphaOk = 0;
        ALMatrix44 viewB; { CabCameraChainDetail cb; float w2[16]; alCameraMvpFromVecs(cv0, cv1, fr.reg[6], fr.reg[7], rz, bvb, 1280, 720, w2, &cb); wallStripViewMatrix(cb, viewB); }
        for (auto& s : srs) {
            ALMatrix M; wallStripNode(s.c.pa, s.c.pb, (s.c.wid & 1) != 0, bvb, M);
            float F[16]; wallStripMvp(cam.vp, M, s.L, F);
            int n = 0; for (int i = 0; i < 16; ++i) if (bb(F[i]) == s.want[i] || (((bb(F[i]) | s.want[i]) & 0x7fffffffu) == 0)) ++n;
            const bool mOk = n == 16; mvpOk += mOk;
            if (std::getenv("LAB_VAR") && !mOk) {
                // variants of the strip's position / rotation chain, on the failing strips
                const ALVector c{s.c.pa[0], s.c.pa[1], s.c.pa[2]}, n{s.c.pb[0], s.c.pb[1], s.c.pb[2]};
                ALVector zdir, org; const bool odd = (s.c.wid & 1) != 0;
                if (!odd) { sceVu0SubVector(zdir, c, n); org = n; } else { sceVu0SubVector(zdir, n, c); org = c; }
                ALMatrix B; zVectorToMatrix(zdir, B);
                ALQuat q; quatAssign(q, B); ALMatrix Mq; alMatrixAssignQuat(Mq, q);
                int okv[6] = {0, 0, 0, 0, 0, 0};
                for (int v = 0; v < 6; ++v) {
                    ALVector rr;
                    const ALVector r5{0.0f, 0.0f, 5.0f};
                    if (v == 0) sceVu0ApplyMatrix(rr, B, r5);
                    else if (v == 1) sceVu0ApplyMatrix(rr, Mq, r5);                      // rotated by the quaternion's matrix
                    else if (v == 2) { rr.x = B.m[0][2] * 5.0f; rr.y = B.m[1][2] * 5.0f; rr.z = B.m[2][2] * 5.0f; }
                    else if (v == 3) { ALVector zn; sceVu0Normalize(zn, zdir); rr.x = zn.x * 5.0f; rr.y = zn.y * 5.0f; rr.z = zn.z * 5.0f; }
                    else { sceVu0ApplyMatrix(rr, B, r5); }
                    ALMatrix M = Mq;
                    const ALVector orgRel{org.x - bvb[0], org.y - bvb[1], org.z - bvb[2]};
                    M.m[0][3] = rr.x + orgRel.x; M.m[1][3] = rr.y + orgRel.y; M.m[2][3] = rr.z + orgRel.z;
                    if (v == 5) { M.m[0][3] = (rr.x + org.x) - bvb[0]; M.m[1][3] = (rr.y + org.y) - bvb[1]; M.m[2][3] = (rr.z + org.z) - bvb[2]; }
                    if (v == 4) { M.m[0][3] = (rr.x - bvb[0]) + org.x; M.m[1][3] = (rr.y - bvb[1]) + org.y; M.m[2][3] = (rr.z - bvb[2]) + org.z; }
                    float F2[16]; wallStripMvp(cam.vp, M, s.L, F2);
                    int n2 = 0; for (int i = 12; i < 16; ++i) n2 += bb(F2[i]) == s.want[i];
                    okv[v] = n2;
                }
                std::printf("   VAR odd %d trans-entries exact: B %d  Mq %d  B*5 %d  zn*5 %d  (rr+org)-bv %d  (rr-bv)+org %d\n", odd, okv[0], okv[1], okv[2], okv[3], okv[5], okv[4]);
            }
            if (std::getenv("LAB_POSY") && !mOk) {
                // which pos.y (+-6 ulp) reproduces the recorded y translation?
                const ALVector c{s.c.pa[0], s.c.pa[1], s.c.pa[2]}, n{s.c.pb[0], s.c.pb[1], s.c.pb[2]};
                ALVector zdir, org; const bool odd = (s.c.wid & 1) != 0;
                if (!odd) { sceVu0SubVector(zdir, c, n); org = n; } else { sceVu0SubVector(zdir, n, c); org = c; }
                ALMatrix B; zVectorToMatrix(zdir, B);
                ALMatrix M; wallStripNode(s.c.pa, s.c.pb, odd, bvb, M);
                const float y0 = M.m[1][3];
                int hit = 99;
                for (int d = -8; d <= 8; ++d) {
                    ALMatrix M2 = M; M2.m[1][3] = fb(bb(y0) + d);
                    float F2[16]; wallStripMvp(cam.vp, M2, s.L, F2);
                    if (bb(F2[13]) == s.want[13]) { hit = d; break; }
                }
                const double exact = (double)org.y - (double)bvb[1] + 5.0 * (double)B.m[1][2];
                std::printf("   POSY frame %d odd %d: pos.y %.9g (bits %08x) correcting ulp %d  ; exact double %.12g  ; org.y %.9g bv.y %.9g rr.y %.9g\n", fr.swap, odd, y0, bb(y0), hit, exact, org.y, bvb[1], 5.0f * B.m[1][2]);
            }
            if (std::getenv("LAB_DIAG") && std::getenv("LAB_DIAG_ALL") && mOk) std::printf("   pass: wid %d pack %d cur (%.3f %.3f %.3f) rel to bv (%.2f %.2f %.2f)\n", s.c.wid, s.c.nn, s.c.pa[0], s.c.pa[1], s.c.pa[2], s.c.pa[0] - bvb[0], s.c.pa[1] - bvb[1], s.c.pa[2] - bvb[2]);
            if (std::getenv("LAB_DIAG") && !mOk) {
                std::printf("   fail: wid %d odd %d pack %d rot-exact %d/12 trans ulp diff:", s.c.wid, s.c.wid & 1, s.c.nn, 0);
                int rot = 0; for (int i = 0; i < 12; ++i) rot += bb(F[i]) == s.want[i];
                for (int r = 0; r < 4; ++r) { int32_t g = (int32_t)bb(F[12 + r]), w = (int32_t)s.want[12 + r]; if (g < 0) g = -(g & 0x7fffffff); if (w < 0) w = -(w & 0x7fffffff); std::printf(" %d", g - w); }
                std::printf("  (rot %d/12) cur (%.3f %.3f %.3f) rel to bv (%.2f %.2f %.2f)\n", rot, s.c.pa[0], s.c.pa[1], s.c.pa[2], s.c.pa[0] - bvb[0], s.c.pa[1] - bvb[1], s.c.pa[2] - bvb[2]);
            }
            const float z = wallStripViewZ(viewB, s.c.pa, bvb);
            float a128 = 0; bool aOk = false;
            if (wirealpha::stripAlpha8(z, 135.0f * 0.75f, &a128)) aOk = bb(a128 * 0.0078125f) == s.aWant;
            alphaOk += aOk;
        }
        totStrips += (int)srs.size(); totMvp += mvpOk; totAlpha += alphaOk;
        if (std::getenv("LAB_SECOND") && mvpOk < (int)srs.size() && mvpOk > 0) {
            // the strips the best BaseVector does not reproduce: do they share another one?
            std::vector<Strip> left;
            for (auto& s2 : srs) {
                ALMatrix M; wallStripNode(s2.c.pa, s2.c.pb, (s2.c.wid & 1) != 0, bvb, M);
                float F[16]; wallStripMvp(cam.vp, M, s2.L, F);
                int n = 0; for (int i = 0; i < 16; ++i) if (bb(F[i]) == s2.want[i]) ++n;
                if (n != 16) left.push_back(s2);
            }
            const std::vector<Strip> keep = srs; srs = left; if (srs.size() > 10) srs.resize(10);
            int ba = -1, bt = -1, ox = 0, oy = 0, oz = 0;
            for (int dx = -4; dx <= 4; ++dx) for (int dz = -4; dz <= 4; ++dz) for (int dy = -1200; dy <= 1200; ++dy) {
                const float b3[3] = {fb(fr.bv[0] + dx), fb(fr.bv[1] + dy), fb(fr.bv[2] + dz)};
                int all; const int tx = evalBv(b3, &all);
                if (all > ba || (all == ba && tx > bt)) { ba = all; bt = tx; ox = dx; oy = dy; oz = dz; }
            }
            std::printf("   SECOND search for the %zu leftover strips: best offset (%+d %+d %+d) -> %d/%zu translation-exact\n", left.size(), ox, oy, oz, ba, srs.size());
            srs = keep;
        }
        std::printf("frame %d %s: %zu direct strips; BaseVector offset (%+d %+d %+d) ulp; uMVPMatrix 16/16 exact %d, uColor.a exact %d\n", fr.swap, fr.set.c_str(), srs.size(), bdx, bdy, bdz, mvpOk, alphaOk);
        // merged strips: baked vertices among the original's merged positions
        int bakeFull = 0;
        std::vector<std::string> bakeLines;
        auto mit = mrec.find(fr.swap);
        if (mit != mrec.end()) {
            std::set<std::tuple<int, uint32_t, uint32_t, uint32_t, int>> seen;
            for (auto& c : cands) {
                ALMatrix M, Lm, C; wallStripNode(c.pa, c.pb, (c.wid & 1) != 0, bvb, M);
                const auto& bn = modelBounds(L, c.nn, c.model); wallStripModelL(bn.data(), Lm);
                wallStripBakeMatrix(bvb, M, Lm, C);
                std::vector<std::array<uint32_t, 3>> outs; int hits = 0;
                auto bake = [&](const int raw[3]) { float r[3] = {(float)raw[0], (float)raw[1], (float)raw[2]}, o[3]; wallStripBakeVertex(C, r, o); std::array<uint32_t, 3> k = {bb(o[0]), bb(o[1]), bb(o[2])}; outs.push_back(k); hits += mit->second.count(k) ? 1 : 0; };
                for (auto& r : kRaw0) bake(r);
                for (auto& r : kRaw1) bake(r);
                if (hits != 12) continue;
                if (!seen.insert({c.nn, bb(c.pa[0]), bb(c.pa[1]), bb(c.pa[2]), c.wid & 1}).second) continue;
                ++bakeFull;
                if (bakeLines.size() < 2) {
                    int vi = 0;
                    for (auto& r : kRaw0) { char b[400]; std::snprintf(b, sizeof b, "    {%d, {0x%08x, 0x%08x, 0x%08x}, {0x%08x, 0x%08x, 0x%08x}, %d, {0x%08x, 0x%08x, 0x%08x, 0x%08x}, {%d, %d, %d}, {0x%08x, 0x%08x, 0x%08x}},\n", fr.swap, bb(c.pa[0]), bb(c.pa[1]), bb(c.pa[2]), bb(c.pb[0]), bb(c.pb[1]), bb(c.pb[2]), c.wid & 1, bb(bn[0]), bb(bn[1]), bb(bn[2]), bb(bn[3]), r[0], r[1], r[2], outs[vi][0], outs[vi][1], outs[vi][2]); bakeLines.push_back(b); ++vi; if (vi >= 4) break; }
                }
            }
            std::printf("   merged: %d distinct strips with all 12 baked vertices found among the original's %zu merged wire positions\n", bakeFull, mit->second.size());
        }
        if (emit && bestAll == (int)srs.size() && mvpOk == (int)srs.size() && alphaOk == (int)srs.size()) {
            char b[512];
            std::snprintf(b, sizeof b, "    {%d, {0x%08x, 0x%08x, 0x%08x}, {0x%08x, 0x%08x, 0x%08x}, 0x%08x, 0x%08x, 0x%08x, 0x%08x, {0x%08x, 0x%08x, 0x%08x}},\n", fr.swap, bb(cv0[0]), bb(cv0[1]), bb(cv0[2]), bb(cv1[0]), bb(cv1[1]), bb(cv1[2]),
                          bb(fr.reg[6]), bb(fr.reg[7]), bb(fr.reg[8]), bb(fr.reg[9]), bb(bvb[0]), bb(bvb[1]), bb(bvb[2]));
            emFrames.push_back(b);
            int taken = 0;
            for (auto& s : srs) {
                if (taken >= 4) break;
                std::string line = "    {" + std::to_string(fr.swap) + ", {";
                char t[64];
                for (int k = 0; k < 3; ++k) { std::snprintf(t, sizeof t, "%s0x%08x", k ? ", " : "", bb(s.c.pa[k])); line += t; }
                line += "}, {";
                for (int k = 0; k < 3; ++k) { std::snprintf(t, sizeof t, "%s0x%08x", k ? ", " : "", bb(s.c.pb[k])); line += t; }
                line += "}, " + std::to_string(s.c.wid & 1) + ", {";
                for (int k = 0; k < 4; ++k) { std::snprintf(t, sizeof t, "%s0x%08x", k ? ", " : "", bb(s.bnd[k])); line += t; }
                line += "}, {";
                for (int k = 0; k < 16; ++k) { std::snprintf(t, sizeof t, "%s0x%08x", k ? ", " : "", s.want[k]); line += t; }
                std::snprintf(t, sizeof t, "}, 0x%08x},\n", s.aWant); line += t;
                emCases.push_back(line);
                ++taken;
            }
            for (auto& bl : bakeLines) emBake.push_back(bl);
        }
    }
    std::printf("TOTAL direct strips %d: uMVPMatrix 16/16 %d, uColor.a %d\n", totStrips, totMvp, totAlpha);
    if (emit) {
        std::fprintf(emit, "static const WallStripFrame kWallStripFrames[] = {\n"); for (auto& l : emFrames) std::fputs(l.c_str(), emit); std::fprintf(emit, "};\n");
        std::fprintf(emit, "static const WallStripCase kWallStripCases[] = {\n"); for (auto& l : emCases) std::fputs(l.c_str(), emit); std::fprintf(emit, "};\n");
        std::fprintf(emit, "static const WallBakeCase kWallBakeCases[] = {\n"); for (auto& l : emBake) std::fputs(l.c_str(), emit); std::fprintf(emit, "};\n");
        std::fclose(emit);
    }
    return 0;
}
