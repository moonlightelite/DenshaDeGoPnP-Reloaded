#!/usr/bin/env python3
"""Extract the authored game-data / stage-data tables from the dgf ELF and
emit src/gamelogic/stage_data_tbl.h.  Same VA mapping as
tools/extract_difficulty.py.

Source chain (verified 2026-08-12 in Ghidra, project `dgf`):

  gameDataAll @ 0x422848            78 x u32 pointers, one per diagram
    -> DGF_GameData (0x2c bytes, /DGF/Runtime):
         +0x00 diagram_global_index    (== the table index, 0..77)
         +0x04 time_zone_policy
         +0x08 train_data_ptr
         +0x0c stage_data_day          -> DGF_StageDataTable  (TIME MODE 0)
         +0x10 stage_data_night        -> DGF_StageDataTable  (TIME MODE 1)
         +0x14 schedule_ptr
         +0x18 signal_control_table
         +0x1c chain_boundary_station
         +0x20 next_game_data          (segment chain, walked by initGameData)
         +0x24 diagram_metadata_ptr    -> DGF_DiagramMetadata
         +0x28 debug_station_name_slot
    -> DGF_StageDataTable (0x54 bytes, /DGF/GameData): see FIELDS below.
    -> DGF_DiagramMetadata: +0x10 direction flag, +0x18 start station,
       +0x1c end station  (the three words initGameData 0x001a078c reads to
       build the stAllData station chain).

Accessor semantics, from the decompiles (each accessor is
`GetBgMapTimeMode(*readGameDataAddr)` then `readGameDataAddr[mode+3]`,
i.e. rows +0x0c/+0x10, then a field):
  GetAreaPacTbl        0x001a0f08 -> +0x04   (pointer)
  GetSecTxmTbl         0x001a0f28 -> +0x08   (pointer)
  GetStageAnimDatFile  0x001a0f88 -> +0x02   (SHORT, -1 == absent)
  GetStageMapDatFile   0x001a0f68 -> +0x00   (SHORT)
  GetStageTransTexNum  0x001a0f48 -> +0x38   (SHORT)
  ... and the pointer accessors at +0x0c/0x10/0x14/0x18/0x1c/0x20/0x24/
      0x28/0x2c/0x30/0x34/0x3c/0x40/0x44.
NOTE: +0x02 is anim_dat_file_id / GetStageAnimDatFile (Map_Read 0x001ee098,
Map_Change 0x001ee2aa gate on `!= -1`).  The clean room previously named
this accessor `GetStageMapTrmFile`, and survey 2026-08-11i reported it as
"mapTrmFile"; both were mislabels for the same +0x02 halfword.

+0x4c archive_name_list is the NULL-terminated char* list that Map_Read /
Map_Change hand to ALArchiveImp::CreateTry -- the authored equivalent of
the clean room's hard-coded per-line archive tables.  It is emitted here so
the two can be diffed.

GLOBAL DIAGRAM IDENTITY (added 2026-08-13, the sparse-id fix)
------------------------------------------------------------
+0x14 schedule_ptr resolves against the ELF symbol table to exactly one of
the authored `schedule_Yam_A##` / `schedule_Chu_B##` / `schedule_Osa_C##` /
`schedule_Tok_D##` / `schedule_Tok_COND` / `schedulejoin0` arrays.  That is
the PROOF of which line each of the 78 global diagram slots belongs to and
what its authored per-line ordinal is.  The layout it yields is SPARSE with
respect to the shipped schedules:

    Yamanote  A00..A10  ->  0..10
    Chuo      B00..B18  -> 11..29    (B01/B03/B05/B07 are 40-byte
                                      terminator-only arrays = unshipped,
                                      but they still own their id)
    Osaka     C00..C12  -> 30..42
    Tokaido   D00..D17  -> 43..60
    conductor block     -> 61..64    (61 re-uses Yam_A09, 62 Chu_B02,
                                      63 Osa_C04, 64 is Tok_COND) --
                                      matches the independently recorded
                                      type-15 selector at 0x3d..0x3f
    join                -> 65..77    (all share `schedulejoin0`)

Corroborated independently by each root's own archive list: ids 11..29 all
carry ChuoModel.aar, 30..42 OsakaModel.aar, 43..60 TokaidoModel.aar.

The clean room previously computed a DENSE id from the shipped schedules
only (Chuo base 11, Osaka base 26, Tokaido base 39), which shifted every
Osaka and Tokaido diagram by 4 and most of Chuo by 1..4.  kDiagramLineId /
kDiagramLineOrdinal / kDiagramScheduleName / kDiagramRole below are the
single shared lookup that replaces that formula.
"""
import struct
import subprocess
import re

