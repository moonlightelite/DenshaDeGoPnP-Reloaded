// stage_data_tbl.h - authored DGF_GameData / DGF_StageDataTable corpus
// extracted from the arcade ELF by tools/extract_stage_data.py.
// gameDataAll @ 0x422848 (78 roots) -> DGF_GameData (0x2c) -> the day
// (+0x0c) and night (+0x10) DGF_StageDataTable rows (0x54 each), the
// two rows GetBgMapTimeMode selects between as readGameDataAddr[mode+3].
// Pointer-valued stage fields are preserved as their raw 32-bit ARM VAs:
// they are opaque authored tokens to the clean room, but identity and
// null-ness (which is what changeLoadMap 0x001ee3a8 and the ~19 Get*
// accessors actually branch on) are exact.
// DO NOT EDIT BY HAND.
#pragma once
#include <cstdint>

namespace dgf {

// One authored DGF_StageDataTable row (0x54 bytes in the ELF).
struct StageDataTable {
    int32_t va;                   // ELF address of the record (identity)
    int16_t map_dat_file_id;      // +0x00 GetStageMapDatFile
    int16_t anim_dat_file_id;     // +0x02 GetStageAnimDatFile (-1 = none)
    int16_t stage_trans_tex_num;  // +0x38 GetStageTransTexNum
    uint32_t area_pac_tbl;          // +0x04 GetAreaPacTbl
    uint32_t sec_txm_tbl;           // +0x08 GetSecTxmTbl
    uint32_t train_signal_tbl;      // +0x0c GetStageTrainSignalTbl
    uint32_t flare_tree;            // +0x10 GetStageFlareTree
    uint32_t flare_model_list;      // +0x14 GetStageFlareModelList
    uint32_t delete_model_list;     // +0x18 GetStageDeleteModelList
    uint32_t wire_model_list;       // +0x1c GetStageWireModelList
    uint32_t map_anim_list;         // +0x20 GetStageMapAnimList
    uint32_t afar_model_list;       // +0x24 GetStageAfarModelList
    uint32_t move_model_list;       // +0x28 GetStageMoveModelList
    uint32_t tree_grp;              // +0x2c GetStageTreeGrp
    uint32_t stage_anim_func;       // +0x30 GetStageAnimFunc
    uint32_t sig_anim_tbl;          // +0x34 GetSigAnimTbl
    uint32_t human_model_list;      // +0x3c GetHumanModelList
    uint32_t reflection_model_list; // +0x40 GetReflectionModelList
    uint32_t scroll_model_list;     // +0x44 GetScrollModelList
    uint32_t stage_id_list;         // +0x48
    uint32_t archive_name_list;     // +0x4c
    uint32_t stage_rail_id_list;    // +0x50
    int32_t archive_list;         // index into kStageArchiveLists, -1 none
};

// One authored DGF_GameData record (0x2c bytes in the ELF). Roots 0..77
// are gameDataAll[i]; higher indices are +0x20 chain segments.
struct GameDataRec {
    int32_t va;
    int32_t diagram_global_index;   // +0x00
    int32_t time_zone_policy;       // +0x04
    int32_t chain_boundary_station; // +0x1c
    int32_t next_index;             // +0x20 as an index, -1 = end
    int32_t day;                    // +0x0c -> kStageDataTables index
    int32_t night;                  // +0x10 -> kStageDataTables index
    int32_t meta_dir;               // metadata +0x10 (1 = ascending)
    int32_t meta_start;             // metadata +0x18
    int32_t meta_end;               // metadata +0x1c
};

constexpr int kDiagramCountStage = 78;
constexpr int kStationChainRows = 33;  // initGameData Xcalloc(0x210)/0x10
constexpr int kGameDataRecCount = 91;
constexpr int kStageDataTableCount = 14;

// ── GLOBAL DIAGRAM IDENTITY (gameDataAll[i] +0x14 schedule_ptr resolved
// against the ELF symbol table) ────────────────────────────────────────
// This is the ONE authored answer to "which line does global diagram i
// belong to, and which authored per-line diagram is it".  The layout is
// SPARSE: Chuo owns 11..29 including the four unshipped slots B01/B03/
// B05/B07 (40-byte terminator-only arrays in the ELF), so Osaka starts
// at 30 and Tokaido at 43 -- NOT at the 26/39 a dense count of the
// shipped schedules produces.  Every consumer of a global diagram id
// (archive lists, difficulty tier, bg_light_no, teitsu/taikou chains,
// the rain table, save slots, the ATS line band, train formations)
// must resolve the line through kDiagramLineId, never through a range
// test on the id.  DO NOT EDIT BY HAND.
enum DiagramRole : int8_t {
    kDiagramRoleDriver = 0,     // selectable in a line's diagram menu
    kDiagramRoleConductor = 1,  // 61..64, the type-15 conductor selector
    kDiagramRoleJoin = 2,       // 65..77, the coupling diagrams
};

// Line owning each global diagram: 0 Yamanote, 1 Chuo, 2 Osaka,
// 3 Tokaido, -1 join (no single line).
constexpr int8_t kDiagramLineId[78] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 0, 1, 2, 3, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};

