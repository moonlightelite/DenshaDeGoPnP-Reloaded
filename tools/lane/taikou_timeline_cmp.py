#!/usr/bin/env python3
"""taikou_timeline_cmp.py ORIG_TIMELINE.jsonl PORT_LOG [--limit N]
taikou_timeline_cmp.py --caps ORIG_CAPTURES.jsonl PORT_LOG        (the original's captures with their `_riltrain` dump against the port's trains at the same player position)

Compares the other-train (taikou) lifecycle of the ORIGINAL with the port's, train by train.

ORIG_TIMELINE.jsonl : timeline.jsonl of tools/lane/orig_route_multi_otr.sh (TLINE=1; $HOME/inplay_runs/TAG/timeline.jsonl): one line per change of the
                      frame counters / player / _riltrain slots / _trainsys words, plus a `list` line whenever the _TaikouList (entry trigPtr1 / trigPtr2 / unk0c /
                      state / phase) changed.
PORT_CONSOLE.log    : a run of the port with DGF_TAIKOU_LOG=/dev/stderr (src/gamelogic/taikou_log.h), lines {"sf":...}; any other console text is skipped.

Per train (slot 1 / 2 going from unused to used) one SPAWN event is extracted on both sides: the slot, the player's route position and run distance at that moment, the
train's own route position (= its trigger), the speed word, the car count; then READY (runState 3), the first moves and the DESPAWN (slot free again). The trains are matched
by their spawn route (the trigger route / dist the entry was built on: the same map data gives the same value), and the table lists the matched pairs with the differences, then
the trains only one side has. Frame counters differ between the two sides by construction (the original's fast sampler sees every ~1 ms, the port logs per sim frame), so times are
not compared; the comparison keys are: which trains exist, where the player was when they spawned / despawned, and the train's age (cum / speed per frame).
"""
import json
import struct
import sys


def load_orig(path):
    samples, lists = [], []
    for line in open(path):
        try:
            r = json.loads(line)
        except ValueError:
            continue
        if "slots" in r and "gc" in r:
            samples.append(r)
        elif "list" in r:
            lists.append(r)
    return samples, lists


def load_port(path):
    out, builds = [], []
    for line in open(path, errors="replace"):
        i = line.find('{"sf":')
        if i < 0:
            continue
        try:
            r = json.loads(line[i:].strip())
        except ValueError:
            continue
        if "build" in r:
            builds.append(r)
        elif "slots" in r:
            out.append(r)
    return out, builds


def stn_of(st_hex):
    try:
        b = bytes.fromhex(st_hex)
        return struct.unpack_from("<i", b, 8)[0]
    except Exception:
        return None


def orig_trains(samples):
    ev = []
    prev = {1: 0, 2: 0}
    cur = {}
    for s in samples:
        for sl in s["slots"]:
            k = sl[0]
            if k not in (1, 2):
                continue
            rs = sl[4]
            if prev[k] == 0 and rs != 0:
                cur[k] = {"k": k, "t": s["t"], "fc": s.get("fc"), "rr": s["rr"], "runDist": s["runDist"], "stn": stn_of(s.get("st", "")), "gc": s["gc"], "mode": s["mode"],
                          "route": sl[9], "dist": sl[10], "pb": sl[6], "tt": sl[11], "neg": sl[2], "ncar": sl[12], "readyAt": None, "moveAt": None, "end": None, "cum": sl[7]}
                ev.append(cur[k])
            if rs == 3 and k in cur and cur[k]["readyAt"] is None:
                cur[k]["readyAt"] = {"t": s["t"], "rr": s["rr"], "runDist": s["runDist"], "cum": sl[7]}
            if rs != 0 and k in cur and cur[k]["moveAt"] is None and sl[7] > 0.0:
                cur[k]["moveAt"] = {"t": s["t"], "cum": sl[7]}
            if prev[k] != 0 and rs == 0 and k in cur:
                cur[k]["end"] = {"t": s["t"], "rr": s["rr"], "runDist": s["runDist"], "stn": stn_of(s.get("st", "")), "cum": cur[k]["cum"]}
                del cur[k]
            if rs != 0 and k in cur:
                cur[k]["cum"] = sl[7]
            prev[k] = rs
    return ev


