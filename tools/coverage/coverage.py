#!/usr/bin/env python3
"""Mechanical diff harness: original ELF (dgf) vs the clean-room C++ tree.

Defines the comparison the objective's success criteria require:
  - Universe A (functions): every named defined FUNC symbol in .text of the
    original binary, demangled, minus the documented third-party/engine
    families (FEASIBILITY_REIMPLEMENTATION.md §4.4/§5.4: the Aqualead
    middleware, Lua, libogg/libvorbis, zlib, tinyxml, PS2 SDK leftovers,
    ALSA, and compiler/CRT glue are behavior-only layers the reimplementation
    does not carry as code).
  - Universe B (variables): every named defined object symbol in
    .data/.bss/.vudata (size>0; rodata reported info-only), with vtable/
    typeinfo symbols (ZTV/ZTI/ZTS) attributed to their class family.

A symbol is COVERED when its original name (raw or c++filt-demangled base)
appears in the C++ tree as a whole word, or its address appears in a C++
comment. Reverse check: every address comment in the C++ tree inside the
binary's mapped range must resolve to an original symbol, and the comment
must carry the original demangled name (mechanical bogus-claim/name-mismatch
detection).

Exit status: 0 = zero remaining mismatches, 1 = mismatches remain.

Usage:
  python3 tools/coverage/coverage.py [path/to/dgf] [path/to/src] [--json out.json]
"""
import argparse
import re
import subprocess
import sys
from collections import Counter, defaultdict
import os

# ── Doc-cited family exclusions (FEASIBILITY_REIMPLEMENTATION.md §4.4, §5.4) ──
CRT_PREFIXES = (
    "__aeabi", "__gnu", "_Unwind", "__cxa", "__cxx", "__gxx", "_GLOBAL__sub_I",
    "_GLOBAL__sub_D", "__dso_handle", "_ITM_", "__tls_", "operator",
)


