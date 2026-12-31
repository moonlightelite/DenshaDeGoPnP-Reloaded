import re, sys
rows = {}
for line in open(sys.argv[1]):
    m = re.match(r"\s*([\d.]+) shot (\S+) (before|after):\s*(.*)", line)
    if not m:
        continue
    t, name, ba, rest = m.groups()
    kv = dict(re.findall(r"(\w+)=(-?[\d.]+)", rest))
    rows.setdefault(name, {})[ba] = kv
for name, d in rows.items():
    b, a = d.get("before"), d.get("after")
    if not b or not a:
        continue
    keys = ("stInt", "openCnt", "mapCnt", "sCnt", "gc", "mmm")
    stable = all(b.get(k) == a.get(k) for k in keys)
    print("%-10s %s stInt=%s open=%s->%s map=%s->%s sCnt=%s->%s gc=%s mmm=%s" % (
        name, "STABLE" if stable else "      ", b["stInt"], b["openCnt"], a["openCnt"], b["mapCnt"], a["mapCnt"],
        b["sCnt"], a["sCnt"], b["gc"], b["mmm"]))
