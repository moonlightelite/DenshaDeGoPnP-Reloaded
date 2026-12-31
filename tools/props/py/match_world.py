"""Which OkiTable records does the ORIGINAL draw in the batched world draws of the Osaki frame?

The original merges all alpha==1 oki objects into one glDrawElements per texture plane (float world positions).
We recompute each window record's world-space vertices from its ALMS model + placement and test membership.
usage: match_world.py [cursor=977] [viewType=3]
"""
import sys, os, csv, struct, math, collections
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
HERE = os.path.dirname(os.path.abspath(__file__))
WORK = os.environ.get('PROPS_WORK', HERE)
import numpy as np
import ddread, tokens

DD = os.environ.get('PROPS_DD', os.path.join(WORK, 'dd'))
PACK = os.path.join(WORK, 'data/packB01')
ENT = os.path.join(WORK, 'ent')
cursor = int(sys.argv[1]) if len(sys.argv) > 1 else 977
viewType = int(sys.argv[2]) if len(sys.argv) > 2 else 3

# draw seq -> plane name (order seen in the frame: D3 D5 D4 D0 D2 D1)
SEQS = [(1016611, 'D3'), (1016633, 'D5'), (1016655, 'D4'), (1016677, 'D0'), (1016699, 'D2'), (1016727, 'D1')]
TID2PLANE = {0x110000: 'D0', 0x11096c: 'D1', 0x111072: 'D2', 0x1109d3: 'D3', 0x1109d5: 'D4', 0x110a18: 'D5'}

orig = {}
for seq, plane in SEQS:
    d = ddread.read_draw(os.path.join(DD, 'draw_%08d.bin' % seq))
    pos = ddread.attr_array_fast(d, 2).astype(np.float64)
    uv = ddread.attr_array_fast(d, 1)
    orig[plane] = {'pos': pos, 'uv': uv, 'idx': d['idx'], 'count': d['count']}
    print(plane, 'verts', len(pos), 'indices', d['count'], 'pos range', pos.min(0).round(1), pos.max(0).round(1))

# spatial hash of the original's vertices (1 cm grid) per plane
G = 0.02
def key(p):
    return (int(math.floor(p[0] / G)), int(math.floor(p[1] / G)), int(math.floor(p[2] / G)))
sets = {}
for plane, o in orig.items():
    s = set()
    for p in o['pos']:
        s.add(key(p))
    sets[plane] = s

def near(s, p):
    k = key(p)
    for dx in (-1, 0, 1):
        for dy in (-1, 0, 1):
            for dz in (-1, 0, 1):
                if (k[0] + dx, k[1] + dy, k[2] + dz) in s:
                    return True
    return False

# --- window records
def rd(name):
    with open(os.path.join(PACK, name)) as f:
        return list(csv.DictReader(f, delimiter='\t'))
oki = rd('oki.tsv'); ptr = rd('ptr.tsv')
okiCount = 37
stride = 8 if viewType <= 2 else 16
xc = stride + cursor
slot0 = ((xc >> 3) - (okiCount - 1)) + 3
xc0 = cursor - (16 if viewType >= 3 else 0)
slotStart0 = (xc0 >> 3) + okiCount - 6
slots = list(range(slot0, slot0 + okiCount - 1)) + [slotStart0 - i for i in range(okiCount - 1)]
recs = collections.OrderedDict()
for s in slots:
    if s < 0 or s >= len(ptr):
        continue
    r = int(ptr[s]['start'])
    while r < len(oki):
        recs.setdefault(r, oki[r])
        if int(oki[r]['term']):
            break
        r += 1
print('window records', len(recs))