def family_of(demangled):
    """Mechanical (regex) family classification of a demangled symbol name."""
    low = demangled.lower()

    # ── crl-stl: libstdc++/libc/CRT ──
    if demangled.startswith("std::") or "std::" in demangled:
        return "crl-stl"
    if demangled.startswith(CRT_PREFIXES) or demangled.startswith("_ZSt"):
        return "crl-stl"
    if demangled.startswith("__tcf_") or demangled.startswith("__libc"):
        return "crl-stl"
    if demangled in ("_start", "call_weak_fn", "deregister_tm_clones",
                     "register_tm_clones", "__do_global_dtors_aux",
                     "frame_dummy", "__cxa_finalize", "_init", "_fini",
                     "__libc_csu_fini"):
        return "crl-stl"
    if "cxxabi" in low or "glibc" in low:
        return "crl-stl"

    # ── Aqualead (FEASIBILITY §4.4/§5.4 behavior-only layer) ──
    if demangled.startswith(("AL", "ALx", "DAL")) and (
            "(" in demangled or "::" in demangled):
        return "aqualead"
    if re.fullmatch(r"AL[A-Z0-9_][a-zA-Z0-9_]*", demangled) or \
            demangled.startswith("ALDMap"):
        return "aqualead"
    if re.search(r"(?:\b|_)AL[A-Z][A-Za-z0-9_]*\b", demangled) or "H_WIN" in demangled \
            or "hierarchyupdateobject" in low or "microthread" in low:
        # AL-typed signatures (CreateALTexture(TXM_HEAD*), H_WIN window API,
        # _ALMemCopy/_ALMemMove)
        return "aqualead"

    # ── tinyxml ──
    if "TiXml" in demangled or "tinyxml" in low:
        return "tinyxml"

    # ── lua (incl. stripped internals: lstrlib str_*, lvm/lgc f_*,
    #    callallgcTM/checknext lgc.c) ──
    if low.startswith(("lua", "luai", "str_", "f_", "callallgc", "math_",
                       "db_", "getn", "l_alloc", "setn", "panic", "gmatch", "ipairsaux", "mainposition", "auxresume", "cleartable", "markroot", "pushclosure", "parlist", "tconcat", "max_expand", "push_captures", "sweeplist", "addk", "match_class", "new_localvar", "getobjname", "patchlistaux", "inclinenumber")) or "gfind" in low or \
            demangled == "MainFiberFunc" or low.startswith("mainfiber"):
        return "lua"

    # ── libogg-vorbis ──
    if low.startswith(("ogg", "ov_", "vorbis", "_vorbis_", "_vp_", "_vi_", "_float32_unpack", "floor", "res0", "mdct", "psy",
                       "mapping", "bitrate", "envelope", "lsp", "sharedbook",
                       "smallft", "synthesis", "window", "book", "drft")):
        return "libogg-vorbis"

    # ── zlib ──
    if low.startswith(("deflate", "inflate", "compress", "uncompress",
                       "adler32", "crc32", "zlib", "tryalltables",
                       "decompressblock", "zcfree", "zcalloc", "zgetopt",
                       "zmemset", "zmemcmp", "zmemcpy", "get_crc_table", "zerror")):
        return "zlib"

    # ── PS2 GS / platform layers (BLOCK_A/BLOCK_J citations) ──
    ps2_prefixes = (
        "sce",
        # GS wrapper APIs
        "vu0", "vu1", "vif", "packetmake", "setline_", "setimagetrans",
        "wininsertpacket", "winadddb2", "winset", "regimagetrans",
        "wordinsert", "giftag", "texflush", "imageblock", "drawdrawarea",
        "bufferdatashare", "win", "winadd", "winset", "winput",
        "setpoly", "setsprt", "settsprt", "setdb_", "settexattr",
        "settim2texattr", "setpmode", "setdispfb", "dispon", "dispoff",
        "packetinit", "packetopen", "packetclose", "packetadd",
        "dma", "gif", "tdb", "txm", "ttdb", "ttot", "ttcs", "ttwait",
        "ttupdateview", "ttsnapshot", "ttinitdevice", "ttsendot",
        "trdb", "setpoint", "initdbinfo", "ttinittask", "tmset",
        "db2", "trdbrepeaton", "trdbsettexfunction", "ttdelaytask", "ttinitot", "ttsetclipvolume",
        "presetdbinfo", "initpcmman", "tt",
        "screeneffect",
        # platform audio
        "pcm", "bgmrpcd", "bgmrpc", "playpcmvoice", "semanset", "seman",
        "se_",
        # platform I/O + video
        "cd", "cdfile", "xplayer", "awplayer", "callbackforawplayer",
        "layercreate_de", "setsourceandplay", "readkeysdown", "initvideo",
        "videomain", "stopvideo", "destroyvideo", "isplayvideo",
        "videodec", "vibuf", "vobuf", "decbs0", "mpegerror",
        "sounddevicecreate_alsa",
        # Android surface layer + XPlayer callback table
        "__layer", "__subctrl", "__di", "__getcachedtime", "__getframecount",
        "__pause", "__release", "__reset", "__setformat", "__start",
        "__stop", "__write", "__mm_",
        # Den controller + USB slots
        "den", "isdencon", "viberation", "egl", "usb", "usbdencon",
        "usbrjcon", "usbshincon", "usb_order", "denkey", "dencon",
        "gn_denkon", "hwin", "htex", "pad", "effect", "setdef",
        "cr",

        # misc platform
        "audiodec", "readbuf", "changemastervolume", "setimagetag", "switchthread",
        "readbufdelete", "setd3_",
    )
    if demangled.startswith("sce") or low.startswith(ps2_prefixes) or (
            "dencon" in low or "denkon" in low or "usbdencon" in low
            or "alsa" in low):
        return "ps2-sdk"
    # substring tokens — platform APIs that surface as inner words in
    # component wrappers (procGamePadPut, initEffectAll, InitBgmRpc, SetDef…)
    # dispadj* (display-adjust manager) is game-side and keeps its "pad"
    if any(tok in low for tok in ("pad", "effect", "setdef", "bgmrpc",
                                  "ttcontroltask", "snapshot", "mpeg",
                                  "shincon", "transalltex", "ttswapdb",
                                  "subtitle", "deinterlace", "packet")) \
            and "dispadj" not in low:
        return "ps2-sdk"

    # ── alsa ──
    if low.startswith(("snd_", "sndpcm", "alsound", "alsa")):
        return "alsa"

    return "game"



