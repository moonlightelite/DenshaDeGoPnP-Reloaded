#!/usr/bin/env python3
"""Local RE foundation for the original dgf ARM binary.

The Ghidra MCP server is offline; this script replaces it for the research
wave using the original binary directly. $HOME/code/dgtyp3zzzz.tar/dgf
is UNSTRIPPED; its .symtab carries the same function map Ghidra showed
(project-cited addresses match; Thumb entry = symbol addr & 1, bit 0
stripped before decode). DWARF covers only 3 vendor driver CUs (SW2001/
iDevice) -- the game code has NO DWARF; struct layouts come from project
spec plus disassembly offsets, not from the dwarf command.

Commands:
  syms PATTERN            regex over names -> addr size mode demangled
  near ADDR               which symbol contains ADDR (or closest below)
  disasm TGT [--len N]    capstone disasm of symbol/hex-addr (thumb-aware)
  rng ADDR1 ADDR2         disasm an explicit address range
  callees TGT             branch targets inside the function, name-resolved
  bytes ADDR [--len N]    raw bytes, hex
  dwarf TGT               vendor-DWARF only (no game coverage; ignore)

TGT = mangled/unmangled symbol name or 0x-prefixed hex address.
"""
import argparse
import bisect
import re
import subprocess
import sys

from elftools.elf.elffile import ELFFile
import capstone

BIN = "$HOME/code/dgtyp3zzzz.tar/dgf"
_cache = {}


def elf():
    if "elf" not in _cache:
        f = open(BIN, "rb")
        _cache["elf"] = (f, ELFFile(f))
    return _cache["elf"][1]


def symtab():
    """name -> (addr, size, thumb, is_func); addr has bit 0 stripped."""
    if "syms" not in _cache:
        syms = {}
        for s in elf().get_section_by_name(".symtab").iter_symbols():
            v = s.entry["st_value"]
            if not s.name or v == 0:
                continue
            is_func = s.entry["st_info"]["type"] == "STT_FUNC"
            rec = (v & ~1, s.entry["st_size"], bool(v & 1), is_func)
            prev = syms.get(s.name)
            if prev is None or (rec[3] and not prev[3]):
                syms[s.name] = rec
        _cache["syms"] = syms
    return _cache["syms"]


def demangled_map():
    """mangled -> demangled for every symbol (one c++filt batch)."""
    if "dmap" not in _cache:
        names = list(symtab().keys())
        p = subprocess.run(["c++filt"], input="\n".join(names).encode(),
                           capture_output=True)
        out = p.stdout.decode(errors="replace").splitlines()
        _cache["dmap"] = dict(zip(names, out))
    return _cache["dmap"]


def _load(addr, size):
    for seg in elf().iter_segments():
        if seg.header.p_type != "PT_LOAD":
            continue
        base = seg.header.p_vaddr
        if base <= addr < base + seg.header.p_filesz:
            off = addr - base
            data = seg.data()
            avail = seg.header.p_filesz - off
            return bytes(data[off:off + min(size, max(avail, 0))])
    return b""


def resolve(tgt):
    """TGT -> (addr, size, thumb, name_or_None)."""
    t = tgt.strip()
    is_hex = t.lower().startswith("0x") or (
        t and all(c in "0123456789abcdefABCDEF" for c in t))
    if is_hex:
        a = int(t, 16) & ~1
        name, size = None, 0
        for n, (sa, ss, st, sf) in symtab().items():
            if sf and ss and sa <= a < sa + ss:
                name, size = n, ss
                break
        return a, size, True, name
    syms = symtab()
    if t in syms:
        addr, size, thumb, _ = syms[t]
        return addr, size, thumb, t
    dmap = demangled_map()
    for n, rec in syms.items():
        if dmap.get(n) == t:
            addr, size, thumb, _ = rec
            return addr, size, thumb, n
    raise SystemExit(f"symbol not found: {tgt}")


def disasm_list(addr, size, thumb):
    md = capstone.Cs(capstone.CS_ARCH_ARM,
                     capstone.CS_MODE_THUMB if thumb else capstone.CS_MODE_ARM)
    md.detail = True
    md.skipdata = True
    code = _load(addr, size)
    if not code:
        raise SystemExit(f"no loadable bytes at {addr:#x}")
    return list(md.disasm(code, addr))


def _disasm_lines(addr, size, thumb):
    return [f"{i.address:08x}: {i.mnemonic:<10s} {i.op_str}"
            for i in disasm_list(addr, size, thumb)]


