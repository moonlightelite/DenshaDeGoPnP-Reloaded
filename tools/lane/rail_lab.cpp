// rail_lab.cpp - hypothesis generator: every full-run rail instance trRilRendRail / trRilRendRailSub COULD emit for a record i of a table (run of n = the tier stride records,
// tier 0..5), baked through the DrawBind chain; written to a file for tools like hyp_check.py to find which hypotheses exist in the ORIGINAL's merged world vertex set.
// usage: rail_lab DATADIR MAPDIR PACKFILE BVX BVY BVZ RADIUS OUT
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "../../src/render/rail_models.h"

using namespace dgf;

static std::vector<uint8_t> readFile(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

int main(int argc, char** argv) {
    if (argc < 9) return 2;
    const std::string dir = argv[1], md = argv[2], pack = argv[3];
    const float bv[3] = {static_cast<float>(atof(argv[4])), static_cast<float>(atof(argv[5])), static_cast<float>(atof(argv[6]))};
    const float radius = static_cast<float>(atof(argv[7]));
    std::FILE* out = std::fopen(argv[8], "wb");
    std::vector<std::vector<uint8_t>> keep;
    std::vector<uint8_t> raw = readFile(dir + "/cddata/mapdata/" + md + "/map.dat");
    uint32_t magic = 0;
    std::memcpy(&magic, raw.data(), 4);
    keep.push_back(magic == kAllzMagic ? allzDecompress(raw.data(), raw.size()) : raw);
    DatContainer c = parseDat(keep[0].data(), keep[0].size());
    keep.push_back(c.getEntryData(2));
    DatContainer mw = parseDat(keep.back().data(), keep.back().size());
    std::vector<uint8_t> e3 = c.getEntryData(3);
    RailModelTable rmt = parseRailModelTable(e3.data(), e3.size());
    std::vector<uint8_t> aar = readFile(dir + "/" + railModelArchiveName(md));
    RailModelBank bank;
    bank.load(railLineKindForMapDir(md), aar.data(), aar.size(), static_cast<int>(mw.entryCount));
    std::vector<uint8_t> praw = readFile(dir + "/cddata/mapdata/" + md + "/" + pack);
    std::memcpy(&magic, praw.data(), 4);
    std::vector<uint8_t> pdec = magic == kAllzMagic ? allzDecompress(praw.data(), praw.size()) : praw;
    DatContainer pc = parseDat(pdec.data(), pdec.size());
    AreaPackData ap = parseAreaPack(pc);
    std::fprintf(stderr, "rails %zu sub %zu modelMax %d tokens %d\n", ap.railTable.entries.size(), ap.subRailTable.entries.size(), bank.modelMax(), bank.tokenCount());
    // combined table (main then sub)
    std::vector<RailTableEntry> all = ap.railTable.entries;
    const size_t railMax = all.size();
    for (const auto& e : ap.subRailTable.entries) {
        RailTableEntry r;
        std::memcpy(&r, &e, sizeof(r));
        all.push_back(r);
    }
    if (const char* rd = std::getenv("RECDUMP")) {
        int lo = 0, hi = 0;
        std::sscanf(rd, "%d:%d", &lo, &hi);
        for (int i = lo; i < hi && i < static_cast<int>(all.size()); ++i)
            std::printf("%d %.6f %.6f %.6f %d\n", i, all[i].x, all[i].y, all[i].z, all[i].railTypeAndFlags);
        return 0;
    }
    long nout = 0;
    for (size_t i = 0; i + 40 < all.size(); ++i) {
        const RailTableEntry& r0 = all[i];
        const float dx = r0.x - bv[0], dy = r0.y - bv[1], dz = r0.z - bv[2];
        if (std::sqrt(dx * dx + dy * dy + dz * dz) > radius) continue;
        const bool sub = i >= railMax;
        const size_t tabEnd = sub ? all.size() : railMax;
        for (int tier = 0; tier < 6; ++tier) {
            const gfx::RailTier& T = gfx::kRailTier[tier];
            const int n = T.tierStride;
            if (i + n >= tabEnd) continue;
            const int type = r0.railTypeAndFlags & 0x3ff;
            bool same = true;
            for (int k = 1; k < n && same; ++k) same = (all[i + k].railTypeAndFlags & 0x3ff) == type;
            if (n >= 2 && !same) continue;
            const RailTableEntry& e = all[i + n];
            const int bit12 = (r0.railTypeAndFlags >> 12) & 1;
            const int iVar8 = type * 4 + bit12;
            const int iVar4 = tier + iVar8 * 4;
            int modelIdx = -1;
            if (iVar4 < static_cast<int>(rmt.shortCount)) {
                const size_t off = (tier < 4) ? static_cast<size_t>(2 * iVar4) : static_cast<size_t>(iVar8 * 8 + 6);
                modelIdx = gfx::readInt16At(rmt.entries.data(), off);
            }
            if (modelIdx < 0 || modelIdx >= bank.modelMax()) continue;
            const RailMesh* mesh = bank.meshForToken(bank.tokenData()[modelIdx]);
            if (!mesh || !mesh->rawValid) continue;
            ALVector orient{r0.x - e.x, (r0.y + 0.005f) - e.y, r0.z - e.z};
            ALMatrix rot;
            zVectorToMatrix(orient, rot);
            ALVector zOff{0.0f, 0.0f, T.segLen};
            ALVector zOffRot;
            sceVu0ApplyMatrix(zOffRot, rot, zOff);
            ALVector pos{(e.x - bv[0]) + zOffRot.x, (e.y - bv[1]) + zOffRot.y, (e.z - bv[2]) + zOffRot.z};
            ALQuat q;
            ALVector scale{1, 1, 1};
            bool scaled = false;
            if (tier < 4) {
                quatAssign(q, rot);
            } else {
                rot.m[0][2] = rot.m[0][2] + rot.m[0][2];
                rot.m[1][2] = rot.m[1][2] + rot.m[1][2];
                rot.m[2][2] = rot.m[2][2] + rot.m[2][2];
                rot.m[0][2] *= (float)(tier - 3);
                rot.m[1][2] *= (float)(tier - 3);
                rot.m[2][2] *= (float)(tier - 3);
                ALMatrix rotOut;
                matrixDecompose(scale, rotOut, rot);
                const bool eq = vectorIsEquals(scale, ALVector{1.0f, 1.0f, 1.0f}, 0.0001f);
                quatAssign(q, rotOut);
                scaled = !eq;
            }
            const float sc[3] = {scale.x, scale.y, scale.z};
            const float rel[3] = {pos.x, pos.y, pos.z};
            ALMatrix A;
            gfx::railNodeMatrix(q, scaled, sc, rel, A);
            gfx::OkiBake C;
            gfx::okiBakeMatrix(A, bv, mesh->posScale, mesh->posOff, C);
            const uint32_t nv = static_cast<uint32_t>(mesh->triangleCount() * 3);
            const uint32_t hdr[6] = {static_cast<uint32_t>(i), sub ? 1u : 0u, static_cast<uint32_t>(tier), static_cast<uint32_t>(type), static_cast<uint32_t>(modelIdx), nv};
            std::fwrite(hdr, 4, 6, out);
            std::vector<float> baked(nv * 3);
            for (uint32_t vi = 0; vi < nv; ++vi) {
                const int16_t rw[3] = {mesh->rawPos[vi * 3], mesh->rawPos[vi * 3 + 1], mesh->rawPos[vi * 3 + 2]};
                gfx::okiBakeVertex(C, rw, &baked[vi * 3]);
            }
            std::fwrite(baked.data(), 4, baked.size(), out);
            ++nout;
        }
    }
    std::fclose(out);
    std::fprintf(stderr, "%ld hypotheses\n", nout);
    return 0;
}
