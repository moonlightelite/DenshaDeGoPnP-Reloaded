// dump_ams_soup.cpp — dump one oki .ams model's triangle soup + UVs to text
// (for offline rasterization against the plane atlas).
// usage: dump_ams_soup <area> <model> <out.txt>
#include "assets/alar.h"
#include "assets/ams_oki.h"
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>

int main(int argc, char** argv) {
    if (argc < 4) return 2;
    int area = std::atoi(argv[1]), mid = std::atoi(argv[2]);
    std::ifstream f("Data/YamanoteAModel.aar", std::ios::binary);
    std::vector<uint8_t> model((std::istreambuf_iterator<char>(f)),
                               std::istreambuf_iterator<char>());
    auto entries = dgf::loadAlar(model.data(), model.size());
    const dgf::ArchiveEntry* e = dgf::amsOkiEntry(entries, dgf::OkiLine::YamanoteA,
                                                  area, mid);
    if (!e) { std::fprintf(stderr, "no token\n"); return 1; }
    auto block = dgf::extractAlarEntry(model.data(), model.size(), *e);
    dgf::AmsOkiMesh m = dgf::decodeAmsOkiBlock(block.data(), block.size());
    std::ofstream of(argv[3]);
    of << "# tris=" << m.triangles << " texids0="
       << (m.textureIds.empty() ? 0 : m.textureIds[0]) << "\n";
    // soup: per triangle, 3 vertices (x,y,z,u,v)
    for (size_t tr = 0; tr * 9 + 8 < m.tris.size(); ++tr) {
        for (int k = 0; k < 3; ++k) {
            size_t xo = tr * 9 + 3 * k;
            size_t uo = tr * 4 + 2 * k;
            of << m.tris[xo] << " " << m.tris[xo + 1] << " " << m.tris[xo + 2]
               << " " << m.uv[uo] << " " << m.uv[uo + 1] << "\n";
        }
    }
    std::fprintf(stderr, "dumped %d tris\n", m.triangles);
    return 0;
}
