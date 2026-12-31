#!/usr/bin/env python3
"""pair_cmp.py A.txt B.txt [--all]: two nat_pair.py outputs side by side, one line per (segment, word): how many ticks each is beyond its tolerance (and where it first leaves it).
Words that track to the end in both are left out unless --all. Used to read a before / after of an engine change over a whole hold (tools/lane/nat_pair.py)."""
import re
import sys


def parse(path):
    out = {}
    seg = -1
    for ln in open(path, errors="replace"):
        m = re.match(r"segment (\d+):", ln)
        if m:
            seg = int(m.group(1))
            continue
        m = re.match(r"\s+(\S+)\s+max \|d\| (\S+)\s+mean (\S+)\s+(.*)$", ln)
        if not m or seg < 0:
            continue
        key, mx, mean, rest = m.groups()
        if rest.startswith("tracks"):
            out[(seg, key)] = (0, None)
        else:
            f = re.search(r"at tick (\d+).*?, (\d+) ticks beyond", rest)
            out[(seg, key)] = (int(f.group(2)), int(f.group(1))) if f else (-1, None)
    return out


def main():
    a = parse(sys.argv[1])
    b = parse(sys.argv[2])
    show_all = "--all" in sys.argv
    keys = sorted(set(a) | set(b))
    for k in keys:
        ra, rb = a.get(k), b.get(k)
        if not show_all and ra == rb and (ra is None or ra[0] == 0):
            continue
        fa = "-" if ra is None else ("tracks" if ra[0] == 0 else "%d ticks from %s" % (ra[0], ra[1]))
        fb = "-" if rb is None else ("tracks" if rb[0] == 0 else "%d ticks from %s" % (rb[0], rb[1]))
        mark = ""
        if ra is not None and rb is not None:
            mark = "  better" if rb[0] < ra[0] else ("  WORSE" if rb[0] > ra[0] else "")
        print("seg %d %-10s %-28s -> %-28s%s" % (k[0], k[1], fa, fb, mark))


if __name__ == "__main__":
    main()
