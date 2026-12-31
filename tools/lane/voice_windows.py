#!/usr/bin/env python3
"""voice_windows.py TIMELINE.csv[.gz] --hdr HDRFILE [--chimes] [--min-rate 55 --max-rate 65]

The PCM plays of an original capture (frame-gate CSV with `sys`, `t_us`, `bgmend` 0x6cdac0, `lastpcm` 0x6cdafc) against the port's voice-length model (src/sound/pcm_voice.h:
`ceil(samples * 60 / rate)` ticks, a chime = min(that, BellCountFunc's frame count)). One line per play: the window in logic ticks (rows with the end flag 0, + 1 like tools/lane/cond_pins.py), the
window in wall seconds (t_us of the first row of the window to the first row with the flag 1 again), the lane's tick rate over the window, the file's length (HDRFILE), the model's tick count, and
- for windows whose rate lies in [min-rate, max-rate] (a lane near the cabinet's 60 Hz) - the difference ticks - model; for every window the difference wall - file length in seconds.
Rows whose `sys` jumps by more than 1 (the limiter's catch-up steps: several update steps per drawn frame) are counted: such a window has a tick resolution of the step size.

HDRFILE: one line per voice file `Voice1048.asn <hex of its first 32 bytes>` (the ALSN header: rate at +8, decoded PCM bytes at +12, channels at +6, bits at +7), made on the RPi5 by
    ssh HOST 'cd Data; for f in Voice*.asn; do echo $f $(head -c 32 $f | xxd -p | tr -d "\\n"); done' > hdr.txt
"""
import csv, gzip, struct, sys, math


def open_any(p):
    return gzip.open(p, "rt", newline="") if p.endswith(".gz") else open(p, newline="")


def load_hdr(p):
    d = {}
    for ln in open(p):
        w = ln.split()
        if len(w) != 2 or not w[0].startswith("Voice"):
            continue
        h = bytes.fromhex(w[1])
        if len(h) < 16:
            continue
        rate = struct.unpack("<I", h[8:12])[0]
        size = struct.unpack("<I", h[12:16])[0]
        ch, bits = h[6], h[7]
        d[int(w[0][5:9])] = (rate, size, ch, bits)
    return d


def main():
    a = [x for x in sys.argv[1:] if not x.startswith("--")]
    opts = {}
    argv = sys.argv[1:]
    for i, x in enumerate(argv):
        if x in ("--hdr", "--min-rate", "--max-rate") and i + 1 < len(argv):
            opts[x] = argv[i + 1]
    hdr = load_hdr(opts["--hdr"]) if "--hdr" in opts else {}
    lo = float(opts.get("--min-rate", 55)); hi = float(opts.get("--max-rate", 65))
    rows = list(csv.DictReader(open_any(a[0])))
    n = len(rows)
    plays = []
    i = 0
    while i < n:
        if rows[i]["bgmend"] == "0" and (i == 0 or rows[i - 1]["bgmend"] != "0"):
            j = i
            while j < n and rows[j]["bgmend"] == "0":
                j += 1
            code = int(rows[i]["lastpcm"], 16)
            jumps = sum(1 for k in range(i + 1, min(j + 1, n)) if int(rows[k]["sys"]) - int(rows[k - 1]["sys"]) != 1)
            ticks = int(rows[min(j, n - 1)]["sys"]) - int(rows[i]["sys"]) + 1 if j < n else int(rows[j - 1]["sys"]) - int(rows[i]["sys"]) + 1
            wall = (int(rows[min(j, n - 1)]["t_us"]) - int(rows[i]["t_us"])) / 1e6
            plays.append((code, ticks, wall, jumps, rows[i]["sys"], j < n))
            i = j
        else:
            i += 1
    print("%d plays" % len(plays))
    print("%-6s %-6s %7s %8s %7s %8s %7s %7s %6s %s" % ("code", "dec", "ticks", "wall s", "rate", "file s", "model", "t-model", "jumps", "note"))
    dl = []
    dt = []
    for code, ticks, wall, jumps, sysn, closed in plays:
        rate = (ticks - 1) / wall if wall > 0 else 0
        h = hdr.get(code)
        if h:
            rt, size, ch, bits = h
            samples = size // (ch * (bits // 8))
            fl = samples / float(rt)
            model = (samples * 60 + rt - 1) // rt
            if lo <= rate <= hi:
                dt.append(ticks - model)
            dl.append(wall - fl)
            print("0x%-4x %-6d %7d %8.3f %7.1f %8.3f %7d %7d %6d %s" % (code, code, ticks, wall, rate, fl, model, ticks - model, jumps, "" if closed else "(open)"))
        else:
            print("0x%-4x %-6d %7d %8.3f %7.1f %8s %7s %7s %6d chime or no header" % (code, code, ticks, wall, rate, "-", "-", "-", jumps))
    if dl:
        print("voices with a header: %d; wall - file length: min %.3f max %.3f mean %.3f s" % (len(dl), min(dl), max(dl), sum(dl) / len(dl)))
    if dt:
        from collections import Counter
        print("windows at %.0f..%.0f ticks/s: %d; ticks - model: %s; mean %.2f" % (lo, hi, len(dt), dict(sorted(Counter(dt).items())), sum(dt) / len(dt)))


main()
