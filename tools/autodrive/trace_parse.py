#!/usr/bin/env python3
"""Parse /tmp/dgf_fullrun.jsonl telemetry records into a compact timeline."""
import re
import sys

PAT = re.compile(
    r"^\s*(?P<t>[\d.]+) gm=(?P<gm>\d+) sta=(?P<sta>\d+) "
    r"d=\s*(?P<d>[\d.]+) v=\s*(?P<v>[\d.]+) b=(?P<b>\d+) n=(?P<n>\d+) "
    r"life=(?P<life>\d+) lim=\s*(?P<lim>[\d.]+) cur=(?P<cur>\d+) "
    r"sched=(?P<sched>\d+) ats=\S+ alt=\s*(?P<alt>[\d.]+) "
    r"nx=\s*(?P<nxk>[\d.]+)@(?P<nxd>\d+) pen=\((?P<pen>[^)]*)\) mode=(?P<mode>\S+)"
)


def load(path):
    rows = []
    for line in open(path):
        m = PAT.match(line)
        if m:
            rows.append({k: m.group(k) for k in m.groupdict()})
    return rows


def main():
    path = sys.argv[1] if len(sys.argv) > 1 else "/tmp/dgf_fullrun.jsonl"
    rows = load(path)
    print(f"rows: {len(rows)}")
    # per-station event table + late-time max + penalty totals
    prev_sta = None
    for r in rows:
        if r["sta"] != prev_sta:
            pen = r["pen"]
            print(f"t={r['t']:>7} sta={r['sta']:>3} life={r['life']:>4} "
                  f"cur={r['cur']} sched={r['sched']} late={int(r['cur'])-int(r['sched']):>5} "
                  f"nx={r['nxk']}@{r['nxd']:>5} mode={r['mode']:>16} pen=({pen})")
            prev_sta = r["sta"]
    # penalty tally — TWO scales, both reported (2026-08-10: the old tally
    # summed the RUNNING register values across all frames, multiplying the
    # drain-seconds many-fold and misreading every A/B comparison):
    #   final  = the LAST row's register values (the true cumulative)
    #   events = the number of distinct negative deltas (episodic strikes)
    from collections import Counter
    cats = ["StopLine", "LateTime", "OverSpeed", "LongStop", "Rsv4", "OpenDoor",
            "Rough", "GSensor", "MaxBrake", "Horn", "ReAccess", "AtcOS", "AtsAck",
            "Announce", "WrongDoor"]
    if rows:
        last = [int(x) for x in rows[-1]["pen"].split(",")]
        final = Counter()
        for i, v in enumerate(last):
            if v:
                final[cats[i]] = v
        events = Counter()
        for i in range(1, len(rows)):
            a = [int(x) for x in rows[i - 1]["pen"].split(",")]
            b = [int(x) for x in rows[i]["pen"].split(",")]
            for k in range(min(len(a), len(b))):
                if b[k] < a[k]:
                    events[cats[k]] += 1
        print("penalties (final):", dict(final))
        print("episodic events:  ", dict(events))
    else:
        print("penalties: {}")


if __name__ == "__main__":
    main()