ELF = "$HOME/code/dgtyp3zzzz.tar/dgf"
OUT = ("$HOME/code/densha_de_go_reimplementation/"
       "src/gamelogic/stage_data_tbl.h")

SEGS = []
for line in subprocess.run(["readelf", "-lW", ELF],
                           capture_output=True, text=True).stdout.splitlines():
    m = re.match(r"\s*LOAD\s+0x([0-9a-f]+)\s+0x([0-9a-f]+)\s+0x[0-9a-f]+\s+"
                 r"0x([0-9a-f]+)\s+0x[0-9a-f]+", line)
    if m:
        SEGS.append((int(m.group(1), 16), int(m.group(2), 16),
                     int(m.group(3), 16)))

blob = open(ELF, "rb").read()


def rd(va, n):
    for off, base, sz in SEGS:
        if base <= va < base + sz and va + n <= base + sz:
            return blob[off + (va - base):off + (va - base) + n]
    return None


def u32(va):
    return struct.unpack("<I", rd(va, 4))[0]


def s16(va):
    return struct.unpack("<h", rd(va, 2))[0]


def cstr(va):
    b = rd(va, 128)
    if b is None:
        return None
    return b.split(b"\0")[0].decode("ascii", "replace")


GAMEDATA_ALL = 0x422848
N_DIAGRAMS = 78            # initGameData: `if (0x4d < (uint)param_1) return;`
STATION_CHAIN_ROWS = 0x21  # initGameData: Xcalloc(0x210) / 0x10, loop to 0x21

# DGF_StageDataTable pointer fields, (c-name, byte offset, accessor)
PTR_FIELDS = [
    ("area_pac_tbl",          0x04, "GetAreaPacTbl"),
    ("sec_txm_tbl",           0x08, "GetSecTxmTbl"),
    ("train_signal_tbl",      0x0c, "GetStageTrainSignalTbl"),
    ("flare_tree",            0x10, "GetStageFlareTree"),
    ("flare_model_list",      0x14, "GetStageFlareModelList"),
    ("delete_model_list",     0x18, "GetStageDeleteModelList"),
    ("wire_model_list",       0x1c, "GetStageWireModelList"),
    ("map_anim_list",         0x20, "GetStageMapAnimList"),
    ("afar_model_list",       0x24, "GetStageAfarModelList"),
    ("move_model_list",       0x28, "GetStageMoveModelList"),
    ("tree_grp",              0x2c, "GetStageTreeGrp"),
    ("stage_anim_func",       0x30, "GetStageAnimFunc"),
    ("sig_anim_tbl",          0x34, "GetSigAnimTbl"),
    ("human_model_list",      0x3c, "GetHumanModelList"),
    ("reflection_model_list", 0x40, "GetReflectionModelList"),
    ("scroll_model_list",     0x44, "GetScrollModelList"),
    ("stage_id_list",         0x48, None),
    ("archive_name_list",     0x4c, None),
    ("stage_rail_id_list",    0x50, None),
]

gd_ptrs = struct.unpack("<%dI" % N_DIAGRAMS,
                        rd(GAMEDATA_ALL, N_DIAGRAMS * 4))