// Authored per-line ordinal: the ## of A##/B##/C##/D##.  -1 for the
// COND and join diagrams, which have no line-menu ordinal.
constexpr int8_t kDiagramLineOrdinal[78] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 9, 2, 4, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};

constexpr int8_t kDiagramRole[78] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2};

// The schedule array each root points at, in line_schedule_data.h's own
// naming, so a clean-room ExtractedSchedule can be matched to its real
// global id by name.
constexpr const char* kDiagramScheduleName[78] = {"YAM A00", "YAM A01", "YAM A02", "YAM A03", "YAM A04", "YAM A05", "YAM A06", "YAM A07", "YAM A08", "YAM A09", "YAM A10", "CHU B00", "CHU B01", "CHU B02", "CHU B03", "CHU B04", "CHU B05", "CHU B06", "CHU B07", "CHU B08", "CHU B09", "CHU B10", "CHU B11", "CHU B12", "CHU B13", "CHU B14", "CHU B15", "CHU B16", "CHU B17", "CHU B18", "OSA C00", "OSA C01", "OSA C02", "OSA C03", "OSA C04", "OSA C05", "OSA C06", "OSA C07", "OSA C08", "OSA C09", "OSA C10", "OSA C11", "OSA C12", "TOK D00", "TOK D01", "TOK D02", "TOK D03", "TOK D04", "TOK D05", "TOK D06", "TOK D07", "TOK D08", "TOK D09", "TOK D10", "TOK D11", "TOK D12", "TOK D13", "TOK D14", "TOK D15", "TOK D16", "TOK D17", "YAM A09", "CHU B02", "OSA C04", "TOK COND", "JOIN", "JOIN", "JOIN", "JOIN", "JOIN", "JOIN", "JOIN", "JOIN", "JOIN", "JOIN", "JOIN", "JOIN", "JOIN"};

// gameDataAll[i] -> kGameDataRecs index, for global diagram i.
constexpr int16_t kGameDataRoot[78] = {0, 1, 3, 4, 5, 7, 9, 10, 11, 12, 14, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 40, 42, 43, 44, 46, 48, 49, 51, 52, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 64, 65, 66, 67, 68, 69, 70, 71, 72, 74, 75, 77, 78, 79, 80, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90};

