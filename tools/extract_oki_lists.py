#!/usr/bin/env python3
"""Extract the per-stage oki model lists from the dgf ELF and emit src/assets/stage_oki_lists.h.

GameMappingDataMap (0x1eeabc) walks every OKI_TAG record once per area load and, for each record whose
raw model slot u = modelIndex & 0x7fff has SpecialModel[u] != 0 (CheckSpecialModel 0x1ef279), either deletes
the record (RilOkiCheckDeleteModel: modelIndex becomes 0x7fff, the span-terminator bit 15 is kept) or sets
flag bits in the record's first word:
    GetStageMapAnimList  hit  -> |= 0x800      (16-byte MAP_OKI_ANIM_TAG records, model_id s32 at +0, <0 ends)
    GetSigAnimTbl        hit  -> |= 0x200      (12-byte records, model_id s16 at +0, -1 ends)
    RilOkiCheckMoveModel hit  -> |= 0x101      (8-byte int16[4] records, id @+0, moving flag @+2 != 0, -1 ends)
    RilOkiCheckHumanModel hit -> |= 0x1000     (s16 list, <0 ends)
    RilOkiCheckReflectionModel hit -> |= 0x2000 (s16 list)
    RilOkiCheckScrollModel hit -> |= 0x4000    (12-byte s32[3] records, <0 ends)
and clamps distanceScaleClass (+0x16) to 0x1fff. trRilRendOki then reads bit 12 (human: HwgpHuman, skipped when
earlyLatelyCheck() != 0 or ViewType == 4) and passes bit 8..11 into the animation selection. Flare models
(GetStageFlareModelList, s16 list) get the DALModelCommand flare flag. The lists are authored static data of
the stage rows (DGF_StageDataTable, the 14 rows of kStageDataTables), so this script extracts each row's lists.

Usage: tools/extract_oki_lists.py > src/assets/stage_oki_lists.h   (reads $HOME/code/dgtyp3zzzz.tar/dgf)
"""
import re
import struct
import subprocess
import sys

import os

ELF = os.environ.get("DGF_ELF", "$HOME/code/dgtyp3zzzz.tar/dgf")
TBL_H = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src", "gamelogic", "stage_data_tbl.h")

SEGS = []
for line in subprocess.run(["readelf", "-lW", ELF], capture_output=True, text=True).stdout.splitlines():
    m = re.match(r"\s*LOAD\s+0x([0-9a-f]+)\s+0x([0-9a-f]+)\s+0x[0-9a-f]+\s+0x([0-9a-f]+)\s+0x[0-9a-f]+", line)
    if m:
        SEGS.append((int(m.group(1), 16), int(m.group(2), 16), int(m.group(3), 16)))
blob = open(ELF, "rb").read()


def rd(va, n):
    for off, base, sz in SEGS:
        if base <= va < base + sz and va + n <= base + sz:
            return blob[off + (va - base):off + (va - base) + n]
    raise ValueError("va 0x%x unmapped" % va)


def s16list(va, cap=4096):
    out = []
    for i in range(cap):
        v = struct.unpack("<h", rd(va + 2 * i, 2))[0]
        if v < 0:
            break
        out.append(v)
    return out


def moverecs(va, cap=2048):
    out = []
    for i in range(cap):
        a, b, c, d = struct.unpack("<4h", rd(va + 8 * i, 8))
        if a == -1:
            break
        out.append((a, b))
    return out


def s32recs(va, stride, cap=2048):
    out = []
    for i in range(cap):
        v = struct.unpack("<i", rd(va + stride * i, 4))[0]
        if v < 0:
            break
        out.append(v)
    return out


def sigrecs(va, cap=2048):
    out = []
    for i in range(cap):
        v = struct.unpack("<h", rd(va + 12 * i, 2))[0]
        if v == -1:
            break
        out.append(v)
    return out


# the 14 rows: parse the VA of each from stage_data_tbl.h (first field of every row of kStageDataTables)
txt = open(TBL_H).read()
body = txt[txt.index("constexpr StageDataTable kStageDataTables[14]"):]
rows = re.findall(r"\{(0x[0-9a-f]+), (-?\d+), (-?\d+), (-?\d+), ((?:0x[0-9a-f]+, ){19})", body)
assert len(rows) == 14, len(rows)
FIELDS = [("flare_model_list", 0x14), ("delete_model_list", 0x18), ("wire_model_list", 0x1c), ("map_anim_list", 0x20),
          ("move_model_list", 0x28), ("sig_anim_tbl", 0x34), ("human_model_list", 0x3c), ("reflection_model_list", 0x40),
          ("scroll_model_list", 0x44)]

