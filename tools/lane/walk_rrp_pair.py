"""walk_rrp_pair.py TIMELINE.csv L0 PORT_CONSOLE K0 K1: the station-result walk of a natural-drive hold, row by row. TIMELINE.csv = the original gate timeline (rrp_id, rrp_d = _RunRoutePos per tick, diststop), L0 = the L of the first
row with GameCondition 0x100 (the judged edge, k = 0), PORT_CONSOLE = a sim run of the port with DGF_WALK_TRACE=1 (the `[walk] n=` lines, n = k). Prints the replayed route position of both sides per row (the replay
clip of procSReplay: the original writes the slot into _RunRoutePos after moveMap; hold swf_y01_s1 pinned the 2-frame lag of the old ring). Pure python."""
import csv, re, sys
KV = re.compile(r"(\w+)=(\S+)")
tl = list(csv.DictReader(open(sys.argv[1])))
L0 = int(sys.argv[2])                  # first gc=0x100 row (k = 0)
port = {}
first = None
for ln in open(sys.argv[3], errors="replace"):
    if ln.startswith("[walk] "):
        d = dict(KV.findall(ln))
        if all(k in d for k in ("n", "gc", "srmode", "pos", "dist")):
            n = int(d["n"])
            if n == 0 and first is None:
                first = True
            if first and n not in port:
                port[n] = d
            if n > 1500:
                break
byL = {int(r["L"]): r for r in tl}
k0, k1 = int(sys.argv[4]), int(sys.argv[5])
for k in range(k0, k1):
    o = byL[L0 + k]
    p = port.get(k)
    if p is None:
        continue
    print("n=k %d  orig gc %s rrp %s,%s ds %s | port gc %s srm %s pos %s ds %s" % (k, o["gc"], o["rrp_id"], o["rrp_d"], o["diststop"], p["gc"], p["srmode"], p["pos"], p["dist"]))
