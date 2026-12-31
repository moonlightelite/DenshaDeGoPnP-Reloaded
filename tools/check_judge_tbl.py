#!/usr/bin/env python3
"""Check src/gamelogic/judge_tbl.h (kJudgeTbl, kJudgeTblFnvRow0/1) and scoring.h's ScoreTbl against the original ELF.

  python3 -I tools/check_judge_tbl.py [ELF]        (default /code/dgtyp3zzzz.tar/dgf, the shipped dgf)

judgeTbl = _ZL8judgeTbl @ 0x425f60, two rows of 0x1dc bytes (row = the Enjoy-mode flag at getDiaStatus()+0x20);
ScoreTbl = _ZL8ScoreTbl @ 0x429760, two rows of 0x10c bytes. The script prints the FNV-1a of each row and the words that differ
between the two judgeTbl rows (9 in the shipped ELF: +0x12c..+0x13c, +0x170, +0x1a8..+0x1b0), and exits 1 when a hash differs from
the constant in judge_tbl.h.
"""
import os
import re
import struct
import sys

ELF = sys.argv[1] if len(sys.argv) > 1 else "/code/dgtyp3zzzz.tar/dgf"
HERE = os.path.dirname(os.path.abspath(__file__))
HDR = os.path.join(HERE, "..", "src", "gamelogic", "judge_tbl.h")


def load_segments(path):
    f = open(path, "rb")
    hdr = f.read(52)
    phoff = struct.unpack("<I", hdr[28:32])[0]
    phentsize, phnum = struct.unpack("<HH", hdr[42:46])
    segs = []
    for i in range(phnum):
        f.seek(phoff + i * phentsize)
        p_type, p_offset, p_vaddr, _pa, p_filesz, p_memsz, _fl, _al = struct.unpack("<8I", f.read(32))
        if p_type == 1:
            segs.append((p_vaddr, p_filesz, p_offset, p_memsz))
    return f, segs


def read(f, segs, va, n):
    for (v, fs, off, ms) in segs:
        if v <= va and va + n <= v + fs:
            f.seek(off + (va - v))
            return f.read(n)
    raise SystemExit("VA 0x%x not file-backed" % va)


def fnv(b):
    h = 0x811C9DC5
    for x in b:
        h ^= x
        h = (h * 0x01000193) & 0xFFFFFFFF
    return h


f, segs = load_segments(ELF)
rows = [read(f, segs, 0x425F60 + i * 0x1DC, 0x1DC) for i in range(2)]
score = read(f, segs, 0x429760, 0x218)
hdr = open(HDR).read()
want = [int(m, 16) for m in re.findall(r"kJudgeTblFnvRow[01]\s*=\s*0x([0-9a-fA-F]+)u", hdr)]
got = [fnv(r) for r in rows]
print("judgeTbl row FNV-1a: 0x%08x 0x%08x (judge_tbl.h: %s)" % (got[0], got[1], " ".join("0x%08x" % w for w in want)))
print("ScoreTbl FNV-1a: 0x%08x (tests/enjoy_judge_test.cpp checks 0x8b34ba4f)" % fnv(score))
w0 = struct.unpack("<119I", rows[0])
w1 = struct.unpack("<119I", rows[1])
for i, (a, b) in enumerate(zip(w0, w1)):
    if a != b:
        fa, fb = struct.unpack("<f", struct.pack("<I", a))[0], struct.unpack("<f", struct.pack("<I", b))[0]
        print("  +0x%03x  row0 %d (%g as float)  row1 %d (%g as float)" % (i * 4, a, fa, b, fb))
sys.exit(0 if want == got else 1)
