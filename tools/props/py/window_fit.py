"""Which (railCursor, ViewType) window does the original use? Match ALL pack records against the original's batched
world geometry, then test every candidate window for consistency (every drawn record must lie in the window; records of the
window inside the distance gate and in front of the camera must be drawn)."""
import sys, os, csv, struct, math, collections, pickle
HERE = os.path.dirname(os.path.abspath(__file__))
WORK = os.environ.get('PROPS_WORK', HERE)      # holds data/packB01 (pack_dump output), ent/ (aar_dump of YamanoteBModel), tex/ (D0..D5.bin)
DD = os.environ.get('PROPS_DD', os.path.join(WORK, 'dd'))   # glxtrace_dd draw dumps of the original frame
sys.path.insert(0, HERE)
import numpy as np
import ddread, tokens

PACK = os.path.join(WORK, 'data/packB01')
ENT = os.path.join(WORK, 'ent')
SEQS = [(1016611, 'D3'), (1016633, 'D5'), (1016655, 'D4'), (1016677, 'D0'), (1016699, 'D2'), (1016727, 'D1')]
TID2PLANE = {0x110000: 'D0', 0x11096c: 'D1', 0x111072: 'D2', 0x1109d3: 'D3', 0x1109d5: 'D4', 0x110a18: 'D5'}
G = 0.02
sets = {}
for seq, plane in SEQS:
    d = ddread.read_draw(os.path.join(DD, 'draw_%08d.bin' % seq))
    pos = ddread.attr_array_fast(d, 2).astype(np.float64)
    s = set()
    for p in pos:
        if abs(p[0]) < 1e6:
            s.add((int(math.floor(p[0] / G)), int(math.floor(p[1] / G)), int(math.floor(p[2] / G))))
    sets[plane] = s

def near(s, p):
    k = (int(math.floor(p[0] / G)), int(math.floor(p[1] / G)), int(math.floor(p[2] / G)))
    for dx in (-1, 0, 1):
        for dy in (-1, 0, 1):
            for dz in (-1, 0, 1):
                if (k[0] + dx, k[1] + dy, k[2] + dz) in s:
                    return True
    return False

oki = list(csv.DictReader(open(os.path.join(PACK, 'oki.tsv')), delimiter='\t'))
ptr = list(csv.DictReader(open(os.path.join(PACK, 'ptr.tsv')), delimiter='\t'))
sizes, toks = tokens.yamb_tokens()
cache = {}
def blocks(m):
    if m in cache:
        return cache[m]
    eid = tokens.entry_id(sizes, toks, 1, m)
    out = []
    p = os.path.join(ENT, '%08x.bin' % eid) if eid else None
    if p and os.path.exists(p):
        b = open(p, 'rb').read()
        blk, texCount, matWords = b[8], b[7], b[11]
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
            P = np.zeros((nv, 3))
            for v in range(nv):
                x, y, z = struct.unpack_from('<3h', sub, voff + 13 * v)
                P[v] = (x * scale + bounds[0], y * scale + bounds[1], z * scale + bounds[2])
            out.append({'P': P, 'plane': TID2PLANE.get(tid) if tid else None})
    cache[m] = out
    return out

# the entries on disk cover only the 977/vt3 window; fetch is limited -> restrict to records whose model has an entry
drawn = {}
checked = 0
for ri, e in enumerate(oki):
    m = int(e['remap'])
    bl = blocks(m)
    if not bl:
        continue
    x, y, z, rot = float(e['x']), float(e['y']), float(e['z']), float(e['rotY'])
    c, s = math.cos(rot), math.sin(rot)
    tot = hit = 0
    for b in bl:
        if b['plane'] is None:
            continue
        P = b['P']
        W = np.stack([P[:, 0] * c + P[:, 2] * s + x, P[:, 1] + y, -P[:, 0] * s + P[:, 2] * c + z], axis=1)
        st = sets[b['plane']]
        for p in W:
            tot += 1
            if near(st, p):
                hit += 1
    checked += 1
    drawn[ri] = (hit / max(tot, 1), tot)
O = {ri for ri, (f, t) in drawn.items() if f > 0.9 and t > 0}
print('records checked', checked, 'drawn in the original batches', len(O))
# slot membership of every record
rec_slots = collections.defaultdict(set)
for si, p in enumerate(ptr):
    st = int(p['start'])
    if st < 0 or st >= len(oki) or st > 4000000000:
        continue
    r = st
    while r < len(oki):
        rec_slots[r].add(si)
        if int(oki[r]['term']):
            break
        r += 1
Oslots = collections.Counter()
for r in O:
    for si in rec_slots[r]:
        Oslots[si] += 1
sl = sorted(Oslots)
print('slots containing drawn records: min', sl[0], 'max', sl[-1], 'count', len(sl))
okiCount = 37
def window(cursor, vt):
    stride = 8 if vt <= 2 else 16
    xc = stride + cursor
    slot0 = ((xc >> 3) - (okiCount - 1)) + 3
    xc0 = cursor - (16 if vt >= 3 else 0)
    start0 = (xc0 >> 3) + okiCount - 6
    return set(range(slot0, slot0 + okiCount - 1)) | set(start0 - i for i in range(okiCount - 1))
print('window(977,3) slots', sorted(window(977, 3))[:3], '...', sorted(window(977, 3))[-3:])
cands = []
for vt in (1, 3):
    for c in range(940, 1010):
        W = window(c, vt)
        miss = sum(1 for r in O if not (rec_slots[r] & W))
        cands.append((miss, vt, c))
cands.sort()
print('best windows (missing drawn records, viewType, cursor):', cands[:8])

# --- refine: records in view (ahead, |ndc|<1) + inside the distance gate + inside the window but NOT drawn by the original
VPF = (-1.3553681373596191, 0.0, 0.48447084426879883, 0.48043355345726013, 0.0, 2.7473864555358887, 0.0, 0.0,
       0.7424642443656921, 0.0, 0.884401261806488, 0.8770312070846558, -7794.455078125, 0.9890584945678711,
       -5090.80810546875, -5043.38427734375)
M = np.array(VPF).reshape(4, 4).T
eye = np.array([-2000.426, 6846.344])
inview_gate = set()
for ri, e in enumerate(oki):
    x, y, z = float(e['x']), float(e['y']), float(e['z'])
    dsc = int(e['dsc'])
    lim = 0.75 * 0.4 * (700.0 if dsc < 1001 else 1000.0)
    d = math.hypot(x - eye[0], z - eye[1])
    clip = M @ np.array([x, y, z, 1.0])
    if d <= lim * 0.98 and clip[3] > 20 and abs(clip[0] / clip[3]) < 0.8 and ri in drawn:
        inview_gate.add(ri)
ok = []
for vt in (1, 3):
    for c in range(940, 1010):
        W = window(c, vt)
        miss = sum(1 for r in O if not (rec_slots[r] & W))
        extra = sum(1 for r in inview_gate if (rec_slots[r] & W) and r not in O)
        absent = sum(1 for r in inview_gate if not (rec_slots[r] & W))
        ok.append((miss, extra, absent, vt, c))
good = [t for t in ok if t[0] == 0]
print('windows with zero missing drawn records: (miss, inWindowInViewNotDrawn, inViewDrawnNotInWindow, vt, cursor)')
for t in good[:40]:
    print('  ', t)
print('in-view+gate records (not the fade band) checked:', len(inview_gate), 'of which drawn by the original:', len(inview_gate & O))
