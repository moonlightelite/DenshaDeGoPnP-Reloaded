#!/usr/bin/env python3
"""clock_trace_cmp.py - the clock audit tables (2026-11-10).

  clock_trace_cmp.py impl CONSOLE.txt [--all]     the implementation's DGF_CLOCK_TRACE lines ([clk]) as the leg table
  clock_trace_cmp.py orig POLL.log [--all]        the original's poll.log (tools/lane/orig_clock_run.sh) as the same table
  clock_trace_cmp.py both ORIG_POLL IMPL_CONSOLE  the two leg tables one under the other

One row per leg start (mainMapMode 1 entered):
  stop    gameStatus+0x314 at the last Run frame before the stop (the clock the HUD last showed, frozen by StopTimeCtl)
  start   the clock at the first Start-mode frame (after InitTimeCtl(1), 0x213630: + the stop's adjust, the late branches)
  save    SaveStartNowTime (0x6d796c) written by mapstart_DoorClose
  rew     the clock right after mapstart_DoorClose (save - the served stop's dwell, +1 in gameMode 3)
  dwell   save - rew
  dep     the clock when startMapFunc reaches mode 4 (the departure; == save)
  HUD     the clock widget (diatime 0x6d4890) state / fade at the rewind frame ("4/0" = hidden: the jump is not on screen), the Arr value
  shown   what the HUD showed last at the stop (the last frame with widget state 2/3) and first after the rewind
--all prints every row of every leg window instead.
"""
import re
import sys

KV = re.compile(r"(\w+)=(\S+)")


