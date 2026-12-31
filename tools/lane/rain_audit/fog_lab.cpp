// fog_lab.cpp : what does the DAL node of a billboard (attr bit 25) object look like for the original's camera at Osaka 32 (ring frame 1852)?
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include "graphics/train_chain.h"
using namespace dgf::gfx;
static void pm(const char* n, const ALMatrix& m) {
    std::printf("%s\n", n);
    for (int r = 0; r < 3; ++r) std::printf("  %10.6f %10.6f %10.6f | %10.6f\n", m.m[r][0], m.m[r][1], m.m[r][2], m.m[r][3]);
}
int main() {
    ALMatrix44 V44;
    const ALVector eye{0.0f, 1.5f, 0.0f}, fwd{0.904375f, 0.0f, 0.426738f}, up{0.0f, -1.0f, 0.0f};
    sceVu0CameraMatrix(V44, eye, fwd, up);
    ALMatrix V;
    sceVu0UnitMatrix(V);
    for (int r = 0; r < 3; ++r) for (int c = 0; c < 4; ++c) V.m[r][c] = V44.m[r][c];
    pm("view (sceVu0CameraMatrix)", V);
    ALMatrix t;
    sceVu0TransposeMatrix(t, V);
    pm("transpose", t);
    ALMatrix local;
    sceVu0UnitMatrix(local);
    for (int r = 0; r < 3; ++r) { local.m[r][0] = t.m[r][0]; local.m[r][1] = -t.m[r][1]; local.m[r][2] = t.m[r][2]; }
    pm("local (Y col negated)", local);
    ALVector sc;
    ALMatrix rot;
    matrixDecompose(sc, rot, local);
    std::printf("scale %g %g %g\n", sc.x, sc.y, sc.z);
    pm("rot", rot);
    ALQuat q;
    quatAssign(q, rot);
    std::printf("q %g %g %g %g\n", q.x, q.y, q.z, q.w);
    ALMatrix M;
    alMatrixAssignQuat(M, q);
    pm("node", M);
    return 0;
}
