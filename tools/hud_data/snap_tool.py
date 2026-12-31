#!/usr/bin/env python3
"""snap_tool.py - read the snapshots written by tools/hud_data/run_orig_hud.sh (pickles) and decode HUD state.

Usage (never run from inside a directory that contains untrusted files; use `python3 -I`):
  python3 -I tools/hud_data/snap_tool.py DIR LABEL [what ...]
  what: score | speed | rec:ADDR | blocks | words:ADDR:N | hud
"""
import pickle, struct, sys, os


class Snap:
    def __init__(self, path):
        d = pickle.load(open(path, "rb"))
        self.d = d
        self.label = d["label"]
        self.t = d["t"]
        self.ranges = {k: v for k, v in d["ranges"].items() if isinstance(k, int)}
        self.special = {k: v for k, v in d["ranges"].items() if not isinstance(k, int)}
        self.blocks = d["blocks"]
        self.info = d["meta"].get("info", {})

    def raw(self, addr, n):
        for base, b in self.ranges.items():
            if base <= addr and addr + n <= base + len(b):
                return b[addr - base:addr - base + n]
        for base, b in self.blocks.items():
            if base <= addr and addr + n <= base + len(b):
                return b[addr - base:addr - base + n]
        return None

    def u32(self, a):
        b = self.raw(a, 4)
        return struct.unpack("<I", b)[0] if b else None

    def s32(self, a):
        b = self.raw(a, 4)
        return struct.unpack("<i", b)[0] if b else None

    def s16(self, a):
        b = self.raw(a, 2)
        return struct.unpack("<h", b)[0] if b else None

    def f32(self, a):
        b = self.raw(a, 4)
        return struct.unpack("<f", b)[0] if b else None


REC_FIELDS = [(0x04, "act", "i"), (0x08, "depth", "i"), (0x0c, "flags", "x"), (0x18, "x", "i"), (0x1c, "y", "i"),
              (0x20, "w", "i"), (0x24, "h", "i"), (0x28, "u", "i"), (0x2c, "v", "i"),
              (0x30, "c0", "x"), (0x38, "c1", "x"), (0x40, "c2", "x"), (0x48, "c3", "x"),
              (0x50, "head", "x"), (0x54, "cw", "i"), (0x58, "ch", "i"), (0x5c, "sx", "x"), (0x60, "sy", "x"), (0x64, "rot", "i")]


def rec_str(s, addr):
    if s.raw(addr, 0x78) is None:
        return "%#x: <not captured>" % addr
    parts = []
    for off, name, kind in REC_FIELDS:
        v = s.u32(addr + off) if kind == "x" else s.s32(addr + off)
        parts.append("%s=%s" % (name, ("%#x" % v) if kind == "x" else v))
    hd = s.u32(addr + 0x50)
    if hd and s.raw(hd, 8):
        parts.append("headWH=%dx%d" % (s.s16(hd + 2), s.s16(hd + 4)))
    return "%#x: %s" % (addr, " ".join(parts))


def main():
    d, label = sys.argv[1], sys.argv[2]
    what = sys.argv[3:] or ["score"]
    s = Snap(os.path.join(d, "snap_%s.pkl" % label))
    print("snapshot", s.label, "t=%.1f" % s.t, s.info)
    for w in what:
        if w == "score":
            base = 0x6d3300
            vals = [s.s32(base + 4 * i) for i in range(8)]
            print("ScoreStatus +0..+0x1c:", vals, "(life, score, chain, ...)")
            print("time cells 0x6d360c/0x6d3610 (now/sched?):", s.s32(0x6d360c), s.s32(0x6d3610),
                  " gs+0x314/0x318 (0x6d360c/0x6d3610 if gs=0x6d32f8):", s.s32(0x6d32f8 + 0x314), s.s32(0x6d32f8 + 0x318))
        elif w.startswith("words:"):
            _, a, n = w.split(":")
            a = int(a, 16); n = int(n)
            print("words at %#x:" % a, " ".join("%08x" % (s.u32(a + 4 * i) or 0) for i in range(n)))
        elif w.startswith("rec:"):
            print(rec_str(s, int(w[4:], 16)))
        elif w == "blocks":
            print(len(s.blocks), "blocks")
    return 0



def sprite_diff(a, b, only_fields=None):
    """List sprite-record blocks (act at +4 == 1 and 0x78 bytes captured) whose fields differ between snapshots a and b."""
    out = []
    for addr in sorted(set(a.blocks) & set(b.blocks)):
        ba, bb = a.blocks[addr], b.blocks[addr]
        if len(ba) < 0x78 or len(bb) < 0x78:
            continue
        if struct.unpack_from("<i", ba, 4)[0] != 1:
            continue
        diffs = []
        for off, name, kind in REC_FIELDS:
            va = struct.unpack_from("<I" if kind == "x" else "<i", ba, off)[0]
            vb = struct.unpack_from("<I" if kind == "x" else "<i", bb, off)[0]
            if va != vb and (only_fields is None or name in only_fields):
                diffs.append("%s %s->%s" % (name, ("%#x" % va) if kind == "x" else va, ("%#x" % vb) if kind == "x" else vb))
        if diffs:
            out.append("%#x: %s" % (addr, "; ".join(diffs)))
    return out


def diff_main():
    d, la, lb = sys.argv[2], sys.argv[3], sys.argv[4]
    a = Snap(os.path.join(d, "snap_%s.pkl" % la))
    b = Snap(os.path.join(d, "snap_%s.pkl" % lb))
    for line in sprite_diff(a, b, set(sys.argv[5].split(",")) if len(sys.argv) > 5 else None):
        print(line)


if len(sys.argv) > 1 and sys.argv[1] == "diff":
    diff_main()
    sys.exit(0)


if __name__ == "__main__":
    sys.exit(main())