out = []
out.append("// stage_oki_lists.h - the per-stage oki model lists (flare / delete / wire / map-anim / move / sig-anim /")
out.append("// human / reflection / scroll) of the 14 stage rows, extracted from the dgf ELF by tools/extract_oki_lists.py.")
out.append("// GameMappingDataMap (0x1eeabc) applies them to every OKI_TAG record at area load (see the script header).")
out.append("// DO NOT EDIT BY HAND.")
out.append("#pragma once")
out.append("#include <cstdint>")
out.append("namespace dgf {")
out.append("struct StageOkiLists {")
out.append("    const int16_t* flare;      // GetStageFlareModelList, s16, terminated by a negative id (nullptr = none)")
out.append("    const int16_t* del;        // GetStageDeleteModelList (RilOkiCheckDeleteModel)")
out.append("    const int16_t* wire;       // GetStageWireModelList (RilWallCheckWireModel)")
out.append("    const int16_t* mapAnim;    // GetStageMapAnimList: model ids (the 16-byte records' +0 word), terminated by -1")
out.append("    const int16_t* move;       // GetStageMoveModelList: (id, moving flag) pairs, terminated by -1")
out.append("    const int16_t* sigAnim;    // GetSigAnimTbl: model ids (the 12-byte records' +0 halfword), terminated by -1")
out.append("    const int16_t* human;      // GetHumanModelList (RilOkiCheckHumanModel)")
out.append("    const int16_t* refl;       // GetReflectionModelList")
out.append("    const int16_t* scroll;     // GetScrollModelList: model ids (the 12-byte records' +0 word), terminated by -1")
out.append("};")

lists = {}   # (row, field) -> (cname, values)
for r, (va, mdf, adf, stt, ptrs) in enumerate(rows):
    p = [int(x, 16) for x in re.findall(r"0x[0-9a-f]+", ptrs)]
    # p order: area_pac, sec_txm, train_signal, flare_tree, flare_model_list, delete, wire, map_anim, afar, move, tree_grp,
    #          stage_anim_func, sig_anim, human, reflection, scroll, stage_id_list, archive_name_list, stage_rail_id_list
    vals = {
        "flare_model_list": p[4], "delete_model_list": p[5], "wire_model_list": p[6], "map_anim_list": p[7],
        "move_model_list": p[9], "sig_anim_tbl": p[12], "human_model_list": p[13], "reflection_model_list": p[14],
        "scroll_model_list": p[15],
    }
    for name, _off in FIELDS:
        v = vals[name]
        if not v:
            continue
        if name in ("flare_model_list", "delete_model_list", "wire_model_list", "human_model_list", "reflection_model_list"):
            lists[(r, name)] = (v, s16list(v))
        elif name == "map_anim_list":
            lists[(r, name)] = (v, s32recs(v, 16))
        elif name == "scroll_model_list":
            lists[(r, name)] = (v, s32recs(v, 12))
        elif name == "move_model_list":
            lst = []
            for a, b in moverecs(v):
                lst += [a, b]
            lists[(r, name)] = (v, lst)
        elif name == "sig_anim_tbl":
            lists[(r, name)] = (v, sigrecs(v))

# unique by VA+field so rows sharing a list share the array
emitted = {}
for (r, name), (va, vals) in sorted(lists.items()):
    key = (va, name)
    if key in emitted:
        continue
    cname = "kOkiList_%s_%06x" % (name.replace("_model_list", "").replace("_list", "").replace("_tbl", ""), va)
    emitted[key] = cname
    term = [-1]
    arr = list(vals) + term
    out.append("inline constexpr int16_t %s[%d] = {%s};" % (cname, len(arr), ", ".join(str(int(x)) for x in arr)))
out.append("")
out.append("inline constexpr StageOkiLists kStageOkiLists[14] = {")
for r in range(14):
    def ref(name):
        k = None
        for (rr, nm), (va, vals) in lists.items():
            if rr == r and nm == name:
                k = emitted[(va, nm)]
        return k if k else "nullptr"
    out.append("    {%s, %s, %s, %s, %s, %s, %s, %s, %s}," % (
        ref("flare_model_list"), ref("delete_model_list"), ref("wire_model_list"), ref("map_anim_list"),
        ref("move_model_list"), ref("sig_anim_tbl"), ref("human_model_list"), ref("reflection_model_list"),
        ref("scroll_model_list")))
out.append("};")
out.append("}  // namespace dgf")
print("\n".join(out))