def cmd_syms(pat):
    rx = re.compile(pat, re.I)
    rows = []
    for n, (a, s, th, f) in symtab().items():
        if rx.search(n) or rx.search(demangled_map().get(n, "")):
            rows.append((n, a, s, th, f))
    rows.sort(key=lambda r: r[1])
    dm = demangled_map()
    for n, a, s, th, f in rows[:400]:
        print(f"{a:08x} {s:8d} {'F' if f else 'd'}{'T' if th else 'A'} "
              f"{n}   {dm.get(n, n)}")


def cmd_near(addr):
    syms = symtab()
    best = None
    for n, (a, s, th, f) in syms.items():
        if s and a <= addr < a + s:
            if best is None or a > best[1]:
                best = (n, a, s, th, f)
    dm = demangled_map()
    if best:
        n, a, s, th, f = best
        print(f"contained by: {n} @ {a:08x} size {s:#x} thumb={th} "
              f"func={f}  {dm.get(n, n)}")
    below = None
    for n, (a, s, th, f) in syms.items():
        if a < addr and (below is None or a > below[1]):
            below = (n, a, s, th, f)
    if below:
        n, a, s, th, f = below
        print(f"closest below: {n} @ {a:08x} size {s:#x} thumb={th} "
              f"func={f}  {dm.get(n, n)}  "
              f"(gap {addr - a - (s or 0)} bytes)")


def cmd_disasm(tgt, length):
    addr, size, thumb, name = resolve(tgt)
    dmap = demangled_map() if name else {}
    n = length or size or 0x100
    print(f"== {name or hex(addr)} @ {addr:08x} size {n:#x} "
          f"thumb={thumb} {dmap.get(name or '', '')}")
    for ln in _disasm_lines(addr, n, thumb):
        print(ln)


def cmd_rng(a1, a2):
    addr, _, thumb, _ = resolve(hex(a1))
    print(f"== range {addr:08x} .. {a2:08x} thumb={thumb}")
    for ln in _disasm_lines(addr, a2 - addr, thumb):
        print(ln)


def cmd_callees(tgt):
    addr, size, thumb, name = resolve(tgt)
    n = size or 0x100
    syms = symtab()
    addrs = sorted(a for a, s, t, f in syms.values() if s)
    by_addr = {a: n for n, (a, s, t, f) in syms.items()}
    dm = demangled_map()
    targets = []
    for i in disasm_list(addr, n, thumb):
        if i.mnemonic in ("bl", "blx"):
            m = re.search(r"0x[0-9a-f]+", i.op_str)
            if m:
                targets.append(int(m.group(0), 16) & ~1)
    out = []
    for t in sorted(set(targets)):
        pos = bisect.bisect_right(addrs, t) - 1
        if pos >= 0:
            a = addrs[pos]
            if t >= a:
                nm = by_addr.get(a, hex(a))
                out.append(f"{t:08x} {nm} +{t - a:#x}  {dm.get(nm, nm)}")
    for line in out:
        print(line)


def cmd_callers(tgt):
    if re.fullmatch(r"0x[0-9a-fA-F]+", tgt):
        taddr = int(tgt, 16) & ~1
    else:
        r = resolve(tgt)
        if not r or r[0] is None:
            print("symbol not found: " + tgt)
            return
        taddr = r[0]
    syms = symtab()
    hits = []
    for name, (a, s, t, f) in syms.items():
        if not f or not s:
            continue
        for i in disasm_list(a, s, t):
            if i.mnemonic in ("bl", "blx"):
                m = re.search(r"0x[0-9a-f]+", i.op_str)
                if m and (int(m.group(0), 16) & ~1) == taddr:
                    hits.append((a, name))
                    break
    hits.sort()
    for a, n in hits:
        print(f"{a:08x} {n}")
    if not hits:
        print("(no callers found)")
def cmd_bytes(addr_s, length):
    addr = int(addr_s, 16) & ~1
    n = length or 0x40
    b = _load(addr, n)
    print(f"== bytes {addr:08x} len {len(b):#x}")
    for off in range(0, len(b), 16):
        chunk = b[off:off + 16]
        hexs = " ".join(f"{c:02x}" for c in chunk)
        asc = "".join(chr(c) if 32 <= c < 127 else "." for c in chunk)
        print(f"{addr + off:08x}: {hexs:<48s} {asc}")