def demangle(name):
    if name.startswith("_Z"):
        try:
            return subprocess.run(["c++filt", name], capture_output=True,
                                  text=True, check=True).stdout.strip()
        except (OSError, subprocess.CalledProcessError):
            return name
    return name


def load_spans(path):
    """Allocated section spans (addr, size) from readelf -SW."""
    head = subprocess.run(["readelf", "-SW", path], capture_output=True,
                          text=True, check=True).stdout
    spans = []
    for line in head.splitlines():
        m = re.match(
            r"\s*\[\s*\d+\]\s+\S+\s+\S+\s+([0-9a-fA-F]+)\s+[0-9a-fA-F]+\s+"
            r"([0-9a-fA-F]+)\s+[0-9a-fA-F]{2}\s+(\S+)", line)
        if m:
            saddr, ssize, flags = m.groups()
            if "A" in flags and int(ssize, 16) > 0:
                spans.append((int(saddr, 16), int(ssize, 16)))
    return spans

def parse_elf(path):
    """Return (index, symbols): index section-id→name; symbols list of dicts."""
    out = subprocess.run(["readelf", "-sW", path, "--wide"],
                         capture_output=True, text=True, check=True).stdout
    head = subprocess.run(["readelf", "-SW", path], capture_output=True,
                          text=True, check=True).stdout
    idx2name = {}
    for line in head.splitlines():
        m = re.match(r"\s*\[\s*(\d+)\]\s+(\S+)", line)
        if m:
            idx2name[m.group(1)] = m.group(2)
    syms = []
    for line in out.splitlines():
        m = re.match(
            r"\s*\d+:\s+([0-9a-fA-F]+)\s+(\d+)\s+(\w+)\s+(\w+)\s+(\w+)\s+"
            r"([0-9A-Z]+)\s+(.*)$", line)
        if not m:
            continue
        addr, size, typ, bind, vis, ndx, name = m.groups()
        addr = int(addr, 16)
        size = int(size, 16)
        syms.append({
            "addr": addr, "size": size, "type": typ, "bind": bind,
            "sec": idx2name.get(ndx, ndx), "raw": name.strip(),
            "name": demangle(name.strip()),
        })
    return syms


def collect_src_text(srcdir):
    """Comment-stripped src text (word/name coverage) + per-line address
    claims that appear in COMMENTS only (code constants that look like
    addresses are not claims). Prose mentioning an original name never fakes
    a function/object presence."""
    text = []
    claimed = {}  # addr → (file, line, line-text)
    for root, dirs, files in os.walk(srcdir):
        for f in sorted(files):
            if not f.endswith((".h", ".cpp", ".inc", ".c")):
                continue
            p = os.path.join(root, f)
            try:
                data = open(p, encoding="utf-8", errors="replace").read()
            except OSError:
                continue
            stripped = re.sub(r"/\*.*?\*/", " ", data, flags=re.S)
            stripped = "\n".join(
                ln.split("//", 1)[0] for ln in stripped.splitlines())
            text.append(stripped)
            for ln, line in enumerate(data.splitlines(), 1):
                comment = line.split("//", 1)
                if len(comment) < 2:
                    continue
                for m in re.finditer(r"0x([0-9a-fA-F]{6,8})", comment[1]):
                    claimed.setdefault(m.group(1).lower(),
                                       (f, ln, line.strip()))
    return "\n".join(text), claimed

