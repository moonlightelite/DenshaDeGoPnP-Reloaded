import re, csv, sys
# tt_map.py MG_DIR PREFIX N0 N1 [cols...]: map the stops PREFIX_n to their timeline rows (the frame L of the VSTOP line) and print the words
d, prefix, n0, n1 = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4])
cols = sys.argv[5:] or ['tmgr', 'tm_cnt', 'tm_s3', 'tm_done', 'mgid', 'mi', 'mi70', 'subp', 'mw30', 'fadeen']
vs = {}
for ln in open(d + '/poll.log', errors='replace'):
    m = re.match(r'\s*[\d.]+ VSTOP ' + prefix + r'(\d+) seq=\d+ frame=(\d+)', ln)
    if m:
        vs[int(m.group(1))] = int(m.group(2))
rows = {int(r['L']): r for r in csv.DictReader(open(d + '/timeline.csv'))}
print(len(vs), 'stops, frames', min(vs.values()), max(vs.values()))
for n in range(n0, n1 + 1):
    L = vs.get(n)
    r = rows.get(L)
    if r is None:
        print(prefix, n, L, 'no row')
        continue
    print('%s%d L=%d ' % (prefix, n, L) + ' '.join('%s=%s' % (c, r.get(c)) for c in cols))