# ------------------------------------------------- global diagram identity
# ELF symbol table: address -> name (the schedule arrays are LOCAL OBJECTs,
# so they are present in .symtab even though nothing exports them).
_syms = {}
for _line in subprocess.run(["readelf", "-sW", ELF],
                            capture_output=True, text=True).stdout.splitlines():
    _m = re.match(r"\s*\d+:\s+([0-9a-f]+)\s+(\d+)\s+\S+\s+\S+\s+\S+\s+\S+\s+(\S+)",
                  _line)
    if _m:
        _syms.setdefault(int(_m.group(1), 16), re.sub(r"^_ZL\d+", "", _m.group(3)))

# Which line each schedule-symbol prefix belongs to, and the clean room's
# own naming for it (line_schedule_data.h uses "CHU B00" style names).
_LINE_OF_PREFIX = {"Yam": (0, "YAM"), "Chu": (1, "CHU"),
                   "Osa": (2, "OSA"), "Tok": (3, "TOK")}

dia_sched_va = []
dia_sched_name = []   # clean-room form, e.g. "CHU B02" / "TOK COND" / "JOIN"
dia_line = []         # 0..3, -1 for join (no single line)
dia_ordinal = []      # authored per-line ordinal (B##/C##/D## number), -1 join
for i, p in enumerate(gd_ptrs):
    sva = struct.unpack("<I", rd(p + 0x14, 4))[0]
    sym = _syms.get(sva, "0x%x" % sva)
    dia_sched_va.append(sva)
    m = re.match(r"^schedule_(Yam|Chu|Osa|Tok)_([A-D])(\d\d)$", sym)
    if m:
        line, pfx = _LINE_OF_PREFIX[m.group(1)]
        dia_line.append(line)
        dia_ordinal.append(int(m.group(3)))
        dia_sched_name.append("%s %s%s" % (pfx, m.group(2), m.group(3)))
        continue
    m = re.match(r"^schedule_(Yam|Chu|Osa|Tok)_COND$", sym)
    if m:
        line, pfx = _LINE_OF_PREFIX[m.group(1)]
        dia_line.append(line)
        dia_ordinal.append(-1)
        dia_sched_name.append("%s COND" % pfx)
        continue
    assert sym.startswith("schedulejoin"), \
        "diagram %d: unrecognised schedule symbol %r" % (i, sym)
    dia_line.append(-1)
    dia_ordinal.append(-1)
    dia_sched_name.append("JOIN")

# Role, derived from the data rather than asserted:
#   JOIN      - the shared `schedulejoin0` array
#   CONDUCTOR - a `*_COND` schedule, or a root whose schedule_ptr DUPLICATES
#               an earlier root's (61/62/63 re-use Yam_A09 / Chu_B02 /
#               Osa_C04 -- the conductor selector's three train slots)
#   DRIVER    - everything else: the line menus' selectable diagrams
ROLE_DRIVER, ROLE_CONDUCTOR, ROLE_JOIN = 0, 1, 2
dia_role = []
_seen_sched = {}
for i, sva in enumerate(dia_sched_va):
    if dia_sched_name[i] == "JOIN":
        dia_role.append(ROLE_JOIN)
    elif dia_sched_name[i].endswith(" COND") or sva in _seen_sched:
        dia_role.append(ROLE_CONDUCTOR)
    else:
        dia_role.append(ROLE_DRIVER)
    _seen_sched.setdefault(sva, i)

# Self-proving bounds on the layout this table exists to lock down.
_drv = [i for i, r in enumerate(dia_role) if r == ROLE_DRIVER]
assert _drv == list(range(0, 61)), "driver block moved: %r" % _drv[:5]
for _ln, _lo, _hi in ((0, 0, 10), (1, 11, 29), (2, 30, 42), (3, 43, 60)):
    assert all(dia_line[i] == _ln for i in range(_lo, _hi + 1)), \
        "line %d block %d..%d broke" % (_ln, _lo, _hi)
    assert [dia_ordinal[i] for i in range(_lo, _hi + 1)] == \
        list(range(0, _hi - _lo + 1)), "line %d ordinals not 0..n" % _ln
