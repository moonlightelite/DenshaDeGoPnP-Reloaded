#!/usr/bin/env python3
"""taikou_tlist_pos.py DATA_DIR PORT_LOG [PORT_LOG ...]

The positional check behind the TList port (src/gamelogic/taikou_run.h, makeTaikouList 0x1bedd0 / setTaikouTrig 0x1bec54): the original gives list entry i the EVENT_TAG array of
object i of cddata/taikou/TListNN_k.dat. PORT_LOG is a run of the port with DGF_TAIKOU_TLIST=0 (the entries' events computed by setTrainEventTbl) and DGF_TAIKOU_LOG=<file>
(src/gamelogic/taikou_log.h): its `build` line names the file and carries every entry's computed stop. The tool prints, per log, the entry count, the object count and the entries
whose computed first stop (type 0x15, pos >= 0: searchTaikouStop 0x1c0fb4) differs from the first stop of the object at the same index. 0 mismatches = the file is aligned with the
list (the computed model and the original agree: all Yamanote diagrams, Osaka 31); Tokaido 44 (58 entries, 61 objects) mismatches from entry 0.
"""
import json
import os
import re
import struct
import sys


def allz_decompress(data):
    assert data[:4] == b"ALLZ"
    version = data[4]
    b_len, b_dist, b_lit = data[5], data[6], data[7]
    usize = struct.unpack_from("<I", data, 8)[0]
    st = {"pos": 0xD if version == 0 else 0xC, "buf": (data[0xC] >> 1) if version == 0 else 0, "cnt": 7 if version == 0 else 0}

    def varint(base):
        width = base
        while True:
            if st["cnt"] == 0:
                st["buf"] |= data[st["pos"]]; st["pos"] += 1; st["cnt"] = 7
            else:
                st["cnt"] -= 1
            bit = st["buf"] & 1
            st["buf"] >>= 1
            if bit == 0:
                break
            width += 1
        while st["cnt"] < width:
            st["buf"] |= data[st["pos"]] << st["cnt"]; st["pos"] += 1; st["cnt"] += 8
        v = st["buf"] & ((1 << width) - 1)
        st["buf"] >>= width
        st["cnt"] -= width
        if width > base:
            v += ((1 << (width - base)) - 1) << base
        return v

    def bit():
        if st["cnt"] == 0:
            st["buf"] |= data[st["pos"]]; st["pos"] += 1; st["cnt"] = 7
        else:
            st["cnt"] -= 1
        b = st["buf"] & 1
        st["buf"] >>= 1
        return b

    out = bytearray()
    n = varint(b_lit) + 1
    out += data[st["pos"]:st["pos"] + n][:usize]
    st["pos"] += n
    while len(out) < usize:
        dist = varint(b_dist) + 1
        length = varint(b_len) + 3
        for _ in range(length):
            if len(out) >= usize:
                break
            out.append(out[len(out) - dist])
        if len(out) >= usize:
            break
        if not bit():
            n = varint(b_lit) + 1
            out += data[st["pos"]:st["pos"] + n][:usize - len(out)]
            st["pos"] += n
    return bytes(out)


def tlist_first_stops(path):
    raw = open(path, "rb").read()
    d = allz_decompress(raw) if raw[:4] == b"ALLZ" else raw
    assert d[:4] == b"DAT\0"
    n = struct.unpack_from("<I", d, 4)[0]
    stops = []
    for i in range(n):
        off, sz = struct.unpack_from("<II", d, 8 + 8 * i)
        first = None
        for r in range(sz // 36):
            marker, typ = struct.unpack_from("<hxxh", d, off + r * 36 + 2) if False else (struct.unpack_from("<h", d, off + r * 36 + 2)[0], struct.unpack_from("<h", d, off + r * 36 + 8)[0])
            if marker == -1:
                break
            pos = struct.unpack_from("<f", d, off + r * 36 + 0x18)[0]
            if typ == 0x15 and pos >= 0 and first is None:
                first = round(pos, 2)
        stops.append(first)
    return stops


def main():
    data = sys.argv[1]
    for log in sys.argv[2:]:
        build = None
        for line in open(log, errors="replace"):
            i = line.find('{"sf":')
            if i >= 0 and '"build"' in line:
                build = json.loads(re.sub(r"0x([0-9a-fA-F]+)", lambda m: str(int(m.group(1), 16)), line[i:].strip()))
                break
        if build is None or not build.get("file"):
            print("%s: no build line / no TList file" % log)
            continue
        path = os.path.join(data, build["file"])
        if not os.path.exists(path):
            path = os.path.join(data, build["file"].lower())
        stops = tlist_first_stops(path)
        ents = build["entries"]
        mism = []
        for i, e in enumerate(ents):
            comp = e[12] if e[11] else None
            file_ = stops[i] if i < len(stops) else None
            if not ((comp is None and file_ is None) or (comp is not None and file_ is not None and abs(comp - file_) < 0.06)):
                mism.append(i)
        print("%s: table %s file %s: %d entries, %d objects, %d positional mismatches %s" % (os.path.basename(log), build["table"], os.path.basename(path), len(ents), len(stops), len(mism), mism[:10]))


if __name__ == "__main__":
    main()
