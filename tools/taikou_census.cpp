// tools/taikou_census.cpp — count the taikou-class event-table rows
// (selector 0xd2..0x135) across every shipped map.dat pack, the way the
// register's event censuses were produced (allz -> parseDat -> EventTable).
// Verifies the V14 data-gate claim about the "selector page 0x100+".
#include <cstdio>
#include <cstdint>
#include <vector>
#include <string>
#include <fstream>
#include <sstream>
#include <iterator>
#include "../src/assets/allz.h"
#include "../src/assets/dat_loader.h"
#include "../src/assets/map_data.h"
using namespace dgf;

static const char* kData = "$HOME/code/dgtyp3zzzz.tar/Data";

int main() {
    const char* dirs[] = {
        "yamanotea_n", "yamanotea_d", "yamanoteb_n", "yamanoteb_d",
        "chuoa_n", "chuoa_d", "osakaa_n", "osakaa_d",
        "osakab_n", "osakab_d", "tokaido_n", "tokaido_d", "join",
    };
    for (const char* d : dirs) {
        std::string path = std::string(kData) + "/cddata/mapdata/" + d + "/map.dat";
        std::ifstream f(path, std::ios::binary);
        if (!f) { printf("%-12s missing\n", d); continue; }
        std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)),
                                 std::istreambuf_iterator<char>());
        if (allzHeaderCheck(raw.data(), raw.size()) <= 0) {
            printf("%-12s not allz\n", d);
            continue;
        }
        auto dec = allzDecompress(raw.data(), raw.size());
        auto c = parseDat(dec.data(), dec.size());
        MapData map = parseMapData(c);
        const size_t n = map.eventTable.entries.size();
        int taikou = 0, d2d4 = 0, d5 = 0, d6 = 0, t15 = 0, ge0x55 = 0;
        int byClass[4] = {0, 0, 0, 0};
        for (const auto& e : map.eventTable.entries) {
            const int sel = e.selector;
            if (sel >= 0xd2 && sel <= 0x135) {
                ++taikou;
                if (sel >= 0xd2 && sel <= 0x130) ++d2d4;
                if (sel == 0xd5) ++d5;
                if (sel == 0xd6) ++d6;
            }
            if (sel == 0x15) ++t15;
            if (sel >= 0x02 && sel <= 0x55) ++byClass[0];
            else if (sel == 0x15 || (sel >= 0x82 && sel <= 0x97) ||
                     (sel >= 0xb4 && sel <= 0xb5)) ++byClass[1];
            else if (sel == 0x15 || (sel >= 0xb4 && sel <= 0xc4)) ++byClass[2];
            else if (sel == 0x15 || (sel >= 0xd2 && sel <= 0x135)) ++byClass[3];
            (void)ge0x55;
        }
        printf("%-12s events=%4zu taikou=%3d (d2..130=%3d d5=%d d6=%d) "
               "15=%d cls0=%d cls1=%d cls2=%d cls3=%d\n",
               d, n, taikou, d2d4, d5, d6, t15, byClass[0], byClass[1],
               byClass[2], byClass[3]);
    }
    return 0;
}
