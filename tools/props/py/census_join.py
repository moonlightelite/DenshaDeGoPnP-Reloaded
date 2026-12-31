"""Join our [prop] census lines with the records found in the original's batched world draws."""
import sys, os, re, pickle, collections, csv, math
HERE = os.environ.get('PROPS_WORK', os.path.dirname(os.path.abspath(__file__)))
log = sys.argv[1]
res = pickle.load(open(os.path.join(HERE, 'match_world_res.pkl'), 'rb'))
orig = {}
for (r, m, slot, x, y, z, rot, best) in res:
    orig[(round(x, 2), round(y, 2), round(z, 2), m)] = (r, best[0])

pat = re.compile(r'\[prop\] oi=(\d+) mi=(\d+) (\w+) d=([\d.]+) fade=([\d.]+) dsc=(\d+) pos=\(([-\d.]+),([-\d.]+),([-\d.]+)\) rot=([-\d.]+) '
                 r'tris=(\d+) r=([\d.]+) bc=\(([-\d.]+),([-\d.]+),([-\d.]+)\) scr=\(([-\d.]+),([-\d.]+)\) z=([-\d.]+) tp=(-?\d+) '
                 r'pl=(\d+)/(\d+)/(\d+)/(\d+)/(\d+)/(\d+)/(\d+) ams=(\d) yup=(\d) hum=(\d)')
ours = {}
verd = collections.Counter()
for ln in open(log, errors='replace'):
    m = pat.search(ln)
    if not m:
        continue
    g = m.groups()
    oi, mi, v = int(g[0]), int(g[1]), g[2]
    x, y, z = float(g[6]), float(g[7]), float(g[8])
    key = (round(x, 2), round(y, 2), round(z, 2), mi)
    ours[key] = dict(oi=oi, v=v, d=float(g[3]), fade=float(g[4]), dsc=int(g[5]), tris=int(g[10]), r=float(g[11]),
                     scr=(float(g[15]), float(g[16])), z=float(g[17]), tp=int(g[18]), pl=tuple(int(t) for t in g[19:26]),
                     ams=int(g[26]))
    verd[v] += 1
print('our objects', len(ours), 'verdicts', dict(verd))
both = collections.Counter()
extra = []   # ours draws, original does not
missing = []  # original draws, ours does not
for key, o in ours.items():
    og = orig.get(key)
    ind = og is not None and og[1] > 0.9
    both[(o['v'] == 'draw', ind)] += 1
    if o['v'] == 'draw' and not ind:
        extra.append((key, o, og))
for key, (r, frac) in orig.items():
    if frac > 0.9:
        o = ours.get(key)
        if o is None or o['v'] != 'draw':
            missing.append((key, o, r))
print('(ours draws, original draws) counts:', dict(both))
print('original records not drawn by ours:', len(missing))
bymodel = collections.Counter((k[3], (o or {}).get('v')) for k, o, r in missing)
for (m, v), n in bymodel.most_common(25):
    print('  model', m, 'ours verdict', v, ':', n)
print('ours drawn but not in the original batch:', len(extra))
by2 = collections.Counter((k[3], (o['v'])) for k, o, og in extra)
for (m, v), n in by2.most_common(25):
    print('  model', m, ':', n)
# the objects ours culls by frustum/dist although the original draws them: list a few with positions on screen
print('sample of original-drawn records that ours culls:')
n = 0
for key, o, r in sorted(missing, key=lambda t: (t[1] or {}).get('d', 0)):
    if o and n < 25:
        print('  model %d rec %d ours=%s d=%.1f scr=(%.0f,%.0f) z=%.1f r=%.1f' % (key[3], r, o['v'], o['d'], o['scr'][0], o['scr'][1], o['z'], o['r']))
        n += 1
pickle.dump((ours, orig), open(os.path.join(HERE, 'census_join.pkl'), 'wb'))
