#!/usr/bin/env python3
"""cond_pair.py - the conductor / lecture machine of the ORIGINAL (tools/lane/orig_cond_capture.sh: timeline.csv of the frame gate, words of cond_words.h + shimaudit_words.h) against the PORT
(DGF_COND_TRACE=1: one `[cond]` line per sim frame of the console log).

    cond_pair.py --orig TIMELINE.csv[.gz] --impl CONSOLE.log [--anchor lectman=0x70] [--rate R]

Both runs are reduced to the TRANSITIONS of the words that matter (gameMode, the departure's StationStart mode, the lecture state / id / PCM state / PCM frame counter, the PCM end flag and last
code, the ConductDoorFunc / CheckDoorClose statics, DoorChk, the main map mode, GameCondition): one line per change, with the tick counted from the anchor row (the first row with
lectman == 0x70 = the first record of the door-close chain). The two lists are printed side by side and every row where the words or the tick offsets differ is flagged. --rate R rescales
the ORIGINAL's offsets by R (the lane's ticks per second / 60) for a run that did not run at the cabinet's 60 Hz; the unscaled tick numbers are always printed too.
"""
import argparse, csv, gzip, re, sys

KV = re.compile(r"(\w+)=(\S+)")
# (name used in the output, original column, port key)
WORDS = [("mmm", "mmm", "mmm"), ("gm", "gmode", "gm"), ("sMode", "sMode", "sMode"), ("lst", "lectst", "lst"), ("lman", "lectb4", "lman"), ("lpcmst", "lectpcm", "lpcmst"),
         ("bgmend", "bgmend", "bgmend"), ("last", "lastpcm", "last"), ("pflag", "pcmflag", "pflag"), ("cdoorm", "cdmode", None), ("cdclosem", "cdcmode", None), ("doorchk", "doorchk", "doorchk"),
         ("gc", "gc", "gc"), ("gcbk", "gcbk", "gcbk")]


def num(x, hexdigits=False):
    """the gate writes its 'x' words in hex without a prefix (gc 106, lastpcm ffff, lectb4 70), its 'i' words in decimal; the port prints 0x-prefixed ids and gc without prefix in hex"""
    try:
        if hexdigits:
            return int(x, 16)
        return int(x, 0)
    except ValueError:
        try:
            return int(float(x))
        except ValueError:
            return None


HEXCOLS = {"gc", "gcbk", "lastpcm", "lectb4"}


def load_orig(path):
    f = gzip.open(path, "rt", newline="") if path.endswith(".gz") else open(path, newline="")
    rows = []
    for r in csv.DictReader(f):
        d = {}
        for name, col, _ in WORDS:
            v = r.get(col)
            d[name] = num(v, col in HEXCOLS) if v is not None else None
        # the original's hex words are written in decimal by the gate for 'i' words and in hex for 'x' words: normalise
        d["_L"] = r.get("L")
        d["_sys"] = num(r.get("sys", "")) if r.get("sys") else None
        rows.append(d)
    return rows


def load_port(path):
    rows = []
    for ln in open(path, errors="replace"):
        if not ln.startswith("[cond] "):
            continue
        k = dict(KV.findall(ln))
        try:
            d = {}
            for name, _, key in WORDS:
                if key is None:
                    continue
                d[name] = num(k[key], name in ("gc", "gcbk"))
            c = k["cdc"].split(",")
            o = k["cdoor"].split(",")
            d["cdclosem"] = int(c[0])
            d["cdoorm"] = int(o[0])
            d["_f"] = int(k["f"])
        except (KeyError, ValueError, IndexError):
            continue
        rows.append(d)
    return rows


def transitions(rows, anchor_word, anchor_val):
    """the tick of a row is the original's `sys` / the port's frame counter `f` (a console line another thread's output cut in half is dropped by the loader and must not shift the offsets)"""
    def tick(r):
        return r["_sys"] if r.get("_sys") is not None else r["_f"]
    a = next((i for i, r in enumerate(rows) if r.get(anchor_word) == anchor_val), None)
    if a is None:
        return None, []
    t0 = tick(rows[a])
    prev = None
    out = []
    for i in range(a, len(rows)):
        key = tuple(rows[i].get(n) for n, _, _ in WORDS)
        if key != prev:
            out.append((tick(rows[i]) - t0, {n: rows[i].get(n) for n, _, _ in WORDS}))
            prev = key
    return a, out


def fmt(d, prev):
    return " ".join("%s=%s" % (n, ("0x%x" % d[n]) if n in ("lman", "last", "gc", "gcbk") and d[n] is not None else d[n]) for n, _, _ in WORDS if prev is None or d[n] != prev.get(n))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--orig", required=True)
    ap.add_argument("--impl", required=True)
    ap.add_argument("--anchor", default="lman=0x70")
    ap.add_argument("--rate", type=float, default=1.0)
    ap.add_argument("--max", type=int, default=400)
    a = ap.parse_args()
    aw, av = a.anchor.split("=")
    av = int(av, 0)
    o = load_orig(a.orig)
    p = load_port(a.impl)
    ao, to = transitions(o, aw, av)
    ap_, tp = transitions(p, aw, av)
    print("original rows %d (anchor row %s), port rows %d (anchor row %s)" % (len(o), ao, len(p), ap_))
    if ao is None or ap_ is None:
        sys.exit(1)
    # pair the transitions by their sequence of word changes: walk both lists, match the next original transition with the same changed words
    i = j = 0
    po = pp = None
    n = 0
    while (i < len(to) or j < len(tp)) and n < a.max:
        n += 1
        if i < len(to) and j < len(tp):
            co = {k: v for k, v in to[i][1].items() if po is None or po.get(k) != v}
            cp = {k: v for k, v in tp[j][1].items() if pp is None or pp.get(k) != v}
            # words only the port has (cdoorm / cdclosem are None in no row of the port): compare on the common keys that are not None on both sides
            keys = [k for k in co if k in cp or to[i][1].get(k) is not None]
            same = all(co.get(k) == cp.get(k) for k in co if cp.get(k) is not None or k in cp) and all(co.get(k) == cp.get(k) for k in cp if k in co)
            if same:
                dt = to[i][0] * a.rate - tp[j][0]
                print("%8d %8d  d=%+7.1f  %s" % (to[i][0], tp[j][0], dt, fmt(to[i][1], po)))
                po, pp = to[i][1], tp[j][1]
                i += 1
                j += 1
                continue
            print("%8d %8s  ORIG ONLY  %s" % (to[i][0], "-", fmt(to[i][1], po)))
            po = to[i][1]
            i += 1
            print("%8s %8d  PORT ONLY  %s" % ("-", tp[j][0], fmt(tp[j][1], pp)))
            pp = tp[j][1]
            j += 1
        elif i < len(to):
            print("%8d %8s  ORIG ONLY  %s" % (to[i][0], "-", fmt(to[i][1], po))); po = to[i][1]; i += 1
        else:
            print("%8s %8d  PORT ONLY  %s" % ("-", tp[j][0], fmt(tp[j][1], pp))); pp = tp[j][1]; j += 1


main()
