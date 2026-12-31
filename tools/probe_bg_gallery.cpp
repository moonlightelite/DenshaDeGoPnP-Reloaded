// probe_bg_gallery.cpp — decode BGTexture.aar gallery: names, dims, and dump
// named entries to PPM (DGF-probe equivalent, offline).
#include "assets/alar.h"
#include "assets/texture_mesh.h"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    const std::string path = argc > 1 ? argv[1] : "Data/BGTexture.aar";
    const std::string dumpName = argc > 2 ? argv[2] : "";
    std::ifstream f(path, std::ios::binary);
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)),
                             std::istreambuf_iterator<char>());
    auto entries = dgf::loadAlar(raw.data(), raw.size());
    printf("%s: %zu entries\n", path.c_str(), entries.size());
    for (size_t i = 0; i < entries.size(); ++i) {
        try {
            auto atx = dgf::extractAlarEntry(raw.data(), raw.size(), entries[i]);
            auto children = dgf::walkAltxChildren(atx.data(), atx.size());
            if (children.empty()) continue;
            dgf::AligEtc1Image img;
            bool ok = dgf::decodeAligEtc1Mip0(atx.data(), atx.size(),
                                              children[0].aligOffset, img);
            if (!ok)
                ok = dgf::decodeAligEc1aMip0(atx.data(), atx.size(),
                                             children[0].aligOffset, img);
            if (!ok || img.width <= 0) { printf("  %zu: %s (undecoded)\n", i, entries[i].name.c_str()); continue; }
            printf("  %zu: %-28s %dx%d\n", i, entries[i].name.c_str(), img.width, img.height);
            if (!dumpName.empty()) {
                std::string base = entries[i].name;
                if (base.size() > 4 && base.compare(base.size() - 4, 4, ".atx") == 0)
                    base = base.substr(0, base.size() - 4);
                if (base == dumpName) {
                    std::string out = "/tmp/ab_x/bg_" + base + ".ppm";
                    std::ofstream of(out, std::ios::binary);
                    if (!img.rgb8.empty()) {
                        of << "P6\n" << img.width << " " << img.height << "\n255\n";
                        of.write(reinterpret_cast<const char*>(img.rgb8.data()), img.rgb8.size());
                        printf("    -> %s\n", out.c_str());
                    }
                }
            }
        } catch (std::exception& ex) {
            printf("  %zu: %s ERR %s\n", i, entries[i].name.c_str(), ex.what());
        }
    }
    return 0;
}