def port_trains(samples):
    ev = []
    prev = {1: 0, 2: 0}
    cur = {}
    for s in samples:
        for sl in s["slots"]:
            k = sl[0]
            if k not in (1, 2):
                continue
            used = sl[1]
            if prev[k] == 0 and used:
                cur[k] = {"k": k, "sf": s["sf"], "rr": s["rr"], "runDist": s["runDist"], "stn": s.get("stn"), "gc": s["gc"], "mode": s["mode"], "route": sl[9], "dist": sl[10],
                          "pb": sl[6], "tt": sl[11], "neg": sl[2], "ncar": sl[12], "readyAt": None, "moveAt": None, "end": None, "cum": sl[7]}
                ev.append(cur[k])
            if used and k in cur and sl[4] == 3 and cur[k]["readyAt"] is None:
                cur[k]["readyAt"] = {"sf": s["sf"], "rr": s["rr"], "runDist": s["runDist"], "cum": sl[7]}
            if used and k in cur and cur[k]["moveAt"] is None and sl[7] > 0.0:
                cur[k]["moveAt"] = {"sf": s["sf"], "cum": sl[7]}
            if prev[k] and not used and k in cur:
                cur[k]["end"] = {"sf": s["sf"], "rr": s["rr"], "runDist": s["runDist"], "stn": s.get("stn"), "cum": cur[k]["cum"]}
                del cur[k]
            if used and k in cur:
                cur[k]["cum"] = sl[7]
            prev[k] = used
    return ev


def key_of(e):
    # the spawn route position of a train = its trigger (entryRilTrain copies the RAIL_TRIG route / dist); the first sample may be a frame or two after the spawn, so the
    # route can already have advanced by the train's own travel: match on the route id and the distance within 3 m of cum.
    return (e["route"], round(e["dist"], 0))


def caps_vs_port(caps_path, psamp):
    """--caps CAPTURES.jsonl: each capture of orig_route_multi_tko.sh carries the original's `_riltrain` records (hex, 16 x 0x74 bytes) and the player's registers; the port's log lines
    at the same player position (the same route, within 3 m; the original's captures are standstills, the port passes there while driving) are printed next to it: which trains exist
    there (and, for a stopped train, its place) is comparable; a moving train's phase differs by the harness timing."""
    for line in open(caps_path):
        r = json.loads(line)
        pre = r["pre"]
        raw = r.get("riltrain")
        if not raw:
            continue
        b = bytes.fromhex(raw)
        otr = []
        for k in (1, 2):
            w = b[k * 0x74:(k + 1) * 0x74]
            rs = struct.unpack_from("<i", w, 0x28)[0]
            cum = struct.unpack_from("<f", w, 0x1c)[0]
            acc = struct.unpack_from("<f", w, 0x24)[0]
            sp = struct.unpack_from("<f", w, 0x10)[0]
            rid, rd = struct.unpack_from("<if", w, 0x58)
            tt = struct.unpack_from("<i", w, 0x70)[0]
            otr.append("slot%d %s cum %.1f spd %.3f acc %.1f @%d/%.1f type %d" % (k, "LIVE" if rs in (1, 2, 3) else "free", cum, sp, acc, rid, rd, tt))
        print("\nORIG cap %d %s p=%.1f player %d/%.2f runDist %.1f: %s" % (r["idx"], r["kind"], r["p_marker"], pre["runRoute"], pre["runRouteDist"], pre["runDist"], " | ".join(otr)))
        shown = 0
        last = None
        for s in psamp:
            if s["rr"][0] != pre["runRoute"] or abs(s["rr"][1] - pre["runRouteDist"]) > 3.0:
                continue
            tr = []
            for sl in s["slots"]:
                if sl[0] in (1, 2):
                    tr.append("slot%d %s cum %.1f spd %.3f acc %.1f @%d/%.1f type %d" % (sl[0], "LIVE" if sl[1] else "free", sl[7], sl[5], sl[8], sl[9], sl[10], sl[11]) if sl[1] else "slot%d free" % sl[0])
            sig = (tuple(tr), s["stn"], s["mode"])
            if sig == last:
                continue
            last = sig
            print("   PORT sf %d mode %d stn %d player %d/%.2f runDist %.1f: %s" % (s["sf"], s["mode"], s["stn"], s["rr"][0], s["rr"][1], s["runDist"], " | ".join(tr)))
            shown += 1
            if shown >= 6:
                break
        if shown == 0:
            print("   PORT: the port never passed that position in the log")