assert [i for i, r in enumerate(dia_role) if r == ROLE_CONDUCTOR] == [61, 62, 63, 64]
assert [i for i, r in enumerate(dia_role) if r == ROLE_JOIN] == list(range(65, 78))

# ---------------------------------------------------------------- game data
# Walk every reachable DGF_GameData (the 78 roots plus every +0x20 segment
# link) and assign each a dense clean-room index.
gd_index = {}
gd_order = []


def intern_gd(va):
    if va == 0:
        return -1
    if va in gd_index:
        return gd_index[va]
    gd_index[va] = len(gd_order)
    gd_order.append(va)
    return gd_index[va]


for p in gd_ptrs:
    va = p
    seen = set()
    while va and va not in seen:
        seen.add(va)
        intern_gd(va)
        va = u32(va + 0x20)

# ------------------------------------------------------------- stage tables
sd_index = {}
sd_order = []


def intern_sd(va):
    if va == 0:
        return -1
    if va not in sd_index:
        sd_index[va] = len(sd_order)
        sd_order.append(va)
    return sd_index[va]


gd_rows = []
for va in gd_order:
    b = rd(va, 0x2c)
    w = struct.unpack("<11I", b)
    meta = w[9]
    m = struct.unpack("<8I", rd(meta, 0x20))
    gd_rows.append(dict(
        va=va,
        diagram_global_index=w[0],
        time_zone_policy=w[1],
        chain_boundary_station=struct.unpack("<i", b[0x1c:0x20])[0],
        next_index=-1,               # patched below
        next_va=w[8],
        day=intern_sd(w[3]),
        night=intern_sd(w[4]),
        meta_dir=m[4],               # metadata +0x10
        meta_start=struct.unpack("<i", rd(meta, 0x20)[0x18:0x1c])[0],
        meta_end=struct.unpack("<i", rd(meta, 0x20)[0x1c:0x20])[0],
    ))
for r in gd_rows:
    r["next_index"] = gd_index.get(r["next_va"], -1) if r["next_va"] else -1

# Self-proving bound: gameDataAll[i]->+0x00 == i for the 78 roots.
for i, p in enumerate(gd_ptrs):
    assert gd_rows[gd_index[p]]["diagram_global_index"] == i, \
        "diagram %d identity word broke" % i

# archive-name lists (interned separately so identical lists share storage)
arc_lists = []
arc_index = {}


def intern_arc(va):
    if va == 0:
        return -1
    if va in arc_index:
        return arc_index[va]
    names = []
    q = va
    while True:
        p = u32(q)
        if p == 0:
            break
        names.append(cstr(p))
        q += 4
        assert len(names) < 64, "archive list runaway at 0x%x" % va
    arc_index[va] = len(arc_lists)
    arc_lists.append(names)
    return arc_index[va]


sd_rows = []
for va in sd_order:
    row = dict(va=va,
               map_dat_file_id=s16(va),
               anim_dat_file_id=s16(va + 2),
               stage_trans_tex_num=s16(va + 0x38))
    for name, off, _acc in PTR_FIELDS:
        row[name] = u32(va + off)
    row["archive_list"] = intern_arc(row["archive_name_list"])
    sd_rows.append(row)

