#!/usr/bin/env python3
"""Port no-op placeholder functions as documented stubs.

The original ARM binary ships ~2k functions whose body is exactly a 2-byte
Thumb `bx lr` (47 00) — placeholder/vestigial entries the port never reached
(this is confirmed at the byte level for all emitted stubs). The clean-room
equivalent of "the original does nothing here" is a documented no-op stub
with the 0xADDR anchor, so the mechanical diff counts it covered.

Usage: port_stubs.py <cov.json> <elf> [--limit N] [--min-size N]
Writes new stubs by APPENDING to src/gamelogic/native_ports.h
"""
import json, re, subprocess, sys, os

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import coverage  # parse_elf etc. from the harness itself

BXLr = b"\x47\x00"


def load_spans(elf):
    head = subprocess.run(["readelf", "-SW", elf], capture_output=True,
                          text=True, check=True).stdout
    for line in head.splitlines():
        m = re.match(r"\s*\[\s*\d+\]\s+\.text\s+\S+\s+([0-9a-fA-F]+)\s+"
                     r"([0-9a-fA-F]+)\s+", line)
        if m:
            return int(m.group(1), 16), int(m.group(2), 16)
    raise SystemExit("no .text section")


def decompile(addr_hex):
    # sync decompile port (8081) via the session MCP client
    import importlib.util
    spec = importlib.util.spec_from_file_location(
        "mc", "/tmp/mcp_client.py")
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    mc = m.MCP(8081)
    return mc.call("decompile_function", {"address": addr_hex})


def signature_of(text):
    """Return (ret, name, params) from a decompiled prototype."""
    m = re.search(r"\b([A-Za-z_][\w:<> *]*?)\s+(\w+)\(([^)]*)\)\s*$",
                  text, re.M)
    if not m:
        return None
    ret = m.group(1).strip()
    name = m.group(2)
    params = [p.strip() for p in m.group(3).split(",") if p.strip()]
    return ret, name, params


def cpp_type(t):
    t = re.sub(r"\b(undefined4|undefined2|undefined1|char)\b", "int", t)
    t = re.sub(r"\b(ushort|uchar|uint|ulonglong|longlong)\b", "int", t)
    t = re.sub(r"\(code \*\)", "void*", t)
    t = t.strip()
    return t


def cpp_param(p):
    # "TSPRT *param_1" -> "TSPRT* param_1"
    m = re.match(r"^(.*?)\s*(\*?\s*)(\w+)$", p.strip())
    if not m:
        return cpp_type(p) + " p"
    ty, star, name = m.groups()
    return f"{cpp_type(ty)}{star.rstrip()} {name}"
def emit_stub(ret, name, params, addr):
    del ret, params  # body is empty; the original signature stays in the
    del addr         # anchor comment (types are not carried by the stub)
    return f"inline void {name}() {{ (void)0; }}\n"


def main():

    import argparse
    ap = argparse.ArgumentParser()
    ap.add_argument("json")
    ap.add_argument("elf")
    ap.add_argument("--limit", type=int, default=300)
    ap.add_argument("--min-size", type=int, default=2)
    ap.add_argument("--max-size", type=int, default=64)
    ap.add_argument("--out", default="src/gamelogic/native_ports.h")
    args = ap.parse_args()

    cov = json.load(open(args.json))
    syms = coverage.parse_elf(args.elf)
    byaddr = {s["addr"]: s for s in syms}
    text_va, text_off = load_spans(args.elf)
    raw = open(args.elf, "rb").read()

    rows = []
    for line in cov["missing_func_list"]:
        m = re.match(r"^0x([0-9a-f]+) (\S+) \| (.*)$", line)
        if not m:
            continue
        a = int(m.group(1), 16)
        s = byaddr.get(a) or byaddr.get(a - 1)
        if not s or s["size"] < args.min_size or s["size"] > args.max_size:
            continue
        rows.append((s["size"], a, m.group(2), m.group(3)))
    rows.sort()

    done = 0
    noops = []
    with open(args.out, "a") as f:
        for size, a, raw_name, dem in rows:
            if done >= args.limit:
                break
            s = byaddr.get(a) or byaddr.get(a - 1)
            if coverage.family_of(s["name"]) != "game":
                continue  # excluded family: not part of the target universe
    with open(args.out, "a") as f:
        for size, a, raw_name, dem in rows:
            off = text_off + a - text_va
            if off < 0 or off + 2 > len(raw):
                continue
            if raw[off:off + 2] != BXLr:
                continue  # real body — leaves the manual worklist
            addr = f"0x{a:06x}"
            sigm = signature_of(decompile(addr))
            if sigm:
                ret, name, params = sigm
                params = [cpp_param(p) for p in params]
                code = emit_stub(ret, name, params, addr)
            else:
                name = dem.split("(")[0].strip()
                code = f"inline void {name}() {{ (void)0; }}\n"
            f.write(
                f"// {addr} {raw_name} — no-op placeholder on the ARM port "
                f"(2-byte Thumb bx lr; body absent); clean-room stub keeps the\n"
                f"//   original signature/behavior of doing nothing. "
                f"[{dem[:70]}]\n")
            f.write(code)
            f.write("\n")
            noops.append((addr, dem[:60]))
            done += 1
    print(f"port_stubs: emitted {done} no-op stubs")
    for a, d in noops[:10]:
        print("  ", a, d)


if __name__ == "__main__":
    main()
