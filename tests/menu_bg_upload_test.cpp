// menu_bg_upload_test.cpp - the menu photographs menu_bg0..3 (BgPic textures, CD ids 0x56..0x59) as the ORIGINAL uploads them.
//
// The GL recorder (tools/gldraw_trace.c, tools/lane/orig_gldt_2d.sh MODE menus on the RPi5, 2026-11-11) tokenises every glTexImage2D payload of the original with fast64
// (FNV-like multiply-xorshift over the bytes plus the length). The photographs the original shows in its TOP menu / line lists / Options are 600x420 RGBA8 uploads with
//     menu_bg3 -> tok 2b84861a58228b68        menu_bg0 -> tok e124353573b57b8f
// (menu_bg1 / menu_bg2 were not shown in the captured flows and are not checked.)
// decodeBgPicTxmToRgba (T8 palette unswizzled like CreateALTexture 0x197a2c, palette alpha 0x80 -> 255) must reproduce these payloads; the plain decode (the port's old call)
// differs in 111628 of 252000 texels by up to 16 levels. Needs the game data (DGF_DATA_DIR or the lane's default); exit 77 (CMake SKIP_RETURN_CODE) without it.
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "assets/texture_mesh.h"

static uint64_t fast64(const void* data, size_t n) {
    const unsigned char* p = (const unsigned char*)data;
    uint64_t h = 0x9E3779B97F4A7C15ULL ^ (uint64_t)n;
    size_t i = 0;
    for (; i + 8 <= n; i += 8) {
        uint64_t w;
        std::memcpy(&w, p + i, 8);
        h = (h ^ w) * 0xFF51AFD7ED558CCDULL;
        h ^= h >> 32;
    }
    uint64_t t = 0;
    for (size_t k = 0; i + k < n; ++k) t |= (uint64_t)p[i + k] << (8 * k);
    h = (h ^ t) * 0xC4CEB9FE1A85EC53ULL;
    h ^= h >> 29;
    return h;
}

int main() {
    const char* env = std::getenv("DGF_DATA_DIR");
    const std::vector<std::string> roots = {env ? env : "", "$HOME/dgf_orig_run/Data", "Data", "../Data", "$HOME/code/dgtyp3zzzz.tar/Data"};
    struct Want { int n; uint64_t tok; };
    const Want want[] = {{3, 0x2b84861a58228b68ULL}, {0, 0xe124353573b57b8fULL}};
    int failures = 0, checked = 0;
    for (const Want& w : want) {
        std::vector<uint8_t> raw;
        for (const std::string& r : roots) {
            if (r.empty()) continue;
            std::ifstream f(r + "/cddata/menu/bg/menu_bg" + std::to_string(w.n) + ".txm", std::ios::binary);
            if (!f) continue;
            raw.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
            break;
        }
        if (raw.empty()) continue;
        auto [width, height, rgba] = dgf::decodeBgPicTxmToRgba(raw.data(), raw.size());
        const uint64_t got = fast64(rgba.data(), rgba.size());
        auto [w0, h0, plain] = dgf::decodeTxmToRgba(raw.data(), raw.size());
        const uint64_t old = fast64(plain.data(), plain.size());
        std::printf("menu_bg%d: %dx%d tok %016llx (the original's %016llx; the plain decode %016llx)\n", w.n, width, height, (unsigned long long)got, (unsigned long long)w.tok, (unsigned long long)old);
        ++checked;
        if (got != w.tok) { std::printf("FAIL menu_bg%d does not reproduce the original's upload\n", w.n); ++failures; }
        if (old == w.tok) { std::printf("FAIL menu_bg%d: the plain decode equals the upload (the test would not tell the swizzle)\n", w.n); ++failures; }
    }
    if (checked == 0) { std::printf("SKIPPED (no game data)\n"); return 77; }
    std::printf("%s (%d failures)\n", failures ? "FAILED" : "all passed", failures);
    return failures ? 1 : 0;
}
