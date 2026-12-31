#!/usr/bin/env python3
"""Print kDiagramDoorChimeFrames[78] for src/gamelogic/diagram_meta_data.h: the per-diagram lead time (in frames) of the door-close chime.

startMapFunc case 3 (0x1e9968, Ghidra and Binary Ninja agree) plays the chime (MytrainPlay(0xa0)) when the game clock reaches
SaveStartNowTime - ceil(w / 60) with timecnt == w % 60, w = getGameData()->train_data_ptr_08->train_se_data_ptr_18->authored_word_10,
i.e. exactly w frames before the departure. Chain: gameDataAll @0x422848 [i] -> +0x08 train_data_ptr -> +0x18 train_se_data_ptr (an entry of
trainSeDat 0x4dc6c0, 0x14 stride) -> +0x10. Run:  python3 tools/extract_door_chime.py [ELF]
"""
import struct
import sys

ELF = sys.argv[1] if len(sys.argv) > 1 else "$HOME/code/dgtyp3zzzz.tar/dgf"
data = open(ELF, "rb").read()
phoff = struct.unpack_from("<I", data, 0x1c)[0]
phentsize, phnum = struct.unpack_from("<HH", data, 0x2a)
segs = []
for i in range(phnum):
    p_type, p_offset, p_vaddr, _pa, p_filesz, p_memsz, _fl, _al = struct.unpack_from("<8I", data, phoff + i * phentsize)
    if p_type == 1:
        segs.append((p_vaddr, p_offset, p_filesz, p_memsz))


def w(va):
    for (v, o, fs, ms) in segs:
        if v <= va < v + ms and va - v + 4 <= fs:
            return struct.unpack_from("<I", data, o + va - v)[0]
    raise ValueError("va %#x" % va)


vals = []
for i in range(78):
    rec = w(0x422848 + 4 * i)
    train = w(rec + 8)
    se = w(train + 0x18)
    if se == 0:   # the unshipped terminator-only diagrams (Chuo B01 / B03 / B05 / B07) have no train SE record
        vals.append(0)
        continue
    assert 0x4dc6c0 <= se < 0x4dc6c0 + 0x14 * 22 and (se - 0x4dc6c0) % 0x14 == 0, "diagram %d: se entry %#x" % (i, se)
    vals.append(w(se + 0x10))
print("constexpr int16_t kDiagramDoorChimeFrames[78] = {")
for r in range(0, 78, 13):
    print("    " + ", ".join(str(v) for v in vals[r:r + 13]) + ",")
print("};")