def hms(t):
    t = int(t) % 86400
    return "%02d:%02d:%02d" % (t // 3600, t // 60 % 60, t % 60)


IMPL_RE = re.compile(r"\[clk\] f=(\d+) (?:sw=(\d+) )?clk=(\d+) tcnt=(\d+) tmode=(\d+) sched=(\d+) sSave=(\d+) sMode=(\d+) mmm=(-?\d+) srm=(-?\d+) "
                     r"stn=(-?\d+) itin=(-?\d+) gc=([0-9a-f]+) hud=(\d+)/(\d+)/(-?\d+)/(-?\d+)(?: dig=(\S+?)/(\S+?))?(?: ga=(\d+))?(?: cnt=(-?\d+))?(?: as=\d+ st24=\d+ st28=\d+(?: rd=\S+ ds=\S+)?)?(?: (JUMP-\w+))?\s*$")


def parse_impl(path):
    rows = []
    for line in open(path, errors="replace"):
        i = line.find("[clk] ")
        if i < 0:
            continue
        m = IMPL_RE.match(line[i:].rstrip("\r\n"))
        if not m:
            continue
        g = m.groups()
        r = {"t": int(g[0]), "sw": int(g[1]) if g[1] else -1, "clk": int(g[2]), "tcnt": int(g[3]), "tmode": int(g[4]), "sched": int(g[5]), "save": int(g[6]),
             "smode": int(g[7]), "mmm": int(g[8]), "srm": int(g[9]), "stn": int(g[10]), "itin": int(g[11]), "gc": int(g[12], 16), "dia": int(g[13]),
             "fade": int(g[14]), "arr": int(g[15]), "now": int(g[16]), "jump": g[21] is not None, "ga": int(g[19]) if g[19] else -1}
        if g[17]:
            r["dig"] = "dig=%s/%s" % (g[17], g[18])
        rows.append(r)
    return rows


def parse_orig(path):
    rows = []
    for line in open(path, errors="replace"):
        if line.startswith("#") or " secs=" not in line:
            continue
        t, rest = line.split(" ", 1)
        d = dict(KV.findall(rest))
        try:
            r = {"t": float(t), "clk": int(d["secs"]), "tcnt": int(d["tcnt"]), "tmode": int(d["tmode"]), "sched": int(d["sched"]), "save": int(d["sSave"]),
                 "smode": int(d["sMode"]), "mmm": int(d["mmm"]), "stn": int(d["stn"]), "dia": int(d["dia"]), "fade": int(d["fade"]), "arr": int(d["arr"]),
                 "now": int(d["secs"]), "jump": False, "gc": int(d["gc"], 16)}
        except (KeyError, ValueError):
            continue
        rows.append(r)
    prev = None
    for r in rows:
        if prev is not None and r["clk"] != prev["clk"] and r["clk"] != prev["clk"] + 1:
            r["jump"] = True
        prev = r
    return rows


def legs(rows):
    """Split at the first row of each Start-mode entry (mainMapMode 1 after a row with another mode)."""
    out = []
    prev_m = None
    for i, r in enumerate(rows):
        if r["mmm"] == 1 and prev_m != 1 and prev_m is not None:
            out.append(i)
        prev_m = r["mmm"]
    return out


def shown(rows, lo, hi):
    """The last row of rows[lo:hi] with the widget in state 2/3 and visible."""
    last = None
    for r in rows[lo:hi]:
        if r["dia"] in (2, 3) and r["fade"] > 0:
            last = r
    return last


def table(rows, label):
    starts = legs(rows)
    # a first-leg start has no row before it: treat the very first mmm==1 row as a start as well
    first = next((i for i, r in enumerate(rows) if r["mmm"] == 1), None)
    if first is not None and (not starts or first < starts[0]):
        starts.insert(0, first)
    print("== %s: %d legs" % (label, len(starts)))
    print("%3s %8s | %-17s %-17s %-17s %-17s %5s %-17s | %-9s %-11s | %-17s %-17s" % (
        "leg", "stn/mmm", "stop (shown)", "start", "save", "rew", "dwell", "dep", "HUD@rew", "Arr@rew", "HUD last@stop", "HUD first@rew"))
    for n, i in enumerate(starts):
        end = starts[n + 1] if n + 1 < len(starts) else len(rows)
        seg = rows[i:end]
        pre = rows[max(0, i - 400):i]
        stop = None
        for r in reversed(pre):
            if r["mmm"] in (2, 3):
                stop = r
                break
        start = rows[i]
        save_row = next((r for r in seg if r["save"] != start["save"] or (start["smode"] == 0 and r["save"] != 0 and r["smode"] in (3, 4))), None)
        rew_row = None
        for k, r in enumerate(seg):
            if k and r["jump"] and r["clk"] < seg[k - 1]["clk"]:
                rew_row = r
                break
        if rew_row is None:
            for k, r in enumerate(seg):
                if k and r["save"] != seg[k - 1]["save"]:
                    rew_row = r
                    break
        dep_row = next((r for r in seg if r["smode"] == 4), None)
        hs = shown(rows, max(0, i - 600), i)
        hr = shown(seg, 0, len(seg))
        hud_first = None
        if rew_row is not None:
            hud_first = next((r for r in seg[seg.index(rew_row):] if r["dia"] in (2, 3) and r["fade"] > 0), None)
        f = lambda r: ("%d %s" % (r["clk"], hms(r["clk"]))) if r else "-"
        dwell = (rew_row["save"] - rew_row["clk"]) if rew_row else None
        print("%3d %3d/%-4d | %-17s %-17s %-17s %-17s %5s %-17s | %-9s %-11s | %-17s %-17s" % (
            n, start["stn"], start["mmm"], f(stop), f(start), ("%d %s" % (rew_row["save"], hms(rew_row["save"]))) if rew_row else "-",
            f(rew_row), "%s" % dwell if dwell is not None else "-", f(dep_row),
            ("%d/%d" % (rew_row["dia"], rew_row["fade"])) if rew_row else "-", hms(rew_row["arr"]) if rew_row else "-",
            f(hs) if hs else "-", f(hud_first) if hud_first else "-"))
    return starts


def dump_all(rows, starts):
    for n, i in enumerate(starts):
        end = starts[n + 1] if n + 1 < len(starts) else len(rows)
        print("---- leg %d (rows %d..%d)" % (n, i, end))
        for r in rows[max(0, i - 3):end]:
            print("t=%s clk=%d(%s) tcnt=%d tmode=%d sched=%d save=%d sMode=%d mmm=%d stn=%d gc=%x dia=%d fade=%d arr=%s %s%s" % (
                r["t"], r["clk"], hms(r["clk"]), r["tcnt"], r["tmode"], r["sched"], r["save"], r["smode"], r["mmm"], r["stn"], r["gc"], r["dia"], r["fade"],
                hms(r["arr"]), r.get("dig", ""), " JUMP" if r["jump"] else ""))


def main():
    if len(sys.argv) < 3 or sys.argv[1] not in ("impl", "orig", "both"):
        print(__doc__)
        sys.exit(2)
    mode = sys.argv[1]
    if mode == "both":
        o = parse_orig(sys.argv[2])
        i = parse_impl(sys.argv[3])
        table(o, "ORIGINAL " + sys.argv[2])
        print()
        table(i, "IMPLEMENTATION " + sys.argv[3])
        return
    rows = parse_impl(sys.argv[2]) if mode == "impl" else parse_orig(sys.argv[2])
    starts = table(rows, mode.upper() + " " + sys.argv[2])
    if "--all" in sys.argv:
        dump_all(rows, starts)


if __name__ == "__main__":
    main()
