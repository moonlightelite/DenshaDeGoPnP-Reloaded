// save_test.cpp — Save format round-trip test.
// Validates that SavePayload encode/decode works correctly.
// Spec: GAME_ENGINE_REVERSE_ENGINEERING.md save section, spec/structs/dgf_state_structs.h.

#include "../src/save/save.h"
#include "../src/gamelogic/scoring.h"
#include "../src/gamelogic/game_loop.h"
#include "../src/gamelogic/progression.h"
#include <cassert>
#include <cstdio>

int main() {
    using namespace dgf;

    // Test 1: SavePayload size
    static_assert(sizeof(SavePayload) == kSavePayloadSize, "SavePayload is exactly 6980 bytes");
    printf("[PASS] SavePayload size == %d bytes\n", kSavePayloadSize);

    // Test 2: PlayerDiagramRecord size
    static_assert(sizeof(PlayerDiagramRecord) == 76, "PlayerDiagramRecord is 76 bytes");
    printf("[PASS] PlayerDiagramRecord size == 76 bytes\n");

    // Test 3: OptionData size
    static_assert(sizeof(OptionData) == 76, "OptionData is 76 bytes");
    printf("[PASS] OptionData size == 76 bytes\n");

    // Test 4: Base64 round-trip
    SavePayload payload{};
    payload.options.autosave_enabled = 1;  // +0x48
    payload.options.bgmVolume = 80;
    payload.credits = 233171;
    payload.diagrams[1].high_score = 100;
    payload.diagrams[1].clear_rank = 1;
    payload.diagrams[1].station_grade[0] = 1;
    payload.diagrams[1].route_complete[0] = 1;
    payload.diagrams[1].availability_state = 2;  // available
    payload.movie_permit[12] = 1;  // gallery slot, not movie ID

    std::string xml = encodeSaveReg(payload);
    printf("[PASS] encodeSaveReg produced %zu chars\n", xml.size());

    // Decode back
    auto decoded = decodeSaveReg(xml);
    assert(!decoded.empty());
    assert(decoded.size() == kSavePayloadSize);
    printf("[PASS] decodeSaveReg returned %zu bytes\n", decoded.size());

    // Verify round-trip
    SavePayload* rt = reinterpret_cast<SavePayload*>(decoded.data());
    assert(rt->options.autosave_enabled == 1);
    assert(rt->options.bgmVolume == 80);
    assert(rt->credits == 233171);
    assert(rt->diagrams[1].high_score == 100);
    assert(rt->diagrams[1].clear_rank == 1);
    assert(rt->diagrams[1].station_grade[0] == 1);
    assert(rt->diagrams[1].route_complete[0] == 1);
    assert(rt->diagrams[1].availability_state == 2);
    assert(rt->movie_permit[12] == 1);
    printf("[PASS] SavePayload round-trip verified\n");

    // Test 5: setClearData unlock logic
    SavePayload save2{};
    save2.diagrams[9].clear_rank = 1;  // diagram 9 cleared
    save2.diagrams[10].availability_state = 3;  // secret
    uint8_t grades[36] = {};
    grades[0] = grades[1] = grades[2] = 1;  // all stations grade 1
    int routeComp[6] = {1, 1, 1, 1, 1, 1};
    setClearData(save2, 9, grades, 6, routeComp, false);
    // After clearing diagram 9, diagram 10 should become available (unlock table entry 0)
    assert(save2.diagrams[10].availability_state == 2);
    assert(save2.diagrams[10].new_notice == 1);
    printf("[PASS] setClearData unlock logic verified (diagram 10 unlocked by diagram 9)\n");

    // Test 5b: the FULL unlock chain (the 7 entries of 0x425c08): a missing
    // prerequisite blocks, the chain heads unlock {42←40}, {56←47,51} and
    // {60←5,10,29,42,56}.
    {
        SavePayload s{};
        for (int d : {5, 10, 29, 42, 56, 60}) s.diagrams[d].availability_state = 3;
        uint8_t g[36] = {}; g[0] = 1;
        int rc6[6] = {1, 1, 1, 1, 1, 1};
        // diagram 40 cleared: entry 4's target 42 unlocks ...
        setClearData(s, 40, g, 6, rc6, false);
        assert(s.diagrams[42].availability_state == 2 && s.diagrams[42].new_notice == 1);
        // ... but 56 (needs 47 AND 51) and 60 (needs the whole chain) stay secret.
        assert(s.diagrams[56].availability_state == 3);
        assert(s.diagrams[60].availability_state == 3);
        s.diagrams[47].clear_rank = 1;
        setClearData(s, 51, g, 6, rc6, false);
        assert(s.diagrams[56].availability_state == 2);
        // 60 needs clear_rank != 0 on 5, 10, 29, 42 and 56.
        s.diagrams[5].clear_rank = s.diagrams[10].clear_rank = 1;
        s.diagrams[29].clear_rank = 1;
        setClearData(s, 42, g, 6, rc6, false);   // re-walk: no new rank for 42
        assert(s.diagrams[60].availability_state == 3);
        s.diagrams[56].clear_rank = 1;
        setClearData(s, 47, g, 6, rc6, false);
        assert(s.diagrams[60].availability_state == 2);
        printf("[PASS] setClearData unlock chain verified ({42},{56},{60} entries)\n");
    }

    // Test 5c: isDiagramAvailable (the ORIG law: Tableset_Perflg_Yam 0x2221e0
    // + trainbuyq_choice 0x1f0118): 0 (fully cleared) and 1 (playable) are
    // selectable; 2 (purchasable) and 3 (secret) are not.
    {
        SavePayload s{};
        s.diagrams[1].availability_state = 0;
        s.diagrams[2].availability_state = 1;
        s.diagrams[3].availability_state = 2;
        s.diagrams[4].availability_state = 3;
        assert(isDiagramAvailable(s, 1) && isDiagramAvailable(s, 2));
        assert(!isDiagramAvailable(s, 3) && !isDiagramAvailable(s, 4));
        assert(!isDiagramAvailable(s, -1) && !isDiagramAvailable(s, 78));
        printf("[PASS] isDiagramAvailable law verified (0/1 playable, 2/3 locked)\n");
    }

    // Test 6: setRouteRunDone
    SavePayload save3{};
    save3.diagrams[1].availability_state = 2;  // available
    setRouteRunDone(save3, 1, 0);
    assert(save3.diagrams[1].route_complete[0] == 1);
    printf("[PASS] setRouteRunDone verified\n");

    // Test 7: metadata-driven route-selection bound
    DiagramRouteBounds bounds{};
    assert(getRouteMaxDirect(bounds) == -1);
    bounds.boundary[0] = 100;
    assert(getRouteMaxDirect(bounds) == 0);
    bounds.boundary[1] = 200;
    bounds.boundary[2] = 300;
    assert(getRouteMaxDirect(bounds) == 2);
    bounds.boundary[3] = bounds.boundary[4] = bounds.boundary[5] = 400;
    assert(getRouteMaxDirect(bounds) == 5);
    SavePayload save4{};
    save4.diagrams[1].availability_state = 1;
    setRouteRunDone(save4, 1, 2, getRouteMaxDirect(bounds));
    assert(save4.diagrams[1].route_complete[2] == 1);
    assert(save4.diagrams[1].availability_state == 1);  // selectors 0/1 remain
    printf("[PASS] metadata-driven route-selection bound verified\n");

    // Test 8: judgeArriveStationGrade — the persisted grade byte (BLOCK_F
    // formula): overrun → 0; stop bonus 0/1 → 1; stop bonus 2-4 → 2; stop
    // bonus 3/4 AND arrival bonus 7-9 → 3; unjudged → 0.
    assert(judgeArriveStationGrade(4, -1, 1) == 0);      // overrun collapses
    assert(judgeArriveStationGrade(0, -1, 0) == 1);      // good band only
    assert(judgeArriveStationGrade(4, -1, 0) == 2);      // exact band only
    assert(judgeArriveStationGrade(4, 7, 0) == 3);       // exact + timed best
    assert(judgeArriveStationGrade(4, 9, 0) == 3);       // exact + timed best
    assert(judgeArriveStationGrade(1, 8, 0) == 1);       // type 1 without 3/4
    assert(judgeArriveStationGrade(-1, 9, 0) == 0);      // unjudged stop
    printf("[PASS] judgeArriveStationGrade matrix verified\n");

    // Test 9: setClearData weakest-link rank (BLOCK_G G4a): min station
    // grade 0-3 → clear_rank 1-4; retry forces 1; personal-best only.
    SavePayload save5{};
    uint8_t g3[36] = {};   // unjudged stops skipped
    g3[0] = g3[1] = 3;     // two excellent stops
    int rc[6] = {0};
    setClearData(save5, 7, g3, 6, rc, false);
    assert(save5.diagrams[7].clear_rank == 4);           // min 3 → rank 4
    g3[2] = 1;                                            // one weak stop
    setClearData(save5, 7, g3, 6, rc, false);
    assert(save5.diagrams[7].clear_rank == 2 &&
           save5.diagrams[7].clear_rank <= 4);
    uint8_t gBad[36] = {}; gBad[0] = 0; gBad[1] = 0; gBad[2] = 3;
    setClearData(save5, 7, gBad, 6, rc, false);
    assert(save5.diagrams[7].clear_rank == 2);
    SavePayload save6{};
    uint8_t gBest[36] = {}; gBest[0] = 3; gBest[1] = 3;
    setClearData(save6, 7, gBest, 6, rc, true);          // retried run
    assert(save6.diagrams[7].clear_rank == 1);
    printf("[PASS] setClearData weakest-link rank verified\n");

    // Test 10: ending-movie permit (BLOCK_G tail): fresh card unwraps slots
    // 0/1 (initPlayerData defaults); a full-route ending grants the next
    // zero slot; idempotent when everything is permitted.
    SavePayload fresh{};
    initNewCardProgressDefaults(fresh);
    assert(fresh.movie_permit[0] == 1 && fresh.movie_permit[1] == 1 &&
           fresh.movie_permit[2] == 0);
    grantEndingMoviePermit(fresh);
    assert(fresh.movie_permit[2] == 1 && fresh.movie_permit[3] == 0);
    for (int i = 0; i < 24; ++i) fresh.movie_permit[i] = 1;
    grantEndingMoviePermit(fresh);                       // saturated: no-op
    assert(fresh.movie_permit[23] == 1);
    printf("[PASS] ending-movie permit grant verified\n");

    printf("\nAll save tests passed.\n");
    return 0;
}
