// car_mask_sample.cpp — decode a train atlas .aar's EC1A alpha plane and print
// the mask (alpha/17 0..15 nibble → byte) statistics over a UV box.
//   car_mask_sample <ArchiveTexD.aar> <u0> <u1> <v0> <v1>
#include "assets/texture_mesh.h"
#include "assets/asset_pipeline.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <vector>

int main(int argc, char** argv) {
    if (argc < 6) return 2;
    const float u0 = (float)std::atof(argv[2]), u1 = (float)std::atof(argv[3]);
    const float v0 = (float)std::atof(argv[4]), v1 = (float)std::atof(argv[5]);
    std::ifstream f(argv[1], std::ios::binary);
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (dgf::allzHeaderCheck(raw.data(), raw.size()) > 0) raw = dgf::allzDecompress(raw.data(), raw.size());
    auto entries = dgf::loadAlar(raw.data(), raw.size());
    if (entries.empty()) return 1;
    auto atx = dgf::extractAlarEntry(raw.data(), raw.size(), entries[0]);
    auto children = dgf::walkAltxChildren(atx.data(), atx.size());
    if (children.empty()) return 1;
    dgf::AligEtc1Image img;
    if (!dgf::decodeAligEc1aEtc1Mask(atx.data(), atx.size(), children[0].aligOffset, img)) {
        std::fprintf(stderr, "mask decode failed\n");
        return 1;
    }
    std::printf("decoded %dx%d maskR8=%zu\n", img.width, img.height, img.ec1aMaskR8.size());
    int x0 = (int)(u0 * img.width), x1 = (int)(u1 * img.width);
    int y0 = (int)(v0 * img.height), y1 = (int)(v1 * img.height);
    long n = 0, opaque = 0, zero = 0;
    double sum = 0;
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) {
            size_t o = (size_t)y * img.width + x;
            if (o >= img.ec1aMaskR8.size()) continue;
            uint8_t a = img.ec1aMaskR8[o];
            ++n; sum += a;
            if (a >= 175) ++opaque;
            if (a == 0) ++zero;
        }
    if (n)
        std::printf("box u=[%.3f..%.3f] v=[%.3f..%.3f] texels=%ld meanA=%.1f opaque(>=175)=%.3f zeroA=%.3f\n",
                    u0, u1, v0, v1, n, sum / n, (double)opaque / n, (double)zero / n);
    return 0;
}