sizes, toks = tokens.yamb_tokens()
cache = {}
def model_blocks(m):
    if m in cache:
        return cache[m]
    eid = tokens.entry_id(sizes, toks, 1, m)
    out = []
    if eid:
        p = os.path.join(ENT, '%08x.bin' % eid)
        if os.path.exists(p):
            b = open(p, 'rb').read()
            blk = b[8]
            matCount, texCount, matWords = b[6], b[7], b[11]
            bounds = struct.unpack_from('<4f', b, 12)
            matOff = struct.unpack_from('<H', b, 12 + 16)[0]
            tidOff = struct.unpack_from('<H', b, 12 + 18)[0]
            tbl = struct.unpack_from('<H', b, 0x22)[0]
            texIds = list(struct.unpack_from('<%dI' % texCount, b, tidOff)) if texCount else []
            offs = list(struct.unpack_from('<%dI' % blk, b, tbl))
            scale = bounds[3] / 32768.0
            for i, o in enumerate(offs):
                rec = (offs[i + 1] - o) if i + 1 < blk else (len(b) - o)
                sub = b[o:o + rec]
                w0, w1 = struct.unpack_from('<II', sub, 0x30)
                if (w0 >> 20) != 0xd0:
                    continue
                voff = w0 & 0xfffff; ioff = w1 & 0xfffff
                nv = (ioff - voff) // 13
                mo = matOff + sub[0] * matWords * 4
                flags = struct.unpack_from('<I', b, mo)[0]
                layer = b[mo + 4]
                tid = texIds[layer] & 0xffffff if ((flags >> 1) & 7) and layer < len(texIds) else None
                P = np.zeros((nv, 3)); UV = np.zeros((nv, 2), dtype=np.int64)
                for v in range(nv):
                    x, y, z = struct.unpack_from('<3h', sub, voff + 13 * v)
                    u, vv = struct.unpack_from('<HH', sub, voff + 13 * v + 9)
                    P[v] = (x * scale + bounds[0], y * scale + bounds[1], z * scale + bounds[2])
                    UV[v] = (u, vv)
                idx = []
                for k in range((rec - ioff) // 2):
                    t = struct.unpack_from('<H', sub, ioff + 2 * k)[0]
                    if t >= nv:
                        break
                    idx.append(t)
                used = sorted(set(t for k in range(0, len(idx) - 2, 3) for t in idx[k:k + 3]))
                out.append({'P': P[used], 'plane': TID2PLANE.get(tid) if tid else None})
    cache[m] = out
    return out

def world(P, x, y, z, rot, conv):
    c, s = math.cos(rot), math.sin(rot)
    if conv == 0:      # our renderer: bx = lx*cs + lz*sn ; bz = -lx*sn + lz*cs
        wx = P[:, 0] * c + P[:, 2] * s; wz = -P[:, 0] * s + P[:, 2] * c
    else:              # flipped
        wx = P[:, 0] * c - P[:, 2] * s; wz = P[:, 0] * s + P[:, 2] * c
    return np.stack([wx + x, P[:, 1] + y, wz + z], axis=1)

res = []
for r, e in recs.items():
    m = int(e['remap'])
    x, y, z, rot = float(e['x']), float(e['y']), float(e['z']), float(e['rotY'])
    blocks = model_blocks(m)
    if not blocks:
        continue
    best = None
    for conv in (0, 1):
        tot = 0; hit = 0
        for bl in blocks:
            if bl['plane'] is None:
                continue
            W = world(bl['P'], x, y, z, rot, conv)
            s = sets.get(bl['plane'])
            for p in W:
                tot += 1
                if near(s, p):
                    hit += 1
        frac = hit / max(tot, 1)
        if best is None or frac > best[0]:
            best = (frac, conv, hit, tot)
    res.append((r, m, e['slot'], x, y, z, rot, best))
n_drawn = sum(1 for t in res if t[7][0] > 0.9)
print('records with >90%% of vertices in the original batches: %d / %d' % (n_drawn, len(res)))
convs = collections.Counter(t[7][1] for t in res if t[7][0] > 0.9)
print('rotation convention of the matches (0 = our renderer, 1 = flipped):', dict(convs))
byc = collections.defaultdict(lambda: [0, 0])
for t in res:
    byc[t[1]][0] += 1
    if t[7][0] > 0.9:
        byc[t[1]][1] += 1
print('per model: model records drawn_in_original')
for m, (n, d) in sorted(byc.items(), key=lambda kv: -kv[1][0])[:60]:
    print('  model %d: %d records, %d in the original batches' % (m, n, d))
import pickle
pickle.dump(res, open(os.path.join(WORK, 'match_world_res.pkl'), 'wb'))
