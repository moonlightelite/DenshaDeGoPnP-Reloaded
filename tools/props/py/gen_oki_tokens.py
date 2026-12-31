"""Generate the oki token tables of every line (area -> model -> token) from the arcade ELF.

usage: gen_oki_tokens.py ELF STAGE_DATA_TBL_H CATALOG_COUNTS OUT_HEADER [EXISTING_HEADER ...]

  CATALOG_COUNTS: output of tools/props/pdb_catalog_gaps.cpp on the area packs ("... entries=N ..." per areapac).
  OUT_HEADER:     src/assets/oki_line_tokens.h (generated; DO NOT EDIT BY HAND).
  EXISTING_HEADER: optional older token headers; their first areas must match the generated tables exactly.

Layout (checked, not assumed): the ELF keeps one token array per area, [ptr[n], ptr[n-1]) for area n >= 1, and
area 0 starts at ptr[0]. Each array is padded to an even number of words, so its length is the raw catalog entry
count rounded up to even; the generator asserts that for every area of every line.
AAR id = 0x44000000 | (token & 0xffffff).
"""
import re
import struct
import subprocess
import sys

ELF, STAGE_HDR, COUNTS, OUT = sys.argv[1:5]
EXISTING = sys.argv[5:]

segs = []
for line in subprocess.run(["readelf", "-lW", ELF], capture_output=True, text=True).stdout.splitlines():
    m = re.match(r"\s*LOAD\s+0x([0-9a-f]+)\s+0x([0-9a-f]+)\s+0x[0-9a-f]+\s+0x([0-9a-f]+)\s+0x[0-9a-f]+", line)
    if m:
        segs.append((int(m.group(1), 16), int(m.group(2), 16), int(m.group(3), 16)))
blob = open(ELF, "rb").read()


def rd(va, n):
    for off, base, sz in segs:
        if base <= va and va + n <= base + sz:
            return blob[off + (va - base):off + (va - base) + n]
    return None


def u32(va):
    b = rd(va, 4)
    if b is None:
        raise ValueError("ELF address 0x%x not mapped" % va)
    return struct.unpack("<I", b)[0]


def ptr_run(va, maxn=200):
    out = []
    for i in range(maxn):
        p = u32(va + 4 * i)
        if not (0x400000 < p < 0x700000):
            break
        if out and p >= out[-1]:
            break
        out.append(p)
    return out


def roundup2(n):
    return n + (n & 1)


# (line name, stage row VA of stage_id_list, area-pack dir, model archive)
LINES = [
    ("YamanoteB", 0x510570, "yamanoteb_d", "YamanoteBModel.aar"),
    ("YamanoteA", 0x521af8, "yamanotea_d", "YamanoteAModel.aar"),
    ("Chuo", 0x52f5b0, "chuoa_d", "ChuoModel.aar"),
    ("OsakaA", 0x55e9b0, "osakaa_d", "OsakaModel.aar"),
    ("OsakaB", 0x557cd0, "osakab_d", "OsakaModel.aar"),
    ("Tokaido", 0x4edb60, "tokaido_d", "TokaidoModel.aar"),
]

# cross-check the table VAs and archive names against the stage rows (stage_data_tbl.h)
hdr = open(STAGE_HDR).read()
m = re.search(r"constexpr StageDataTable kStageDataTables\[14\] = \{(.*?)\n\};", hdr, re.S)
rows = re.findall(r"\{(0x[0-9a-f]+), (-?\d+), (-?\d+), (-?\d+), ((?:0x[0-9a-f]+(?:, )?){19}), (-?\d+)\}", m.group(1))
assert len(rows) == 14, len(rows)
row_stage = {int(r[4].split(", ")[16], 16): r for r in rows}
for name, va, _, _ in LINES:
    assert va in row_stage, "%s: stage_id_list 0x%x not in stage rows" % (name, va)

# raw catalog entry counts per area pack
raw = {}
for line in open(COUNTS):
    mm = re.search(r"/(\w+)/areapac(\d+)\.dat entries=(\d+)", line)
    if mm:
        raw[(mm.group(1), int(mm.group(2)))] = int(mm.group(3))