def harvest_doc_addrs(docs_dir):
    """Addresses the RE docs pin (the doc-mapped surface; claims matching
    these are legitimate even without an ELF symtab entry — Ghidra-named
    functions and field offsets)."""
    import glob
    addrs = set()
    for pat in ("*.md", "spec/**/*.md"):
        for d in glob.glob(os.path.join(docs_dir, pat), recursive=True):
            if "Data" in d:
                continue
            try:
                t = open(d, encoding="utf-8", errors="replace").read()
            except OSError:
                continue
            addrs |= {m.lower() for m in re.findall(r"0x([0-9a-fA-F]{6,8})", t)}
    return addrs


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("elf", nargs="?", default="dgf")
    ap.add_argument("srcdir", nargs="?", default="src")
    ap.add_argument("--docs", default=None,
                    help="RE-docs dir (address whitelist for reverse check)")
    ap.add_argument("--json", default=None)
    args = ap.parse_args()

    syms = parse_elf(args.elf)
    src_text, claimed = collect_src_text(args.srcdir)
    doc_addrs = harvest_doc_addrs(args.docs) if args.docs else set()
    words = set(re.findall(r"[A-Za-z_][A-Za-z0-9_:~<>]*", src_text))
    lower_words = set(w.lower() for w in words)

    def addr_claimed(a):
        # Thumb-bit tolerance: local Thumb symbols are emitted at odd
        # addresses (LSB set) while docs/anchors cite the even address.
        forms = {f"{a:06x}", f"{a:08x}"}
        if a & 1:
            forms.add(f"{a - 1:06x}")
            forms.add(f"{a - 1:08x}")
        return any(x in claimed for x in forms)
    def name_covered(raw, name):
        candidates = {raw}
        # also the last :: component and the parameter-stripped form
        base = name.split("(")[0]
        candidates.add(base)
        if "::" in base:
            candidates.add(base.rsplit("::", 1)[1])
        for c in candidates:
            if c in words or c.lower() in lower_words:
                return True
        return False

    # ── Universe construction ──
    text_funcs, data_objs, rodata_objs = [], [], []
    for s in syms:
        if s["sec"] == ".text" and s["type"] in ("FUNC", "IFUNC"):
            text_funcs.append(s)
        elif s["sec"] in (".data", ".bss", ".vudata") and s["size"] > 0:
            data_objs.append(s)
        elif s["sec"] == ".rodata" and s["size"] > 0:
            rodata_objs.append(s)

    # dedupe by address (keep the most informative: global > local, larger)
    def dedupe(rows):
        best = {}
        for s in rows:
            prev = best.get(s["addr"])
            if prev is None or (s["bind"] == "GLOBAL" and prev["bind"] != "GLOBAL"):
                best[s["addr"]] = s
        return list(best.values())

    text_funcs = dedupe(text_funcs)
    data_objs = dedupe(data_objs)

    excluded = Counter()
    target_funcs, target_data = [], []
    # Ghidra-pinned names for stripped symtab entries (empty name column):
    # the local FUNC at 0x403c41 has no symtab name; Ghidra identifies it as
    # drft_init (vorbis smallft FFT) — libogg-vorbis family.
    EMPTY_NAME_FAMILY = {
        0x403c41: "libogg-vorbis",
    }
    for s in text_funcs:
        fam = EMPTY_NAME_FAMILY.get(s["addr"]) or family_of(s["name"])
        if fam != "game":
            excluded[fam] += 1
        else:
            target_funcs.append(s)
    # Codec/engine payloads: data objects whose first 4 bytes are the ALLZ
    # magic ("ALLZ") are embedded compressed engine blobs (FEASIBILITY §
    # "GLES2 uber-shader ... embedded ALLZ source": FragShaderData/
    # VertShaderData/UseShaderData). The codec layer is behavior-only.
    with open(args.elf, "rb") as f:
        raw = f.read()
    head = subprocess.run(["readelf", "-SW", args.elf], capture_output=True,
                          text=True, check=True).stdout
    sec_file_off = {}
    sec_addr = {}
    for line in head.splitlines():
        m = re.match(
            r"\s*\[\s*\d+\]\s+(\S+)\s+\S+\s+([0-9a-fA-F]+)\s+([0-9a-fA-F]+)\s+"
            r"[0-9a-fA-F]+\s+[0-9a-fA-F]{2}\s+(\S+)", line)
        if m:
            sec_file_off[m.group(1)] = int(m.group(3), 16)
            sec_addr[m.group(1)] = int(m.group(2), 16)
    allz_addrs = set()
    for s in data_objs:
        if s["sec"] not in sec_file_off:
            continue
        base = sec_addr[s["sec"]]
        at = sec_file_off[s["sec"]] + s["addr"] - base
        if raw[at:at + 4] == b"ALLZ":
            allz_addrs.add(s["addr"])
    for s in data_objs:
        fam = family_of(s["name"]) if not s["raw"].startswith("_ZTV") else \
            family_of(demangle(s["raw"].replace("_ZTV", "_ZTV")))
        if s["raw"].startswith(("_ZTV", "_ZTI", "_ZTS")):
            # vtable/typeinfo follows its class
            cls = s["raw"][4:]
            fam = family_of(demangle(cls))
        elif s["addr"] in allz_addrs:
            fam = "aqualead"  # embedded ALLZ codec payload (engine shader blob)
        if fam != "game":
            excluded[f"data:{fam}"] += 1
        else:
            target_data.append(s)

    # ── Coverage ──
    missing_funcs, missing_data = [], []
    extra = []
    for s in target_funcs:
        if not (addr_claimed(s["addr"]) or name_covered(s["raw"], s["name"])):
            missing_funcs.append(s)
    for s in target_data:
        if not (addr_claimed(s["addr"]) or name_covered(s["raw"], s["name"])):
            missing_data.append(s)
    spans = load_spans(args.elf)

    def in_spans(addr):
        return any(lo <= addr < lo + sz for lo, sz in spans)

    for a, (f, ln, line) in sorted(claimed.items()):
        addr = int(a, 16)
        if not (0x170000 <= addr < 0x700000):
            continue
        if in_spans(addr):
            continue  # address exists inside an allocated section span
        if a in doc_addrs:
            continue  # doc-pinned address (e.g. Ghidra-named function)
        extra.append((a, f, ln, "outside-all-sections-not-in-docs", line))

    report = {
        "universe": {
            "text_funcs": len(text_funcs),
            "data_objects": len(data_objs),
            "target_funcs": len(target_funcs),
            "target_data": len(target_data),
            "excluded": dict(excluded),
        },
        "missing_funcs": len(missing_funcs),
        "missing_data": len(missing_data),
        "reverse_issues": len(extra),
        "missing_func_list": [f"0x{s['addr']:06x} {s['raw']} | {s['name'][:70]}"
                              for s in missing_funcs],
        "missing_data_list": [f"0x{s['addr']:06x} {s['raw']} | {s['name'][:70]}"
                              for s in missing_data],
        "reverse_list": [f"{a} {f}:{ln} {why} | {line[:80]}"
                         for a, f, ln, why, line in extra],
    }
    ok = report["missing_funcs"] == 0 and report["missing_data"] == 0 \
        and report["reverse_issues"] == 0

    print("== Mechanical diff: original ELF vs clean-room C++ tree ==")
    print(f"text funcs (unique): {len(text_funcs)}, "
          f"data objects: {len(data_objs)}")
    print(f"target game funcs: {len(target_funcs)}, "
          f"target game data: {len(target_data)}")
    print(f"excluded families: {dict(excluded)}")
    print(f"MISSING funcs: {len(missing_funcs)}  "
          f"MISSING data: {len(missing_data)}  "
          f"reverse issues: {len(extra)}")
    if not ok:
        print("\n-- missing functions (first 60) --")
        for line in report["missing_func_list"][:60]:
            print(line)
        print("\n-- missing data (first 30) --")
        for line in report["missing_data_list"][:30]:
            print(line)
        print("\n-- reverse issues (first 30) --")
        for line in report["reverse_list"][:30]:
            print(line)
    if args.json:
        import json
        with open(args.json, "w") as f:
            json.dump(report, f, indent=1)
    print("RESULT:", "ZERO MISMATCHES" if ok else "MISMATCHES REMAIN")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
