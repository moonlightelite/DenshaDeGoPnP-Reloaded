#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "render/bg_renderer.h"
#include "assets/cd_file_table.h"
#include <cstdio>
#include <cstring>

int main() {
    using namespace dgf;
    bgstate::g_automd[0] = {};
    bgstate::g_mdglobal[0] = {};
    bgstate::g_tgtCol[0] = bgstate::g_tgtCol[1] = bgstate::g_tgtCol[2] = 0;
    _com_autobgpic_menu();
    auto& cycle = bgstate::g_automd[0];
    if (cycle.index != 0x56 || cycle.countdown != 4 || cycle.thenId != 0x3c0 ||
        cycle.mode != 0 || cycle.randmax != 0 || cycle.counter < 0 || cycle.counter >= 4 ||
        bgstate::g_tgtCol[0] != 0x4c || bgstate::g_tgtCol[1] != 0x50 ||
        bgstate::g_tgtCol[2] != 0x38) {
        std::fprintf(stderr, "FAIL: normal menu did not initialize native photo cycle and tint\n");
        return 1;
    }
    const int first = cycle.counter;
    for (int photo = 0; photo < 5; ++photo) {
        procAutoBgPic(0, 0, 0, 0, 0, 0);
        const int expected = 0x56 + (first + photo) % 4;
        if (bgstate::g_mdglobal[0].picIdx != expected ||
            bgstate::g_mdglobal[0].queueReq != 1 || cycle.mode != 0x3c0) {
            std::fprintf(stderr, "FAIL: menu photo cycle request %d\n", photo);
            return 1;
        }
        char path[64];
        std::snprintf(path, sizeof(path), "cddata/menu/bg/menu_bg%d.txm", expected - 0x56);
        if (std::strcmp(kCdFileNames[expected], path) != 0) return 1;
        for (int frame = 0; frame < 0x3c0; ++frame)
            procAutoBgPic(0, 0, 0, 0, 0, 0);
    }
    std::puts("PASS: native menu photograph requests, wrap, cadence, and tint");
}
