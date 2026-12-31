// oki_names.cpp: print "id<TAB>name" of every entry of a line's oki model archive (Data/<Line>Model.aar), for tools/lane/oki_bits.py --names FILE
// (the class tables of the oki audit are by name stem: r14_bo = buildings, bl_st / *_st*hm* = station structures, ...).
// Build: g++ -O1 -std=c++17 -I src tools/lane/oki_names.cpp -o oki_names ; run: oki_names Data/YamanoteAModel.aar > names_yamA.tsv
#include <cstdio>
#include <fstream>

#include "assets/alar.h"
#include "assets/file_slurp.h"

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s Data/XModel.aar\n", argv[0]);
        return 2;
    }
    std::ifstream f(argv[1], std::ios::binary);
    auto bytes = dgf::slurp(f);
    auto entries = dgf::loadAlar(bytes.data(), bytes.size());
    for (const auto& e : entries) std::printf("%u\t%s\n", e.id, e.name.c_str());
    return 0;
}