# --------------------------------------------------------------- emit header
L = []
A = L.append
A("// stage_data_tbl.h - authored DGF_GameData / DGF_StageDataTable corpus")
A("// extracted from the arcade ELF by tools/extract_stage_data.py.")
A("// gameDataAll @ 0x422848 (78 roots) -> DGF_GameData (0x2c) -> the day")
A("// (+0x0c) and night (+0x10) DGF_StageDataTable rows (0x54 each), the")
A("// two rows GetBgMapTimeMode selects between as readGameDataAddr[mode+3].")
A("// Pointer-valued stage fields are preserved as their raw 32-bit ARM VAs:")
A("// they are opaque authored tokens to the clean room, but identity and")
A("// null-ness (which is what changeLoadMap 0x001ee3a8 and the ~19 Get*")
A("// accessors actually branch on) are exact.")
A("// DO NOT EDIT BY HAND.")
A("#pragma once")
A("#include <cstdint>")
A("")
A("namespace dgf {")
A("")
A("// One authored DGF_StageDataTable row (0x54 bytes in the ELF).")
A("struct StageDataTable {")
A("    int32_t va;                   // ELF address of the record (identity)")
A("    int16_t map_dat_file_id;      // +0x00 GetStageMapDatFile")
A("    int16_t anim_dat_file_id;     // +0x02 GetStageAnimDatFile (-1 = none)")
A("    int16_t stage_trans_tex_num;  // +0x38 GetStageTransTexNum")
for name, off, acc in PTR_FIELDS:
    A("    uint32_t %-22s // +0x%02x%s" %
      (name + ";", off, (" " + acc) if acc else ""))
A("    int32_t archive_list;         // index into kStageArchiveLists, -1 none")
A("};")
A("")
A("// One authored DGF_GameData record (0x2c bytes in the ELF). Roots 0..77")
A("// are gameDataAll[i]; higher indices are +0x20 chain segments.")
A("struct GameDataRec {")
A("    int32_t va;")
A("    int32_t diagram_global_index;   // +0x00")
A("    int32_t time_zone_policy;       // +0x04")
A("    int32_t chain_boundary_station; // +0x1c")
A("    int32_t next_index;             // +0x20 as an index, -1 = end")
A("    int32_t day;                    // +0x0c -> kStageDataTables index")
A("    int32_t night;                  // +0x10 -> kStageDataTables index")
A("    int32_t meta_dir;               // metadata +0x10 (1 = ascending)")
A("    int32_t meta_start;             // metadata +0x18")
A("    int32_t meta_end;               // metadata +0x1c")
A("};")
A("")
A("constexpr int kDiagramCountStage = %d;" % N_DIAGRAMS)
A("constexpr int kStationChainRows = %d;  // initGameData Xcalloc(0x210)/0x10"
  % STATION_CHAIN_ROWS)
A("constexpr int kGameDataRecCount = %d;" % len(gd_rows))
A("constexpr int kStageDataTableCount = %d;" % len(sd_rows))
A("")
A("// ── GLOBAL DIAGRAM IDENTITY (gameDataAll[i] +0x14 schedule_ptr resolved")
A("// against the ELF symbol table) ────────────────────────────────────────")
A("// This is the ONE authored answer to \"which line does global diagram i")
A("// belong to, and which authored per-line diagram is it\".  The layout is")
A("// SPARSE: Chuo owns 11..29 including the four unshipped slots B01/B03/")
A("// B05/B07 (40-byte terminator-only arrays in the ELF), so Osaka starts")
A("// at 30 and Tokaido at 43 -- NOT at the 26/39 a dense count of the")
A("// shipped schedules produces.  Every consumer of a global diagram id")
A("// (archive lists, difficulty tier, bg_light_no, teitsu/taikou chains,")
A("// the rain table, save slots, the ATS line band, train formations)")
A("// must resolve the line through kDiagramLineId, never through a range")
A("// test on the id.  DO NOT EDIT BY HAND.")
A("enum DiagramRole : int8_t {")
A("    kDiagramRoleDriver = 0,     // selectable in a line's diagram menu")
A("    kDiagramRoleConductor = 1,  // 61..64, the type-15 conductor selector")
A("    kDiagramRoleJoin = 2,       // 65..77, the coupling diagrams")
A("};")
A("")
A("// Line owning each global diagram: 0 Yamanote, 1 Chuo, 2 Osaka,")
A("// 3 Tokaido, -1 join (no single line).")
A("constexpr int8_t kDiagramLineId[%d] = {%s};" %
  (N_DIAGRAMS, ", ".join(str(v) for v in dia_line)))