constexpr GameDataRec kGameDataRecs[91] = {
    {0x4e2a90, 0, 0, -1, -1, 0, 1, 1, 0, 1},
    {0x4e2abc, 1, 0, 18, 2, 0, 1, 1, 0, 18},
    {0x4e2ca0, 1, 0, -1, -1, 2, 3, 1, 0, 11},
    {0x4e2ae8, 2, 0, -1, -1, 2, 3, 1, 0, 11},
    {0x4e2b14, 3, 0, -1, -1, 0, 1, 1, 0, 1},
    {0x4e2b40, 4, 0, 18, 6, 0, 1, 1, 2, 18},
    {0x4e2ccc, 4, 0, -1, -1, 2, 3, 1, 0, 11},
    {0x4e2b6c, 5, 0, 18, 8, 0, 1, 1, 0, 18},
    {0x4e2cf8, 5, 0, -1, -1, 2, 3, 1, 0, 11},
    {0x4e2b98, 6, 0, -1, -1, 2, 3, 0, 11, 0},
    {0x4e2bc4, 7, 0, -1, -1, 0, 1, 0, 18, 0},
    {0x4e2bf0, 8, 0, -1, -1, 0, 1, 0, 18, 0},
    {0x4e2c1c, 9, 0, 0, 13, 2, 3, 0, 11, 0},
    {0x4e2d24, 9, 0, -1, -1, 0, 1, 0, 18, 0},
    {0x4e2c48, 10, 0, 0, 15, 2, 3, 0, 11, 0},
    {0x4e2d50, 10, 0, -1, -1, 0, 1, 0, 18, 1},
    {0x4e5e30, 11, 1, -1, -1, 4, 5, 1, 0, 1},
    {0x4e5e5c, 12, 1, -1, -1, 4, 5, 1, 0, 18},
    {0x4e5e88, 13, 1, -1, -1, 4, 5, 1, 0, 31},
    {0x4e5eb4, 14, 1, -1, -1, 4, 5, 1, 0, 13},
    {0x4e5ee0, 15, 1, -1, -1, 4, 5, 1, 0, 31},
    {0x4e5f0c, 16, 1, -1, -1, 4, 5, 0, 18, 0},
    {0x4e5f38, 17, 1, -1, -1, 4, 5, 0, 31, 0},
    {0x4e5f64, 18, 1, -1, -1, 4, 5, 0, 31, 0},
    {0x4e5f90, 19, 1, -1, -1, 4, 5, 0, 31, 0},
    {0x4e5fbc, 20, 1, -1, -1, 4, 5, 1, 10, 29},
    {0x4e5fe8, 21, 1, -1, -1, 4, 5, 1, 10, 31},
    {0x4e6014, 22, 1, -1, -1, 4, 5, 1, 10, 29},
    {0x4e6040, 23, 1, -1, -1, 4, 5, 1, 0, 29},
    {0x4e606c, 24, 1, -1, -1, 4, 5, 1, 26, 31},
    {0x4e6098, 25, 1, -1, -1, 4, 5, 0, 29, 10},
    {0x4e60c4, 26, 1, -1, -1, 4, 5, 0, 31, 10},
    {0x4e60f0, 27, 1, -1, -1, 4, 5, 0, 26, 10},
    {0x4e611c, 28, 1, -1, -1, 4, 5, 0, 29, 10},
    {0x4e6148, 29, 1, -1, -1, 4, 5, 0, 31, 26},
    {0x4ea9c8, 30, 2, -1, -1, 6, 7, 1, 7, 8},
    {0x4ea9f4, 31, 2, -1, -1, 6, 7, 1, 7, 10},
    {0x4eaa20, 32, 2, -1, -1, 6, 7, 1, 0, 5},
    {0x4eaa4c, 33, 2, 3, 39, 6, 7, 1, 7, 10},
    {0x4eac30, 33, 2, -1, -1, 8, 9, 1, 0, 9},
    {0x4eaa78, 34, 2, 10, 41, 6, 7, 1, 0, 10},
    {0x4eac5c, 34, 2, -1, -1, 8, 9, 1, 0, 9},
    {0x4eaaa4, 35, 2, -1, -1, 6, 7, 0, 10, 7},
    {0x4eaad0, 36, 2, -1, -1, 6, 7, 0, 10, 0},
    {0x4eaafc, 37, 2, 0, 45, 8, 9, 0, 9, 0},
    {0x4eac88, 37, 2, -1, -1, 6, 7, 0, 10, 0},
    {0x4eab28, 38, 2, 0, 47, 8, 9, 0, 9, 0},
    {0x4eacb4, 38, 2, -1, -1, 6, 7, 0, 10, 7},
    {0x4eab54, 39, 2, -1, -1, 8, 9, 1, 0, 9},
    {0x4eab80, 40, 2, 3, 50, 6, 7, 1, 7, 10},
    {0x4eace0, 40, 2, -1, -1, 8, 9, 1, 0, 9},
    {0x4eabac, 41, 2, -1, -1, 8, 9, 0, 9, 0},
    {0x4eabd8, 42, 2, 0, 53, 8, 9, 0, 9, 0},
    {0x4ead0c, 42, 2, -1, -1, 6, 7, 0, 10, 7},
    {0x4dda04, 43, 3, -1, -1, 10, 11, 1, 0, 1},
    {0x4dda30, 44, 3, -1, -1, 10, 11, 1, 0, 27},
    {0x4dda5c, 45, 3, -1, -1, 10, 11, 1, 0, 27},
    {0x4dda88, 46, 3, -1, -1, 10, 11, 1, 5, 15},
    {0x4ddab4, 47, 3, -1, -1, 12, 11, 1, 0, 27},
    {0x4ddae0, 48, 3, -1, -1, 10, 11, 0, 27, 0},
    {0x4ddb0c, 49, 3, -1, -1, 10, 11, 0, 27, 0},
    {0x4ddb38, 50, 3, -1, -1, 10, 11, 0, 27, 15},
    {0x4ddb64, 51, 3, -1, -1, 12, 11, 0, 27, 0},
    {0x4ddb90, 52, 3, -1, -1, 10, 11, 1, 0, 13},
    {0x4ddbbc, 53, 3, -1, -1, 10, 11, 1, 13, 27},
    {0x4ddbe8, 54, 3, -1, -1, 10, 11, 1, 0, 13},
    {0x4ddc14, 55, 3, -1, -1, 10, 11, 1, 0, 13},
    {0x4ddc40, 56, 3, -1, -1, 10, 11, 1, 0, 25},
    {0x4ddc6c, 57, 3, -1, -1, 10, 11, 0, 13, 0},
    {0x4ddc98, 58, 3, -1, -1, 10, 11, 0, 13, 0},
    {0x4ddcc4, 59, 3, -1, -1, 10, 11, 0, 13, 0},
    {0x4ddcf0, 60, 3, -1, -1, 10, 11, 0, 13, 0},
    {0x4e2c74, 61, 0, 0, 73, 2, 3, 0, 11, 0},
    {0x4e2d7c, 61, 0, -1, -1, 0, 1, 0, 18, 0},
    {0x4e6174, 62, 1, -1, -1, 4, 5, 1, 0, 31},
    {0x4eac04, 63, 2, 10, 76, 6, 7, 1, 0, 10},
    {0x4ead38, 63, 2, -1, -1, 8, 9, 1, 0, 9},
    {0x4ddd1c, 64, 3, -1, -1, 10, 11, 0, 27, 15},
    {0x4dc878, 65, 2, -1, -1, 13, 13, 1, 0, 5},
    {0x4dc8a4, 66, 2, -1, -1, 13, 13, 1, 0, 5},
    {0x4dc8d0, 67, 2, -1, -1, 13, 13, 1, 0, 5},
    {0x4dc8fc, 68, 2, -1, -1, 13, 13, 1, 0, 5},
    {0x4dc928, 69, 2, -1, -1, 13, 13, 1, 0, 5},
    {0x4dc954, 70, 2, -1, -1, 13, 13, 1, 0, 5},
    {0x4dc980, 71, 2, -1, -1, 13, 13, 1, 0, 5},
    {0x4dc9ac, 72, 2, -1, -1, 13, 13, 1, 0, 5},
    {0x4dc9d8, 73, 2, -1, -1, 13, 13, 1, 0, 5},
    {0x4dca04, 74, 2, -1, -1, 13, 13, 1, 0, 5},
    {0x4dca30, 75, 2, -1, -1, 13, 13, 1, 0, 5},
    {0x4dca5c, 76, 2, -1, -1, 13, 13, 1, 0, 5},
    {0x4dca88, 77, 2, -1, -1, 13, 13, 1, 0, 5},
};

