// Locks the data-driven game-data / stage-data plumbing:
//   * the extracted corpus in src/gamelogic/stage_data_tbl.h
//     (tools/extract_stage_data.py, gameDataAll @ 0x422848),
//   * the initGameData (0x001a078c) station-chain port,
//   * the ~19 Get* stage accessors (0x001a0f08 family), which returned
//     null/0 unconditionally before this slice,
//   * changeLoadMap's (0x001ee3a8) readMode decision.
// Every asserted number is a value printed by the extractor from the
// shipped ELF, not a guess.
#include <cstdio>
#include <cstring>
#include <string>

#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"

using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                      \
    do {                                                                      \
        if (!(cond)) {                                                        \
            std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);        \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

static const StageDataTable& dayRow(int diagram) {
    return kStageDataTables[kGameDataRecs[kGameDataRoot[diagram]].day];
}

int main() {
    // ── corpus shape ──
    CHECK(kDiagramCountStage == 78, "78 gameDataAll roots");
    CHECK(kStationChainRows == 33, "stAllData is Xcalloc(0x210)/0x10 = 33 rows");
    CHECK(kStageDataTableCount == 14, "14 distinct DGF_StageDataTable records");
    CHECK(kGameDataRecCount == 91, "91 distinct DGF_GameData records (78 roots + chain segments)");
    CHECK(kStageArchiveListCount == 13, "13 distinct +0x4c archive-name lists");

    // Identity invariant: gameDataAll[i]->+0x00 == i (asserted by the
    // extractor too; re-locked here so a bad regeneration is caught).
    for (int i = 0; i < kDiagramCountStage; ++i)
        CHECK(kGameDataRecs[kGameDataRoot[i]].diagram_global_index == i,
              "diagram identity word");

    // ── day-row values, verbatim from the extraction ──
    CHECK(dayRow(0).map_dat_file_id == 136 && dayRow(0).anim_dat_file_id == -1,
          "diagram 0 day row: mapDat 136, animDat -1 (@0x50fcb0)");
    CHECK(dayRow(0).area_pac_tbl == 0x52e9d8u && dayRow(0).sec_txm_tbl == 0x52e930u,
          "diagram 0 day row: areaPac 0x52e9d8, secTxm 0x52e930");
    CHECK(dayRow(2).map_dat_file_id == 134, "diagram 2 day row: mapDat 134 (Yamanote A, @0x50fc5c)");
    CHECK(dayRow(11).map_dat_file_id == 138 && dayRow(11).anim_dat_file_id == 146,
          "diagram 11 day row: mapDat 138, animDat 146 (Chuo, @0x52edc4)");
    CHECK(dayRow(43).map_dat_file_id == 144, "diagram 43 day row: mapDat 144 (Tokaido, @0x4ed2a4)");
    // Night rows exist and differ in geometry, not just texture suffix.
    const GameDataRec& g0 = kGameDataRecs[kGameDataRoot[0]];
    CHECK(kStageDataTables[g0.night].map_dat_file_id == 137,
          "diagram 0 night row: mapDat 137 (day 136 + 1)");

    // ── archive lists (+0x4c, Map_Read -> ALArchiveImp::CreateTry) ──
    const char* const* a0 = diagramArchiveList(0);
    CHECK(a0 && std::strcmp(a0[0], "../Data/YamanoteBModel.aar") == 0,
          "diagram 0 (day) archive[0] is YamanoteBModel.aar");
    CHECK(a0 && std::strcmp(archiveBaseName(a0[1]), "YamanoteBTextureD0.aar") == 0,
          "diagram 0 (day) archive[1] is YamanoteBTextureD0.aar");
    // The measured divergence: diagram 2 is a Yamanote *A* run, while the
    // clean room's sceneAtlasPrefixForLine() hard-codes YamanoteB for the
    // whole line.
    const char* const* a2 = diagramArchiveList(2);
    CHECK(a2 && std::strcmp(a2[0], "../Data/YamanoteAModel.aar") == 0,
          "diagram 2 selects YamanoteAModel.aar, not YamanoteB");
    // Diagram 3 is a night run (bg_light_no slot 5, locked by
    // train_light_test), so its authored list is the N-suffixed set.
    CHECK(stageTimeModeForDiagram(3) == 1, "diagram 3 is time mode 1 (night)");
    const char* const* a3 = diagramArchiveList(3);
    CHECK(a3 && std::strcmp(archiveBaseName(a3[1]), "YamanoteBTextureN0.aar") == 0,
          "diagram 3 (night) archive[1] is YamanoteBTextureN0.aar");

    // ── initGameData: the station chain ──
    GameState gs;
    GameLoop loop(gs);   // registers nativeGameSession
    initGameData(0);
    // gameDataAll[0]: metadata dir 1, stations 0..1, no chain link, so the
    // ascending branch runs (end - start) + 1 == 2 rows.
    CHECK(gs.stAllData.size() == 33, "stAllData has 33 rows");
    CHECK(gs.stAllStationMax == 2, "diagram 0 chain length is 2");
    CHECK(gs.stAllData[0].all_station_no == 0 && gs.stAllData[1].all_station_no == 1,
          "diagram 0 chain stations are 0,1");
    CHECK(gs.stAllData[0].game_data == kGameDataRoot[0], "chain row 0 points at gameDataAll[0]");
    CHECK(gs.stAllData[2].all_station_no == -1 && gs.stAllData[2].game_data == -1,
          "unfilled rows keep the -1/NULL seed");
    CHECK(checkGameData(0) >= 0 && checkGameData(2) < 0 && checkGameData(-1) < 0,
          "checkGameData bounds against stationMax");

    // A multi-segment diagram: gameDataAll[1] links to a second record.
    initGameData(1);
    CHECK(kGameDataRecs[kGameDataRoot[1]].next_index >= 0, "diagram 1 has a chain link");
    CHECK(gs.stAllStationMax > 2, "diagram 1 chain spans more than one segment");

    // ── accessors: real values where they used to be 0 ──
    initGameData(0);   // diagram 0 is a day diagram (bg_light_no slot != night)
    CHECK(setGameData(0) == 1, "setGameData(0) latches the chain row");
    CHECK(gs.readGameDataAddr == kGameDataRoot[0], "readGameDataAddr is the row's game data");
    CHECK(GetStageMapDatFile() == 136, "GetStageMapDatFile() == 136 (was always 0)");
    CHECK(GetStageAnimDatFile() == -1, "GetStageAnimDatFile() == -1 (+0x02, the old GetStageMapTrmFile name)");
    CHECK(GetAreaPacTbl() == 0x52e9d8, "GetAreaPacTbl() == 0x52e9d8");
    CHECK(GetSecTxmTbl() == 0x52e930, "GetSecTxmTbl() == 0x52e930");
    CHECK(GetStageTransTexNum() == 0, "GetStageTransTexNum() == 0 across the whole corpus");
    // The night row is reached by loading a NIGHT diagram, not by poking a
    // mode field: the accessors resolve the mode from the record's own
    // diagram_global_index_00, exactly as the original does.
    initGameData(3);
    CHECK(setGameData(0) == 1, "setGameData(0) on diagram 3");
    CHECK(GetStageMapDatFile() == 137,
          "diagram 3 (night) selects the +0x10 row: mapDat 137");
    initGameData(0);
    CHECK(setGameData(0) == 1, "back to diagram 0");
    CHECK(GetStageMapDatFile() == 136, "diagram 0 (day) selects the +0x0c row");

    // ── changeLoadMap decision ──
    gs.endStationMax = 33;                // wide enough that the range gate passes
    gs.readMode = 0;
    // Station 1 shares diagram 0's single DGF_GameData -> readMode 3.
    CHECK(changeLoadMap(1) == 3, "same game data -> readMode 3");
    // Out of chain range -> the 6 path (target row absent).
    CHECK(changeLoadMap(30) == 6, "no chain row -> 6");
    CHECK(gs.jumpStationNo == -1 && gs.readMode == 0, "changeLoadMap resets its globals");

    std::printf(failures ? "stage_data_test: %d FAILURES\n"
                         : "stage_data_test: all checks passed\n", failures);
    return failures ? 1 : 0;
}