A("")
A("// Authored per-line ordinal: the ## of A##/B##/C##/D##.  -1 for the")
A("// COND and join diagrams, which have no line-menu ordinal.")
A("constexpr int8_t kDiagramLineOrdinal[%d] = {%s};" %
  (N_DIAGRAMS, ", ".join(str(v) for v in dia_ordinal)))
A("")
A("constexpr int8_t kDiagramRole[%d] = {%s};" %
  (N_DIAGRAMS, ", ".join(str(v) for v in dia_role)))
A("")
A("// The schedule array each root points at, in line_schedule_data.h's own")
A("// naming, so a clean-room ExtractedSchedule can be matched to its real")
A("// global id by name.")
A("constexpr const char* kDiagramScheduleName[%d] = {%s};" %
  (N_DIAGRAMS, ", ".join('"%s"' % v for v in dia_sched_name)))
A("")
A("// gameDataAll[i] -> kGameDataRecs index, for global diagram i.")
A("constexpr int16_t kGameDataRoot[%d] = {%s};" %
  (N_DIAGRAMS, ", ".join(str(gd_index[p]) for p in gd_ptrs)))
A("")
A("constexpr GameDataRec kGameDataRecs[%d] = {" % len(gd_rows))
for r in gd_rows:
    A("    {0x%x, %d, %d, %d, %d, %d, %d, %d, %d, %d},"
      % (r["va"], r["diagram_global_index"], r["time_zone_policy"],
         r["chain_boundary_station"], r["next_index"], r["day"], r["night"],
         r["meta_dir"], r["meta_start"], r["meta_end"]))
A("};")
A("")
A("constexpr StageDataTable kStageDataTables[%d] = {" % len(sd_rows))
for r in sd_rows:
    vals = ", ".join("0x%x" % r[n] for n, _o, _a in PTR_FIELDS)
    A("    {0x%x, %d, %d, %d, %s, %d},"
      % (r["va"], r["map_dat_file_id"], r["anim_dat_file_id"],
         r["stage_trans_tex_num"], vals, r["archive_list"]))
A("};")
A("")
A("// Null-terminated archive-name lists (+0x4c), the names Map_Read /")
A("// Map_Change pass to ALArchiveImp::CreateTry.")
A("constexpr int kStageArchiveListCount = %d;" % len(arc_lists))
A("constexpr int kStageArchiveListMax = %d;" %
  (max(len(a) for a in arc_lists) if arc_lists else 0))
A("constexpr const char* kStageArchiveLists[%d][%d] = {" %
  (max(1, len(arc_lists)), (max(len(a) for a in arc_lists) if arc_lists else 0) + 1))
for a in arc_lists:
    A("    {%s nullptr}," % "".join('"%s", ' % n for n in a))
A("};")
A("")
A("}  // namespace dgf")
A("")
open(OUT, "w").write("\n".join(L) + "\n")

print("gameDataAll roots: %d, distinct GameData records: %d, distinct "
      "StageDataTables: %d, archive lists: %d"
      % (N_DIAGRAMS, len(gd_rows), len(sd_rows), len(arc_lists)))
for i, r in enumerate(sd_rows):
    print("  stage[%d] @0x%x mapDat=%d animDat=%d transTex=%d areaPac=0x%x "
          "secTxm=0x%x arc=%d %s"
          % (i, r["va"], r["map_dat_file_id"], r["anim_dat_file_id"],
             r["stage_trans_tex_num"], r["area_pac_tbl"], r["sec_txm_tbl"],
             r["archive_list"],
             arc_lists[r["archive_list"]] if r["archive_list"] >= 0 else []))
print("day/night stage index per diagram root:")
for i, p in enumerate(gd_ptrs):
    r = gd_rows[gd_index[p]]
    print("  dia %2d day=%d night=%d chain_next=%d dir=%d st=%d..%d"
          % (i, r["day"], r["night"], r["next_index"], r["meta_dir"],
             r["meta_start"], r["meta_end"]))
print("wrote", OUT)
