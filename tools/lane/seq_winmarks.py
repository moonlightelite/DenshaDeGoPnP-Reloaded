# seq_winmarks.py PORT_CONSOLE STOPS.jsonl C OUT_PREFIX [tag prefixes]: DGF_SHOT_SWAPS marks (OUT_PREFIX_marks.txt; the capture env var holds only ~1000 characters: split the list) and the tag -> swap JSON (OUT_PREFIX_tagswap.json) of the port frames of the original's stops (f = original logic frame + C).
"""winmarks2.py CONSOLE STOPS.jsonl C OUT_PREFIX [prefixes]: marks (swaps) + tag->swap map of the port frames for the original's stops, f = original logic frame + C (seq_pair constant offset)."""
import json, re, sys
con, stops, c, out = sys.argv[1], sys.argv[2], int(sys.argv[3]), sys.argv[4]
prefixes = sys.argv[5].split(',') if len(sys.argv) > 5 else ['p1_', 'p2_']
tab = {}
for ln in open(con, errors='replace'):
    m = re.search(r'\[seq\] f=(\d+) swap=(\d+)', ln)
    if m: tab[int(m.group(1))] = int(m.group(2))
fmap = {}
for ln in open(stops):
    r = json.loads(ln)
    if not any(r['tag'].startswith(p) for p in prefixes): continue
    f = int(r['frame']) + c
    if f in tab: fmap[r['tag']] = tab[f]
marks = sorted(set(fmap.values()))
open(out + '_marks.txt', 'w').write(','.join(map(str, marks)))
json.dump(fmap, open(out + '_tagswap.json', 'w'))
print(len(fmap), len(marks))
