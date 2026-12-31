#include "gamelogic/game_loop.h"
#include "gamelogic/tablemenu_create.h"
#include "gamelogic/diagram_meta_data.h"
#include "render/menu_glyph_tables.h"
#include <cstdio>
#include <algorithm>

#define CHECK(c) do { ++checks; if (!(c)) { std::fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c); return 1; } } while (0)
int main() {
    using namespace dgf;
    namespace d = tablemenu_detail;
    int checks = 0;
    GameState state{};
    nativeGameSession() = &state;
    int metadata[128]{};
    metadata[0x04 / 4] = 1;
    metadata[0x0c / 4] = 3;
    metadata[0x3c / 4] = 2;
    metadata[0x40 / 4] = 3;
    metadata[0x44 / 4] = 634;
    metadata[0x1c / 4] = 4;
    for (int i = 0; i < 6; ++i) metadata[8 + i] = -1;
    metadata[8] = 2;
    int weather[32], english[32], train[32], stationStorage[33], status[256]{};
    int player[80 * 19 + 1]{};
    for (int i = 0; i < 32; ++i) {
        weather[i] = 1000 + i; english[i] = 2000 + i; train[i] = 3000 + i;
        stationStorage[i + 1] = 4000 + i;
    }
    stationStorage[0] = 3999;
    d::p_OT_weather = weather; d::p_OT_enginform = english;
    d::p_OT_traininfo = train; d::p_DAT_00432b4c = weather + 1;
    d::p_DAT_00432b74 = english + 1;
    d::p_gameStatus = status; d::p_playerData = player;
    int command[20]{};
    int points[1024], names[1024];
    std::fill_n(points, 1024, -77); std::fill_n(names, 1024, -77);
    short permit[18]{}, flags[18]{};
    int direction[2]{0, 1}, firstRow[2]{};
    buildTrainRow(1, metadata, stationStorage + 1, reinterpret_cast<char*>(command),
        reinterpret_cast<char*>(points), reinterpret_cast<char*>(names), permit, flags,
        0x18, 0x14, 2, direction, firstRow, false);
    CHECK(permit[1] == 4);
    CHECK(command[7] == 1002);
    CHECK(command[4] == 2004);
    CHECK(command[5] == 3003);
    CHECK(command[2] == 634);
    CHECK(points[6] == 1 && points[7] == 4002);
    CHECK(names[5] == 4002 && names[6] == 4002);
    CHECK(names[7] == 2005 && names[9] == 1003);
    CHECK(points[5] == -77 && points[8] == -77);
    CHECK(names[4] == -77 && names[10] == -77);
    // Exercise the actual five-mode outer builder, including Chuo's skipped
    // diagrams, distinct save records, and conductor's per-row station family.
    static int diagrams[65][18]{};
    static int requested[65]{};
    for (int diagram = 0; diagram < 65; ++diagram) {
        std::copy_n(metadata, 18, diagrams[diagram]);
        diagrams[diagram][3] = diagram % 7;
        diagrams[diagram][16] = diagram % 4;
        diagrams[diagram][17] = 630 + diagram;
        player[diagram * 19 + 18] = diagram % 4;
        player[diagram * 19 + 19] = diagram % 2;
    }
    d::getMetadata = [](int diagram) -> const int* {
        ++requested[diagram]; return diagrams[diagram];
    };
    d::getTimeZoneDirect = [](int diagram) { return diagram % 3; };
    int commands[5][18][20], directions[5][18];
    short permits[5][18], perflags[5][18];
    std::memset(commands, 0x5a, sizeof(commands));
    std::memset(permits, 0x5a, sizeof(permits));
    std::memset(perflags, 0x5a, sizeof(perflags));
    int stationFamilies[4][33];
    for (int mode = 0; mode < 4; ++mode)
        for (int i = 0; i < 33; ++i) stationFamilies[mode][i] = 10000 * (mode + 1) + i - 1;
    d::p_OT_statin_yam = stationFamilies[0] + 1;
    d::p_OT_statin_chu = stationFamilies[1] + 1;
    d::p_OT_statin_osa = stationFamilies[2] + 1;
    d::p_OT_statin_tok = stationFamilies[3] + 1;
    d::p_T_entry_command_11 = reinterpret_cast<char*>(commands[0]);
    d::p_T_entry_command_12 = reinterpret_cast<char*>(commands[1]);
    d::p_T_entry_command_13 = reinterpret_cast<char*>(commands[2]);
    d::p_T_entry_command_14 = reinterpret_cast<char*>(commands[3]);
    d::p_T_entry_command_15 = reinterpret_cast<char*>(commands[4]);
    d::p_T_loot_pointstation = reinterpret_cast<char*>(points);
    d::p_T_loot_entryname = reinterpret_cast<char*>(names);
    d::p_permit_MODETRAIN_YAMANOTE = permits[0]; d::p_perflg_MODETRAIN_YAMANOTE = perflags[0];
    d::p_permit_MODETRAIN_CHUO = permits[1]; d::p_perflg_MODETRAIN_CHUO = perflags[1];
    d::p_permit_MODETRAIN_OSAKA = permits[2]; d::p_perflg_MODETRAIN_OSAKA = perflags[2];
    d::p_permit_MODETRAIN_TOKAIDO = permits[3]; d::p_perflg_MODETRAIN_TOKAIDO = perflags[3];
    d::p_permit_MODETRAIN_CONDUCTOR = permits[4]; d::p_perflg_MODETRAIN_CONDUCTOR = perflags[4];
    for (int mode = 0; mode < 5; ++mode) {
        d::directionRows[mode] = directions[mode];
        for (int row = 0; row < 18; ++row) directions[mode][row] = mode * 20 + row;
    }
    impl_Tablemenu_Create();
    constexpr int counts[] = {11, 15, 13, 18, 4};
    constexpr int bases[] = {0, 11, 30, 43, 61};
    constexpr int chuo[] = {0, 2, 4, 6, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18};
    for (int mode = 0; mode < 5; ++mode) {
        for (int row = 0; row < counts[mode]; ++row) {
            const int diagram = bases[mode] + (mode == 1 ? chuo[row] : row);
            const int family = mode == 4 ? row : mode;
            const auto* cmd = commands[mode][row];
            CHECK(requested[diagram] == 1);
            CHECK(permits[mode][row] == diagram % 7 + 1);
            CHECK(perflags[mode][row] == (diagram % 4 < 2 ? 0 : diagram % 4 == 2 ? -2 : -1));
            CHECK(points[mode * 0x1e0 / 4 + row * 6] == 1);
            CHECK(points[mode * 0x1e0 / 4 + row * 6 + 1] == (family + 1) * 10000 + 2);
            CHECK(names[mode * 0x190 / 4 + row * 5] == (family + 1) * 10000 + 2);
            CHECK(names[mode * 0x190 / 4 + row * 5 + 3] == diagram % 3 + 0x11a);
            CHECK(cmd[13] == 0x5a5a5a5a);
            if (mode == 4 || row != 0)
                CHECK(cmd[12] == (diagram % 2 ? 0x157 : 0x285));
            if (mode != 4 && row == 0) {
                CHECK(cmd[4] == 0x229 && cmd[5] == 0x285);
            }
            if (diagram % 4 != 3) {
                CHECK(cmd[2] == 630 + diagram);
                CHECK(cmd[8] == directions[mode][row] + 0x29f);
                CHECK(cmd[6] == diagram % 3 + 0x1c9);
                CHECK(cmd[9] == (family + 1) * 10000 + 2);
                if (mode == 4) CHECK(cmd[3] == 0x5a5a5a5a && cmd[10] == 0x5a5a5a5a);
            } else {
                CHECK(cmd[2] == 0x1a9 && cmd[6] == 0x285);
            }
        }
        if (counts[mode] < 18) {
            CHECK(commands[mode][counts[mode]][0] == 0x5a5a5a5a);
            CHECK(permits[mode][counts[mode]] == 0x5a5a);
        }
    }
    for (int skipped : {12, 14, 16, 18}) CHECK(requested[skipped] == 0);
    CHECK(status[0x354 / 4] == 64 % 3);
    // Original station-list termination preserves untouched words when all
    // six boundaries are occupied, including the write at the next stride.
    for (int boundaryCount = 0; boundaryCount <= 6; ++boundaryCount) {
        for (int i = 0; i < 6; ++i) metadata[8 + i] = i < boundaryCount ? i : -1;
        std::fill_n(points, 1024, -77); std::fill_n(names, 1024, -77);
        std::fill_n(command, 20, -77);
        player[19 + 18] = 0;
        buildTrainRow(1, metadata, stationStorage + 1, reinterpret_cast<char*>(command),
            reinterpret_cast<char*>(points), reinterpret_cast<char*>(names), permit, flags,
            0x18, 0x14, 2, direction, nullptr, false, 1, 2);
        CHECK(points[6] == (boundaryCount == 6 ? -77 : boundaryCount));
        CHECK(command[6] == 0x1cb);
        for (int i = 0; i < boundaryCount; ++i) CHECK(points[7 + i] == 4000 + i);
        if (boundaryCount != 6) {
            const int end = boundaryCount == 0 ? 4004 : 4000 + boundaryCount - 1;
            CHECK(command[11] == end && names[6] == end);
        } else CHECK(command[11] == -77 && names[6] == -77);
    }
    // A later rebuild must restore fields hidden by a previous lock state.
    player[3 * 19 + 18] = 0;
    impl_Tablemenu_Create();
    CHECK(perflags[0][3] == 0);
    CHECK(commands[0][3][2] == 633 && commands[0][3][6] == 0x1c9);
    // Real authored corpus, not the synthetic fixture above.
    bindOriginalRouteTableSources();
    CHECK(!d::getMetadata(-1) && !d::getMetadata(78));
    for (int diagram = 0; diagram < 78; ++diagram) {
        const int* m = d::getMetadata(diagram);
        CHECK(m[1] == kDiagramTrainMeta[diagram]);
        CHECK(m[2] == kDiagramBgLightNo[diagram]);
        CHECK(m[3] == kDiagramDifficultyTier[diagram]);
    }
    for (unsigned policy : {0u, 1u, 2u, 0xffffffffu}) {
        for (unsigned hour = 0; hour < 24; ++hour) {
            for (unsigned minute : {0u, 29u, 30u, 59u}) {
                int expected = 3;
                if (hour >= 4 && hour < 10) expected = 0;
                if (hour == 10) expected = policy < 2 || minute >= 30;
                if (hour >= 11 && hour < 15) expected = 1;
                if (hour == 15) expected = minute < 30 ? 1 : 2;
                if (hour >= 16 && hour <= 18) expected = 2;
                CHECK(routeMenuTimeClass(policy, hour, minute) == expected);
            }
        }
    }
    CHECK(d::p_OT_statin_yam[-1] == 0 && d::p_OT_statin_chu[-1] == 0);
    CHECK(d::p_OT_statin_osa[-1] == 0 && d::p_OT_statin_tok[-1] == 0);
    std::fill_n(player, 80 * 19 + 1, 0);
    std::memcpy(commands[0], menu::kYamanoteGlyphs, sizeof(menu::kYamanoteGlyphs));
    std::memcpy(commands[1], menu::kChuoGlyphs, sizeof(menu::kChuoGlyphs));
    std::memcpy(commands[2], menu::kOsakaGlyphs, sizeof(menu::kOsakaGlyphs));
    std::memcpy(commands[3], menu::kTokaidoGlyphs, sizeof(menu::kTokaidoGlyphs));
    std::memcpy(commands[4], menu::kConductorGlyphs, sizeof(menu::kConductorGlyphs));
    impl_Tablemenu_Create();
    constexpr int yamanoteRow1[] = {428, 427, 705, 437, 595, 554, 458, 461, 673, 25, 580, 25, 645};
    for (int i = 0; i < 13; ++i) CHECK(commands[0][1][i] == yamanoteRow1[i]);
    for (int mode = 0; mode < 5; ++mode) {
        for (int row = 0; row < counts[mode]; ++row) {
            const int diagram = bases[mode] + (mode == 1 ? chuo[row] : row);
            CHECK(permits[mode][row] == kDiagramDifficultyTier[diagram] + 1);
            CHECK(perflags[mode][row] == 0);
            CHECK(commands[mode][row][6] == d::getTimeZoneDirect(diagram) + 457);
            for (int glyph = 0; glyph < 13; ++glyph)
                CHECK(commands[mode][row][glyph] >= 0 && commands[mode][row][glyph] < 706);
        }
    }
    nativeGameSession() = nullptr;
    std::printf("tablemenu_create_test: %d checks passed\n", checks);
}
