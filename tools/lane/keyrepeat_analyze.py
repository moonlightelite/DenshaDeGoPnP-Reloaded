#!/usr/bin/env python3
"""keyrepeat_analyze.py timeline TIMELINE.csv[.gz] POLL.log [GAME_KEYS.log[.gz]]
   keyrepeat_analyze.py poll POLL.log                       (the coarse, gap-prone poll: only a cross-check)

Analysis of `tools/lane/orig_submenu_capture.sh ... hold`: for every held key (the HOLD down / up lines of poll.log carry the _SysCount of both key
edges, the PHASE lines the X autorepeat / key injection mode) it prints the LOGIC-TICK positions (rows of the frame gate's timeline.csv, one per
update step; sys = _SysCount = the motherTask loop) of

  * the pad level (live record +0x2c bit of the key: lv2c, and the F record fcur) - the real start / end of the hold as the game saw it,
  * every non-zero mnkey (0x6d5580, the word setGameKey builds: ((F+0x34 | F+0x38) & 0xf000) | (F+0x34 & 0xfff)),
  * the pad pipeline's edge / repeat words (lv34, lv38, fedge, frep, cfedge, cfrep, the counters fc12..fc15),
  * every latch of the MMenu key buffer (keybuffercnt 0x6f2b68 jumping to 9: MMenu_Main saw a non-zero getMenuKey, which includes the shim's injection),
  * every change of the cursor (menuwk +0xa), the chip, the page counter reset (a chip move) and the menu / page ids,

all relative to the first tick the pad level was set, so the repeat delay and the period are read in ticks.  The summary line per hold gives the
number of mnkey pulses, their gaps and the number of cursor / chip moves.
"""
import csv
import gzip
import re
import sys

DIRBIT = {"Right": 0x2000, "Left": 0x8000, "Down": 0x4000, "Up": 0x1000}
DECW = ("L", "t_us", "ev", "sys", "uf", "tm", "kbc", "fc12", "fc13", "fc14", "fc15", "ls", "cnt", "cmax", "chip", "conf", "rinfo", "jig")


def opent(path):
    return gzip.open(path, "rt") if path.endswith(".gz") else open(path)


def load_timeline(path):
    rows = []
    with opent(path) as f:
        rd = csv.reader(f)
        head = next(rd)
        for r in rd:
            if len(r) != len(head):
                continue
            d = {}
            for k, v in zip(head, r):
                try:
                    d[k] = int(v) if k in DECW else int(v, 16)
                except ValueError:
                    d[k] = 0
            rows.append(d)
    return rows


def load_events(path):
    holds, phases = [], []
    cur = None
    for line in open(path, errors="replace"):
        m = re.match(r"\s*([\d.]+) HOLD (down|up) (\S+) sys=(-?\d+)", line)
        if m:
            if m.group(2) == "down":
                cur = (m.group(3), int(m.group(4)))
            elif cur and cur[0] == m.group(3):
                holds.append((cur[0], cur[1], int(m.group(4)), phases[-1][0] if phases else "?"))
                cur = None
            continue
        m = re.match(r"\s*([\d.]+) PHASE (\S+) xr=(\S+) km=(\S+) sys=(-?\d+)", line)
        if m:
            phases.append((m.group(2), m.group(3), m.group(4), int(m.group(5))))
    return holds, phases


def hx(v):
    return "0x%x" % v if isinstance(v, int) and v > 9 else str(v)


