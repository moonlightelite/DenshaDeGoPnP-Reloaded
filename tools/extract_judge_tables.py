#!/usr/bin/env python3
"""Extract the stop-judgment tables from the dgf ELF and print them:
  judgeTbl        @ 0x425F60  (profile stride 0x1DC; 0x18 = 6 floats per
                               difficulty tier; rows {outer, outer?, band1,
                               band2, exact, exactWindow} per BLOCK_H H3)
  overrun tbl     @ 0x425FD8  (0xC = 3 floats per tier: Ov1/Ov2/Ov3)
The full two-row table (and the ScoreTbl) is checked against src/gamelogic/judge_tbl.h by tools/check_judge_tbl.py.
"""
import struct
import sys

ELF = sys.argv[1] if len(sys.argv) > 1 else "$HOME/code/dgtyp3zzzz.tar/dgf"
blob = open(ELF, "rb").read()
FIRST_VA = 0x8000

def rd(va, n):
    return blob[va - FIRST_VA:va - FIRST_VA + n]

print("judgeTbl @0x425F60 (6 floats per difficulty tier, profile 0):")
for t in range(5):
    v = struct.unpack("<6f", rd(0x425F60 + t * 0x18, 24))
    print(f"  tier{t}: {[round(x, 3) for x in v]}")
print("overrun @0x425FD8 (3 floats per tier):")
for t in range(5):
    v = struct.unpack("<3f", rd(0x425FD8 + t * 0xC, 12))
    print(f"  tier{t}: {[round(x, 3) for x in v]}")
print("profile 1 tier0:", [round(x, 3) for x in struct.unpack("<6f", rd(0x425F60 + 0x1DC, 24))])