constexpr StageDataTable kStageDataTables[14] = {
    {0x50fcb0, 136, -1, 0, 0x52e9d8, 0x52e930, 0x0, 0x0, 0x0, 0x52ebf8, 0x0, 0x0, 0x0, 0x52ebe4, 0x0, 0x0, 0x0, 0x52eca8, 0x0, 0x0, 0x510570, 0x510550, 0x50fdb0, 0},
    {0x50fd58, 137, -1, 0, 0x52e9d8, 0x52e888, 0x0, 0x0, 0x52ebf0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x52eca8, 0x0, 0x0, 0x510570, 0x510530, 0x50fdb0, 1},
    {0x50fc5c, 134, -1, 0, 0x52eb70, 0x52eaf8, 0x0, 0x0, 0x0, 0x52ebf8, 0x0, 0x0, 0x0, 0x52ebe4, 0x0, 0x0, 0x0, 0x52eca8, 0x0, 0x0, 0x521af8, 0x521ad8, 0x50fdb0, 2},
    {0x50fd04, 135, -1, 0, 0x52eb70, 0x52ea80, 0x0, 0x0, 0x52ebf0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x52eca8, 0x0, 0x0, 0x521af8, 0x521ab8, 0x50fdb0, 3},
    {0x52edc4, 138, 146, 0, 0x556e18, 0x556ce0, 0x0, 0x0, 0x0, 0x557208, 0x0, 0x556f4c, 0x0, 0x0, 0x0, 0x0, 0x557350, 0x557320, 0x0, 0x557114, 0x52f5b0, 0x52f590, 0x52ee70, 4},
    {0x52ee18, 139, 147, 0, 0x556e18, 0x556ba8, 0x0, 0x0, 0x5571f8, 0x0, 0x0, 0x556f4c, 0x0, 0x0, 0x0, 0x0, 0x557350, 0x557320, 0x0, 0x557114, 0x52f5b0, 0x52f570, 0x52ee70, 5},
    {0x557410, 142, 146, 0, 0x566f50, 0x566f00, 0x0, 0x0, 0x0, 0x567160, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x5671dc, 0x567108, 0x567100, 0x5670d0, 0x557cd0, 0x557cb0, 0x557510, 6},
    {0x5574b8, 143, 147, 0, 0x566f50, 0x566eb0, 0x0, 0x0, 0x5670c0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x5671dc, 0x567108, 0x567100, 0x5670d0, 0x557cd0, 0x557c90, 0x557510, 7},
    {0x5573bc, 140, 146, 0, 0x567060, 0x567000, 0x0, 0x0, 0x0, 0x567160, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x5671dc, 0x567108, 0x567100, 0x5670d0, 0x55e9b0, 0x55e990, 0x557510, 8},
    {0x557464, 141, 147, 0, 0x567060, 0x566fa0, 0x0, 0x0, 0x5670c0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x5671dc, 0x567108, 0x567100, 0x5670d0, 0x55e9b0, 0x55e970, 0x557510, 9},
    {0x4ed2a4, 144, 146, 0, 0x50f068, 0x50eef8, 0x0, 0x0, 0x0, 0x50f8e0, 0x0, 0x50f1d8, 0x0, 0x0, 0x0, 0x0, 0x50fbf0, 0x50faf0, 0x0, 0x50f238, 0x4edb60, 0x4edb40, 0x4ed3a0, 10},
    {0x4ed2f8, 145, 147, 0, 0x50f068, 0x50ed88, 0x0, 0x0, 0x50fbe8, 0x0, 0x0, 0x50f1d8, 0x0, 0x0, 0x0, 0x0, 0x50fbf0, 0x50faf0, 0x0, 0x50f238, 0x4edb60, 0x4edb20, 0x4ed3a0, 11},
    {0x4ed34c, 144, 146, 0, 0x50f068, 0x50eef8, 0x0, 0x0, 0x0, 0x50f6c8, 0x0, 0x50f1d8, 0x0, 0x0, 0x0, 0x0, 0x50fbf0, 0x50faf0, 0x0, 0x50f238, 0x4edb60, 0x4edb40, 0x4ed3a0, 10},
    {0x4dcf54, 3411, 146, 0, 0x4dcfb8, 0x4dcfa8, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x4dd758, 0x4dd748, 0x4dcfc8, 12},
};