def analyze(rows, holds, tail=45, verbose=False):
    steps = [rows[i + 1]["sys"] - rows[i]["sys"] for i in range(len(rows) - 1)]
    hist = {}
    for s in steps:
        hist[s] = hist.get(s, 0) + 1
    print("rows %d; _SysCount step per row (step: rows): %s" % (len(rows), sorted(hist.items())[:6]))
    for (k, sd, su, ph) in holds:
        bit = DIRBIT.get(k, 0)
        idx = [i for i, r in enumerate(rows) if sd - 3 <= r["sys"] <= su + tail]
        if not idx or not bit:
            print("=== hold %s (phase %s, sys %d..%d): no timeline rows" % (k, ph, sd, su))
            continue
        i0, end = idx[0], idx[-1]
        lvl = [i for i in range(i0, end + 1) if rows[i]["lv2c"] & bit]
        if not lvl:
            print("=== hold %s (phase %s, sys %d..%d): the pad level never showed the key (lv2c)" % (k, ph, sd, su))
            continue
        t0 = lvl[0]
        # the whole HOLD window (key-down tick to key-up tick + tail), not the first unbroken level run: an X KeyRelease / KeyPress pair of the server's
        # autorepeat can clear the level for one tick
        rises = clears = 0
        pulses, native, injected, moves = [], [], [], []
        evs = []
        for i in range(max(i0, 1), end + 1):
            r, p = rows[i], rows[i - 1]
            t = i - t0
            ev = []
            for w in ("lv2c", "fcur", "pcur"):
                if (r[w] & bit) != (p[w] & bit):
                    ev.append("%s %s" % (w, "set" if r[w] & bit else "clear"))
            if (r["lv2c"] & bit) and not (p["lv2c"] & bit):
                rises += 1
            if not (r["lv2c"] & bit) and (p["lv2c"] & bit):
                clears += 1
            for w in ("lv28", "lv34", "lv38", "fedge", "frep", "cfedge", "cfrep", "pedge", "mnkey1"):
                if r[w] != p[w] and r[w]:
                    ev.append("%s=%s" % (w, hx(r[w])))
            if r["mnkey"] != p["mnkey"]:
                ev.append("mnkey %s->%s" % (hx(p["mnkey"]), hx(r["mnkey"])))
            if r["mnkey"] & bit:
                pulses.append(t)
            if r["kbc"] == 9:      # MMenu_Main saw a non-zero getMenuKey in this tick (keybuffercnt re-armed)
                if r["mnkey"] & bit:
                    native.append(t)
                else:
                    injected.append(t)
                    ev.append("MMenu key without a pad pulse (the shim's injection)")
            cur, pcur = (r["m1c"] >> 16) & 0xffff, (p["m1c"] >> 16) & 0xffff
            if cur != pcur:
                ev.append("cursor %d->%d" % (pcur, cur))
                moves.append(t)
            if r["chip"] != p["chip"]:
                ev.append("chip %d->%d" % (p["chip"], r["chip"]))
                moves.append(t)
            if r["ls"] == 3 and p["ls"] == 3 and r["cnt"] == 0 and p["cnt"] != 0:
                ev.append("loot cnt reset")
            for w in ("mgid", "ls", "tm"):
                if r[w] != p[w]:
                    ev.append("%s %s->%s" % (w, hx(p[w]), hx(r[w])))
            if ev:
                evs.append("  tick %+5d  sys %d  %s" % (t, r["sys"], "; ".join(ev)))
        lv_ticks = sum(1 for i in range(i0, end + 1) if rows[i]["lv2c"] & bit)
        print("=== hold %s (phase %s): sys %d..%d, pad level %d ticks (%d rise(s), %d clear(s)), window to tick +%d" % (
            k, ph, sd, su, lv_ticks, rises, clears, end - t0))
        for e in (evs if verbose else evs[:14]):
            print(e)
        if not verbose and len(evs) > 14:
            print("  ... %d more events" % (len(evs) - 14))
        gaps = [b - a for a, b in zip(pulses, pulses[1:])]
        print("  SUMMARY %s (phase %s): pad pulses of mnkey %d at ticks %s%s | MMenu_Main key arrivals: from the pad %d, injected (no pad pulse) %d at %s | cursor/chip moves %d at %s" % (
            k, ph, len(pulses), pulses[:12], (" gaps %s" % gaps[:12]) if gaps else "", len(native), len(injected), injected[:12], len(moves), moves[:12]))


def game_log_counts(path):
    """X key events the egl shim forwarded (autorepeat shows up as extra KeyRelease / KeyPress pairs) and the getMenuKey injections of the input shim
    (DGF_INPUT_DEBUG), totals over the whole run (the log carries no time stamps)"""
    ev, inj = {}, {}
    with opent(path) as f:
        for line in f:
            m = re.search(r"key event: type=(\d+) keysym=0x([0-9a-f]+)", line)
            if m:
                ev[(m.group(1), m.group(2))] = ev.get((m.group(1), m.group(2)), 0) + 1
            m = re.search(r"getMenuKey\((\d)\) inject=0x([0-9a-f]+) hold=(\d+)", line)
            if m:
                inj[m.group(2)] = inj.get(m.group(2), 0) + 1
    print("X key events (type 2 = KeyPress, 3 = KeyRelease; keysym): %s" % sorted(ev.items()))
    print("shim injections into getMenuKey (value: count): %s" % sorted(inj.items()))


def parse_poll(path):
    rows, holds = [], []
    cur_down = None
    for line in open(path):
        parts = line.split()
        if len(parts) < 3:
            continue
        try:
            t = float(parts[0])
        except ValueError:
            continue
        if parts[1] == "POLL":
            d = {}
            for kv in parts[2:]:
                if "=" in kv:
                    k, v = kv.split("=", 1)
                    try:
                        d[k] = int(v)
                    except ValueError:
                        d[k] = v
            rows.append((t, d.get("sys"), d))
        elif parts[1] == "HOLD":
            m = re.match(r"HOLD (down|up) (\S+) sys=(-?\d+)", line.split(None, 1)[1])
            if m:
                if m.group(1) == "down":
                    cur_down = (t, m.group(2), int(m.group(3)))
                elif cur_down:
                    holds.append((cur_down[0], cur_down[1], cur_down[2], t, int(m.group(3))))
                    cur_down = None
    return rows, holds


def poll_main(args):
    rows, holds = parse_poll(args[0])
    print("%d poll rows, %d holds (the poll can miss ticks: use the timeline)" % (len(rows), len(holds)))
    for (td, k, sd, tu, su) in holds:
        print("=== hold %s: sys %d..%d" % (k, sd, su))
        last = {}
        for (t, s, d) in rows:
            if t < td - 0.02:
                last = d
                continue
            if t > tu + 3.0:
                break
            ev = ["%s %s->%s" % (w, hx(last.get(w, 0)), hx(d.get(w, 0))) for w in ("mnkey", "kinfo") if w in d and d.get(w) != last.get(w)]
            if ev:
                print("  tick %+4d  %s" % ((s or 0) - sd, "; ".join(ev)))
            last = d


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        sys.exit(2)
    if sys.argv[1] == "poll":
        poll_main(sys.argv[2:])
        return
    rows = load_timeline(sys.argv[2])
    holds, phases = load_events(sys.argv[3])
    print("phases:", phases)
    analyze(rows, holds, verbose="--verbose" in sys.argv)
    if len(sys.argv) > 4 and not sys.argv[4].startswith("--"):
        game_log_counts(sys.argv[4])


if __name__ == "__main__":
    main()