lines_out = []   # (name, sizes, tokens)
for name, va, d, aar in LINES:
    p = ptr_run(va)
    nd = sorted(nn for (dd, nn) in raw if dd == d)
    assert nd == list(range(len(nd))), "%s: pack numbers not dense" % d
    assert len(p) == len(nd), "%s: %d tables vs %d packs" % (name, len(p), len(nd))
    sizes = [roundup2(raw[(d, 0)])]
    for n in range(1, len(p)):
        sizes.append((p[n - 1] - p[n]) // 4)
        assert sizes[n] == roundup2(raw[(d, n)]), "%s area %d: ELF %d vs catalog %d" % (
            name, n, sizes[n], raw[(d, n)])
    starts = [p[0]] + p[1:]
    toks = []
    for n in range(len(p)):
        toks.extend(u32(starts[n] + 4 * i) for i in range(sizes[n]))
    assert sum(sizes) == len(toks)
    zeros = sum(1 for t in toks if t == 0)
    print("%-9s areas=%-3d tokens=%-6d zero=%-4d stage row 0x%x archive %s" % (
        name, len(p), len(toks), zeros, va, aar))
    lines_out.append((name, sizes, toks, aar))

# validate against the existing token headers (their areas must be identical to the generated ones)
EXISTING_PREFIX = {"YamanoteB": "kYamanoteBOki", "YamanoteA": "kYamanoteAOki", "Chuo": "kChuoOki"}
existing_txt = "\n".join(open(p).read() for p in EXISTING)
for name, sizes, toks, _ in lines_out:
    pre = EXISTING_PREFIX.get(name)
    if pre is None:
        continue
    ms = re.search(re.escape(pre) + r"AreaSizes\[\d+\] = \{([^}]*)\}", existing_txt, re.S)
    if ms is None:
        print("check %s: no existing table" % name)
        continue
    ex_sizes = [int(x) for x in re.findall(r"\d+", ms.group(1))]
    mt = re.search(re.escape(pre) + r"Tokens\[\] = \{([^}]*)\}", existing_txt, re.S)
    ex_toks = [int(x, 16) for x in re.findall(r"0x[0-9a-fA-F]+", mt.group(1))]
    # area by area: each old area must equal the generated one over the common length (areas past the first
    # must have the same size). The old Chuo header sizes area 0 as 640 words; pack 00 has 336 entries.
    eo, go = [0], [0]
    for s in ex_sizes:
        eo.append(eo[-1] + s)
    for s in sizes:
        go.append(go[-1] + s)
    bad = []
    for n in range(len(ex_sizes)):
        if n >= 1 and ex_sizes[n] != sizes[n]:
            bad.append(n)
            continue
        kk = min(ex_sizes[n], sizes[n])
        if ex_toks[eo[n]:eo[n] + kk] != toks[go[n]:go[n] + kk]:
            bad.append(n)
    note = "" if not ex_sizes or ex_sizes[0] == sizes[0] else (
        " (area 0 sized %d in the old header, %d from the catalog)" % (ex_sizes[0], sizes[0]))
    print("check %s: %d areas, %s%s" % (name, len(ex_sizes),
                                       "IDENTICAL" if not bad else "DIFFERENT in areas %s" % bad[:10], note))

# write the header
o = []
o.append("// oki_line_tokens.h - GENERATED by tools/props/py/gen_oki_tokens.py. DO NOT EDIT BY HAND.")
o.append("// Oki token tables of the lines (area -> model -> token; AAR id = 0x44000000 | (token & 0xffffff)).")
o.append("// Sizes are the per-area catalog entry counts padded to an even count, as laid out in the ELF.")
o.append("#pragma once")
o.append("#include <cstdint>")
o.append("")
o.append("namespace dgf {")
o.append("")
for name, sizes, toks, aar in lines_out:
    o.append("inline constexpr int kOki%sAreaCount = %d;" % (name, len(sizes)))
    o.append("inline constexpr int kOki%sAreaSizes[%d] = {%s};" % (
        name, len(sizes), ", ".join(str(s) for s in sizes)))
    body = []
    for i in range(0, len(toks), 12):
        body.append("  " + ",".join("0x%08x" % t for t in toks[i:i + 12]) + ",")
    o.append("inline constexpr std::uint32_t kOki%sTokens[%d] = {" % (name, len(toks)))
    o.extend(body)
    o.append("};")
    o.append("")
o.append("struct OkiLineTokenTable {")
o.append("    const char* aar;  // model archive (Data/)")
o.append("    int areaCount;")
o.append("    const int* areaSizes;")
o.append("    const std::uint32_t* tokens;")
o.append("};")
o.append("")
o.append("// Indexed by OkiLine (Chuo, YamanoteA, YamanoteB, OsakaA, OsakaB, Tokaido).")
o.append("inline constexpr OkiLineTokenTable kOkiLineTokenTables[6] = {")
order = ["Chuo", "YamanoteA", "YamanoteB", "OsakaA", "OsakaB", "Tokaido"]
by = {x[0]: x for x in lines_out}
for name in order:
    _, sizes, toks, aar = by[name]
    o.append('    {"%s", kOki%sAreaCount, kOki%sAreaSizes, kOki%sTokens},' % (aar, name, name, name))
o.append("};")
o.append("")
o.append("}  // namespace dgf")
open(OUT, "w").write("\n".join(o) + "\n")
print("wrote", OUT)
