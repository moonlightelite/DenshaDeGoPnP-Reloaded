// car_band_uv.cpp — per-part UV cell ranges + the under-frame class of one car
// slot of a train <Archive>.aar. Audit tool for the undercarriage three-way audit.
//   car_band_uv <Archive.aar> <slot>
#include "assets/texture_mesh.h"
#include "assets/train_model.h"
#include "assets/asset_pipeline.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    const int want = std::atoi(argv[2]);
    std::ifstream f(argv[1], std::ios::binary);
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (dgf::allzHeaderCheck(raw.data(), raw.size()) > 0) raw = dgf::allzDecompress(raw.data(), raw.size());
    dgf::TrainCarAmsMesh mesh;
    if (!dgf::decodeTrainCarAmsMesh(raw.data(), raw.size(), want, mesh)) {
        std::fprintf(stderr, "decode failed\n");
        return 1;
    }
    std::printf("verts=%zu tris=%zu spans=%zu underframe_bytes=%zu bodyIndexCount=%d\n",
                mesh.xyz.size() / 3, mesh.triangles.size() / 3, mesh.spans.size(),
                mesh.underframe.size(), mesh.bodyIndexCount);
    for (const auto& sp : mesh.spans) {
        float umin = 1e9f, umax = -1e9f, vmin = 1e9f, vmax = -1e9f;
        int under = 0, total = 0;
        for (int t = sp.first; t + 2 < sp.first + sp.count; t += 3) {
            ++total;
            if (t / 3 < (int)mesh.underframe.size() && mesh.underframe[t / 3]) ++under;
            for (int k = 0; k < 3; ++k) {
                int vi = mesh.triangles[t + k];
                if (2 * vi + 1 >= (int)mesh.uv.size()) continue;
                umin = std::min(umin, mesh.uv[2 * vi]);
                umax = std::max(umax, mesh.uv[2 * vi]);
                vmin = std::min(vmin, mesh.uv[2 * vi + 1]);
                vmax = std::max(vmax, mesh.uv[2 * vi + 1]);
            }
        }
        std::printf("part %-6s tris=%4d under=%4d uv u=[%.4f..%.4f] v=[%.4f..%.4f]\n",
                    sp.part.c_str(), total, under, umin, umax, vmin, vmax);
    }
    return 0;
}
