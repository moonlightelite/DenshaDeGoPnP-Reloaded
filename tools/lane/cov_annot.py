#!/usr/bin/env python3
"""cov_annot.py - feature annotation of census positions from the event lists of cov_features.py.

    cov_annot.py EVENTS.txt LINE "name:metre:kind,name:metre:kind,..."  > annot.json     (or --json-in FILE to merge into an existing annotation)

For every position (a cumulative marker metre) the tags: `roof-inside` (between a 0xb6 entry and its 0xb7 exit: a canopy / station roof, lights stay off), `roof-ahead(N m)` (an entry within 120 m ahead),
`tunnel-inside` / `tunnel-ahead(N m)` (a 0xb5 entry: the dark, lit-train tunnel), `crossing-ahead(N m)` (0x83 / 0x84 within 150 m ahead, or just passed within 30 m), `station(N m)` (a 0x15 station
marker within 80 m behind .. 150 m ahead), `standstill` for a leg start / stop ring. The tags are a function of the event list only (not of what the frame shows): the frame's own content
comes from the oki families of the census row (cov_table.py).
"""
import json
import re
import sys

sys.path.insert(0, __file__.rsplit("/", 1)[0])
import cov_features as F  # noqa: E402


def tunnels_b5(ev):
    """0xb5 entries paired with the next 0xb7 exit."""
    out, open_ = [], None
    for p, t, _ in ev:
        if t == 0xb5 and open_ is None:
            open_ = p
        elif t == 0xb7 and open_ is not None:
            out.append((open_, p))
            open_ = None
    return out


def tags_at(ev, cat, b5, m, kind):
    t = []
    for a, b in cat["roofs"]:
        if a <= m <= b:
            t.append("roof-inside(%.0f-%.0f)" % (a, b))
        elif 0 < a - m <= 120:
            t.append("roof-ahead(%.0f m)" % (a - m))
    for a, b in b5:
        if a <= m <= b:
            t.append("tunnel-inside(%.0f-%.0f)" % (a, b))
        elif 0 < a - m <= 120:
            t.append("tunnel-ahead(%.0f m)" % (a - m))
    for p, ty in cat["crossings"]:
        if -30 <= p - m <= 150:
            t.append("crossing-%s(%.0f m)" % ("ahead" if p >= m else "passed", abs(p - m)))
    for s in cat["stations"]:
        if -80 <= s - m <= 150:
            t.append("station(%.0f m)" % (s - m))
    if kind in ("legstart", "stop"):
        t.append("standstill")
    return t


def main():
    ev = F.load(sys.argv[1])
    cat = F.catalogue(sys.argv[1])
    b5 = tunnels_b5(ev)
    line = sys.argv[2]
    out = {}
    for item in sys.argv[3].split(","):
        if not item:
            continue
        name, metre, kind = item.split(":")
        out[name] = {"line": line, "metre": float(metre), "kind": kind, "feat": tags_at(ev, cat, b5, float(metre), kind)}
    json.dump(out, sys.stdout, indent=1)
    print()


if __name__ == "__main__":
    main()