// Null-terminated archive-name lists (+0x4c), the names Map_Read /
// Map_Change pass to ALArchiveImp::CreateTry.
constexpr int kStageArchiveListCount = 13;
constexpr int kStageArchiveListMax = 7;
constexpr const char* kStageArchiveLists[13][8] = {
    {"../Data/YamanoteBModel.aar", "../Data/YamanoteBTextureD0.aar", "../Data/YamanoteBTextureD1.aar", "../Data/YamanoteBTextureD2.aar", "../Data/YamanoteBTextureD3.aar", "../Data/YamanoteBTextureD4.aar", "../Data/YamanoteBTextureD5.aar",  nullptr},
    {"../Data/YamanoteBModel.aar", "../Data/YamanoteBTextureN0.aar", "../Data/YamanoteBTextureN1.aar", "../Data/YamanoteBTextureN2.aar", "../Data/YamanoteBTextureN3.aar", "../Data/YamanoteBTextureN4.aar", "../Data/YamanoteBTextureN5.aar",  nullptr},
    {"../Data/YamanoteAModel.aar", "../Data/YamanoteATextureD0.aar", "../Data/YamanoteATextureD1.aar", "../Data/YamanoteATextureD2.aar", "../Data/YamanoteATextureD3.aar", "../Data/YamanoteATextureD4.aar",  nullptr},
    {"../Data/YamanoteAModel.aar", "../Data/YamanoteATextureN0.aar", "../Data/YamanoteATextureN1.aar", "../Data/YamanoteATextureN2.aar", "../Data/YamanoteATextureN3.aar", "../Data/YamanoteATextureN4.aar",  nullptr},
    {"../Data/ChuoModel.aar", "../Data/ChuoTextureD0.aar", "../Data/ChuoTextureD1.aar", "../Data/ChuoTextureD2.aar", "../Data/ChuoTextureD3.aar", "../Data/ChuoTextureD4.aar", "../Data/ChuoTextureD5.aar",  nullptr},
    {"../Data/ChuoModel.aar", "../Data/ChuoTextureN0.aar", "../Data/ChuoTextureN1.aar", "../Data/ChuoTextureN2.aar", "../Data/ChuoTextureN3.aar", "../Data/ChuoTextureN4.aar", "../Data/ChuoTextureN5.aar",  nullptr},
    {"../Data/OsakaModel.aar", "../Data/OsakaTextureD0.aar", "../Data/OsakaTextureD1.aar", "../Data/OsakaTextureD2.aar", "../Data/OsakaTextureD3.aar", "../Data/OsakaTextureD4.aar", "../Data/OsakaTextureD5.aar",  nullptr},
    {"../Data/OsakaModel.aar", "../Data/OsakaTextureN0.aar", "../Data/OsakaTextureN1.aar", "../Data/OsakaTextureN2.aar", "../Data/OsakaTextureN3.aar", "../Data/OsakaTextureN4.aar", "../Data/OsakaTextureN5.aar",  nullptr},
    {"../Data/OsakaModel.aar", "../Data/OsakaTextureD0.aar", "../Data/OsakaTextureD1.aar", "../Data/OsakaTextureD2.aar", "../Data/OsakaTextureD3.aar", "../Data/OsakaTextureD4.aar", "../Data/OsakaTextureD5.aar",  nullptr},
    {"../Data/OsakaModel.aar", "../Data/OsakaTextureN0.aar", "../Data/OsakaTextureN1.aar", "../Data/OsakaTextureN2.aar", "../Data/OsakaTextureN3.aar", "../Data/OsakaTextureN4.aar", "../Data/OsakaTextureN5.aar",  nullptr},
    {"../Data/TokaidoModel.aar", "../Data/TokaidoTextureD0.aar", "../Data/TokaidoTextureD1.aar", "../Data/TokaidoTextureD2.aar", "../Data/TokaidoTextureD3.aar", "../Data/TokaidoTextureD4.aar",  nullptr},
    {"../Data/TokaidoModel.aar", "../Data/TokaidoTextureN0.aar", "../Data/TokaidoTextureN1.aar", "../Data/TokaidoTextureN2.aar", "../Data/TokaidoTextureN3.aar", "../Data/TokaidoTextureN4.aar",  nullptr},
    {"../Data/JoinModel.aar", "../Data/JoinTextureD0.aar", "../Data/JoinTextureD1.aar",  nullptr},
};

}  // namespace dgf

