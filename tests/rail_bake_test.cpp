// rail_bake_test.cpp - the world bake of the track's authored models (RailModelRenderer, src/render/rail_models.h; src/graphics/oki_bake.h railNodeMatrix).
//
// trRilRendRail (0x205de4) / trRilRendRailSub (0x2063dc) queue one DALModelAdd per run: {position = the run midpoint minus BaseVector, quaternion = ALQuatImp::Assign of the run's
// ZVectorToMatrix (Decompose'd for a partial or far run), scale vector + flag +0x50}. DALModelExecCommand 0x19be54 puts them into the node, AL3DQuatPosture::CalcLocalMatrix 0x2cca38 forms
// AssignQuat(q) [* ScalingMV 0x287974 when the scale flag is set] with the translation, and ALVertexListImpShaderIndexGLES::DrawBind 0x38d7f0 bakes the mesh's s16 integers through
// C = (Binv * A) * L into the merged world buffer.
//
// (1) Data: instances of the port's dump (DGF_RAIL_DUMP) of Tokaido 44 / Osaka 32 / Yamanote 01 (main window and sub-rail spans, full and scaled runs, every token that occurred) whose
//     every baked vertex is a bit-exact member of the ORIGINAL's merged world vertex set (tests/rail_bake_data.h, cut by tools/lane/mk_rail_bake_data.py): the bake chain must reproduce the
//     original's three coordinates bit for bit.
// (2) Structure: the node matrix of a scaled instance has every rotation column multiplied by its scale component (ScalingMV), the translation is the instance's rel; an unscaled instance
//     leaves the rotation block as AssignQuat made it.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "../src/graphics/oki_bake.h"
#include "rail_bake_data.h"

using namespace dgf::gfx;

static float fb(uint32_t u) { float f; std::memcpy(&f, &u, 4); return f; }
static uint32_t bb(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }
static int g_fail = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_fail; std::printf("[FAIL] " __VA_ARGS__); std::printf("\n"); } } while (0)

int main() {
    // (1) the original's vertices
    int vtotal = 0, vbad = 0;
    for (int i = 0; i < kRailBakeCaseCount; ++i) {
        const RailBakeCase& c = kRailBakeCases[i];
        ALQuat q;
        q.x = fb(c.quat[0]); q.y = fb(c.quat[1]); q.z = fb(c.quat[2]); q.w = fb(c.quat[3]);
        const float scale[3] = {fb(c.scale[0]), fb(c.scale[1]), fb(c.scale[2])};
        const float rel[3] = {fb(c.rel[0]), fb(c.rel[1]), fb(c.rel[2])};
        const float bv[3] = {fb(c.bv[0]), fb(c.bv[1]), fb(c.bv[2])};
        const float off[3] = {fb(c.posOff[0]), fb(c.posOff[1]), fb(c.posOff[2])};
        ALMatrix A;
        railNodeMatrix(q, c.scaled != 0, scale, rel, A);
        OkiBake C;
        okiBakeMatrix(A, bv, fb(c.posScale), off, C);
        int bad = 0;
        for (int k = 0; k < c.nv; ++k) {
            const RailBakeVertex& v = kRailBakeVerts[c.first + k];
            float w[3];
            okiBakeVertex(C, v.raw, w);
            for (int a = 0; a < 3; ++a) {
                if (bb(w[a]) != v.want[a]) ++bad;
            }
        }
        vtotal += c.nv;
        vbad += bad;
        CHECK(bad == 0, "%s: %d of %d coordinates differ from the original's merged vertex bits", c.tag, bad, 3 * c.nv);
    }
    CHECK(kRailBakeCaseCount >= 20 && vtotal >= 1000, "the data set is too small (%d cases, %d vertices)", kRailBakeCaseCount, vtotal);
    std::printf("rail bake: %d instances, %d vertices against the original's bits, %d coordinates wrong\n", kRailBakeCaseCount, vtotal, vbad);

    // (2) structure
    {
        ALQuat q;
        q.x = 0.0f; q.y = 0.38268343f; q.z = 0.0f; q.w = 0.9238795f;   // 45 degrees about y
        const float sc[3] = {1.0f, 1.0f, 0.5f};
        const float rel[3] = {3.0f, -1.0f, 7.5f};
        ALMatrix R0, A0, A1;
        alMatrixAssignQuat(R0, q);
        railNodeMatrix(q, false, sc, rel, A0);
        railNodeMatrix(q, true, sc, rel, A1);
        for (int i = 0; i < 3; ++i) {
            for (int j = 0; j < 3; ++j) {
                CHECK(bb(A0.m[i][j]) == bb(R0.m[i][j]), "unscaled node matrix [%d][%d] must be AssignQuat's", i, j);
                CHECK(bb(A1.m[i][j]) == bb(sc[j] * R0.m[i][j]), "scaled node matrix [%d][%d] must be scale_j * AssignQuat", i, j);
            }
            CHECK(bb(A0.m[i][3]) == bb(rel[i]) && bb(A1.m[i][3]) == bb(rel[i]), "node translation %d", i);
        }
    }
    if (g_fail) {
        std::printf("rail_bake_test: %d FAILED\n", g_fail);
        return 1;
    }
    std::printf("rail_bake_test: all checks passed\n");
    return 0;
}