def _type_name(ty, depth=0):
    t = ty.value
    if not hasattr(t, "tag"):
        return t.name if hasattr(t, "name") else "?"
    tag = t.tag
    if tag in ("DW_TAG_typedef", "DW_TAG_const_type",
               "DW_TAG_volatile_type"):
        nxt = t.attributes.get("DW_AT_type")
        if nxt and depth < 6:
            return _type_name(nxt, depth + 1)
        return tag
    if tag in ("DW_TAG_pointer_type", "DW_TAG_reference_type"):
        nxt = t.attributes.get("DW_AT_type")
        base = _type_name(nxt, depth + 1) if nxt and depth < 6 else "?"
        return base + ("*" if tag == "DW_TAG_pointer_type" else "&")
    if tag == "DW_TAG_base_type":
        return t.attributes.get("DW_AT_name", b"?").value.decode()
    if tag in ("DW_TAG_structure_type", "DW_TAG_class_type",
               "DW_TAG_union_type", "DW_TAG_enumerator"):
        return t.attributes.get("DW_AT_name", b"?").value.decode()
    return tag


def _print_var(die, kind, max_local_lines=200):
    attrs = die.attributes
    nm = attrs.get("DW_AT_name")
    if not nm:
        return
    ty = attrs.get("DW_AT_type")
    tyname = _type_name(ty) if ty else "?"
    loc = attrs.get("DW_AT_location")
    locs = str(loc.value)[:90] if loc else ""
    print(f"  {kind:<6s} {nm.value.decode():<28s} {tyname:<24s} {locs}")


def cmd_dwarf(tgt):
    addr, size, thumb, name = resolve(tgt)
    if name is None:
        raise SystemExit("dwarf needs a named symbol")
    dwarf = elf().get_dwarf_info()
    found = False
    for cu in dwarf.iter_CUs():
        # walk only shallow: CU -> (namespace) -> subprogram
        top = cu.get_top_DIE()
        queue = [top] + list(top.iter_children())
        for die in queue:
            if die.tag not in ("DW_TAG_namespace", "DW_TAG_compile_unit",
                               "DW_TAG_subprogram"):
                continue
            sub = die if die.tag == "DW_TAG_subprogram" else \
                [c for c in die.iter_children() if c.tag == "DW_TAG_subprogram"]
            for sp in (sub if isinstance(sub, list) else [sub]):
                attrs = sp.attributes
                nm = attrs.get("DW_AT_name")
                lo = attrs.get("DW_AT_low_pc")
                if not nm or not lo:
                    continue
                lnk = attrs.get("DW_AT_linkage_name")
                if (lo.value & ~1) == addr and (
                        nm.value.decode() == name
                        or (lnk and lnk.value.decode() == name)):
                    found = True
                    print(f"== {nm.value.decode()} @ {lo.value:#x}")
                    for child in sp.iter_children():
                        if child.tag == "DW_TAG_formal_parameter":
                            _print_var(child, "param")
                        elif child.tag == "DW_TAG_variable":
                            _print_var(child, "local")
        if found:
            break
    if not found:
        print("(no DWARF subprogram DIE matched)")


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("syms")
    p.add_argument("pattern")
    p = sub.add_parser("near")
    p.add_argument("addr", type=lambda s: int(s, 16))
    p = sub.add_parser("disasm")
    p.add_argument("tgt")
    p.add_argument("--len", type=lambda s: int(s, 0))
    p = sub.add_parser("rng")
    p.add_argument("a1", type=lambda s: int(s, 0))
    p.add_argument("a2", type=lambda s: int(s, 0))
    p = sub.add_parser("callees")
    p.add_argument("tgt")
    p = sub.add_parser("callers")
    p.add_argument("tgt")
    p = sub.add_parser("bytes")
    p.add_argument("addr")
    p.add_argument("--len", type=lambda s: int(s, 0))
    p = sub.add_parser("dwarf")
    p.add_argument("tgt")
    a = ap.parse_args()
    if a.cmd == "syms":
        cmd_syms(a.pattern)
    elif a.cmd == "near":
        cmd_near(a.addr)
    elif a.cmd == "disasm":
        cmd_disasm(a.tgt, a.len)
    elif a.cmd == "rng":
        cmd_rng(a.a1, a.a2)
    elif a.cmd == "callees":
        cmd_callees(a.tgt)
    elif a.cmd == "callers":
        cmd_callers(a.tgt)
    elif a.cmd == "bytes":
        cmd_bytes(a.addr, a.len)
    elif a.cmd == "dwarf":
        cmd_dwarf(a.tgt)


if __name__ == "__main__":
    main()