def main():
    if "--caps" in sys.argv:
        i = sys.argv.index("--caps")
        caps = sys.argv[i + 1]
        rest = [x for j, x in enumerate(sys.argv[1:], 1) if j != i and j != i + 1 and not x.startswith("--")]
        psamp, pbuilds = load_port(rest[0])
        caps_vs_port(caps, psamp)
        return
    a = [x for x in sys.argv[1:] if not x.startswith("--")]
    limit = 200
    if "--limit" in sys.argv:
        limit = int(sys.argv[sys.argv.index("--limit") + 1])
        a = [x for x in a if x != str(limit)]
    osamp, olists = load_orig(a[0])
    psamp, pbuilds = load_port(a[1])
    ot = orig_trains(osamp)
    pt = port_trains(psamp)
    print("original: %d samples, %d list dumps, %d trains; port: %d log lines, %d builds, %d trains" % (len(osamp), len(olists), len(ot), len(psamp), len(pbuilds), len(pt)))
    used = set()
    print("\nmatched / unmatched trains (orig spawn route/dist = port spawn route/dist within 8 m on the same route):")
    print("%-3s %-22s %-34s %-34s %s" % ("#", "train (route/dist)", "ORIG player rr / runDist / stn / cum-at-first", "PORT player rr / runDist / stn / cum-at-first", "end (orig | port) runDist"))
    n = 0
    for e in ot:
        best = None
        for j, p in enumerate(pt):
            if j in used or p["route"] != e["route"]:
                continue
            d = abs(p["dist"] - e["dist"])
            if d <= 8.0 and (best is None or d < best[0]):
                best = (d, j)
        n += 1
        if best is None:
            print("%-3d %-22s %-34s %-34s" % (n, "%d/%.1f" % (e["route"], e["dist"]), "%d/%.1f %.1f s%s c%.1f" % (e["rr"][0], e["rr"][1], e["runDist"], e["stn"], e["cum"]), "(no port train)"))
            continue
        used.add(best[1])
        p = pt[best[1]]
        oe = e["end"]["runDist"] if e["end"] else None
        pe = p["end"]["runDist"] if p["end"] else None
        print("%-3d %-22s %-34s %-34s %s | %s" % (n, "%d/%.1f" % (e["route"], e["dist"]),
                                                 "%d/%.1f %.1f s%s c%.1f" % (e["rr"][0], e["rr"][1], e["runDist"], e["stn"], e["cum"]),
                                                 "%d/%.1f %.1f s%s c%.1f" % (p["rr"][0], p["rr"][1], p["runDist"], p["stn"], p["cum"]),
                                                 "%.1f" % oe if oe is not None else "-", "%.1f" % pe if pe is not None else "-"))
    for j, p in enumerate(pt):
        if j in used:
            continue
        n += 1
        print("%-3d %-22s %-34s %-34s" % (n, "%d/%.1f" % (p["route"], p["dist"]), "(no original train)", "%d/%.1f %.1f s%s c%.1f" % (p["rr"][0], p["rr"][1], p["runDist"], p["stn"], p["cum"])))
    # armed-set history of the original's list vs the port's
    if olists:
        print("\noriginal list dumps: %d; entries armed (trigPtr1 != 0) in the first / last dump: %d / %d of %d" % (
            len(olists), sum(1 for x in olists[0]["list"] if x[0]), sum(1 for x in olists[-1]["list"] if x[0]), len(olists[0]["list"])))
    if psamp:
        print("port armed entries in the first / last log line: %d / %d" % (len(psamp[0].get("arm", [])), len(psamp[-1].get("arm", []))))


if __name__ == "__main__":
    main()
