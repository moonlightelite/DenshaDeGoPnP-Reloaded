#!/usr/bin/env python3
"""overlay.py DUMP.txt IMAGE.png OUT.png [--filter REGEX] [--eyeh 2.64] [--back 1.30] [--fov 40.0012]
Project the oki triangles of an oki_dump file with the original cab camera onto a screenshot."""
import math
import re
import sys
from PIL import Image, ImageDraw

args = sys.argv[1:]
dump, img, out = args[0], args[1], args[2]
flt = None
eyeh, back, fov = 2.64, 1.30, 40.0012
labels = '--labels' in args
i = 3
while i < len(args):
    if args[i] == '--filter':
        flt = re.compile(args[i + 1]); i += 2
    elif args[i] == '--eyeh':
        eyeh = float(args[i + 1]); i += 2
    elif args[i] == '--back':
        back = float(args[i + 1]); i += 2
    elif args[i] == '--fov':
        fov = float(args[i + 1]); i += 2
    else:
        i += 1

cab = None
rails = []
recs = []   # (name, id, tris)
cur = None
for line in open(dump):
    if line.startswith('CAB'):
        p = line.split()
        cab = [float(p[1]), float(p[2]), float(p[3])]
        d = [float(p[4]), float(p[5])]
    elif line.startswith('RAILS'):
        for tok in line.split()[1:]:
            rails.append([float(v) for v in tok.split(',')])
    elif line.startswith('R '):
        p = line.split()
        cur = dict(id=int(p[1]), name=p[2], tris=[], extra=' '.join(p[3:]))
        recs.append(cur)
    elif line.startswith('T '):
        p = line.split()
        v = [float(x) for x in p[1:10]]
        cur['tris'].append(v)

# ahead point: rail 8 points (10 m) ahead of the cab rail index (use rails list: find nearest to cab)
best = min(range(len(rails)), key=lambda k: (rails[k][0] - cab[0]) ** 2 + (rails[k][2] - cab[2]) ** 2)
ahead = rails[min(best + 8, len(rails) - 1)]
zb = [cab[k] - ahead[k] for k in range(3)]
n = math.sqrt(sum(c * c for c in zb)); zb = [c / n for c in zb]
down = (0, -1, 0)
xb = [zb[1] * down[2] - zb[2] * down[1], zb[2] * down[0] - zb[0] * down[2], zb[0] * down[1] - zb[1] * down[0]]
n = math.sqrt(sum(c * c for c in xb)); xb = [c / n for c in xb]
yb = [zb[1] * xb[2] - zb[2] * xb[1], zb[2] * xb[0] - zb[0] * xb[2], zb[0] * xb[1] - zb[1] * xb[0]]
eye = [cab[k] + yb[k] * eyeh + zb[k] * back for k in range(3)]
center = [ahead[k] + yb[k] * eyeh + zb[k] * back for k in range(3)]
fwd = [center[k] - eye[k] for k in range(3)]
n = math.sqrt(sum(c * c for c in fwd)); fwd = [c / n for c in fwd]
up0 = (0, 1, 0)
right = [fwd[1] * up0[2] - fwd[2] * up0[1], fwd[2] * up0[0] - fwd[0] * up0[2], fwd[0] * up0[1] - fwd[1] * up0[0]]
n = math.sqrt(sum(c * c for c in right)); right = [c / n for c in right]
upv = [right[1] * fwd[2] - right[2] * fwd[1], right[2] * fwd[0] - right[0] * fwd[2], right[0] * fwd[1] - right[1] * fwd[0]]
F = 360.0 / math.tan(math.radians(fov) / 2.0)
print('eye', eye, 'fwd', fwd, 'f', F, file=sys.stderr)


def cam(p):
    d = [p[k] - eye[k] for k in range(3)]
    return (sum(d[k] * right[k] for k in range(3)), sum(d[k] * upv[k] for k in range(3)), sum(d[k] * fwd[k] for k in range(3)))


def proj(c):
    return (640.0 + c[0] / c[2] * F, 360.0 - c[1] / c[2] * F)


def clip_edge(a, b, near=0.3):
    if a[2] < near and b[2] < near:
        return None
    if a[2] < near:
        t = (near - a[2]) / (b[2] - a[2]); a = tuple(a[k] + (b[k] - a[k]) * t for k in range(3))
    elif b[2] < near:
        t = (near - b[2]) / (a[2] - b[2]); b = tuple(b[k] + (a[k] - b[k]) * t for k in range(3))
    return a, b


im = Image.open(img).convert('RGBA')
ov = Image.new('RGBA', im.size, (0, 0, 0, 0))
dr = ImageDraw.Draw(ov)
palette = [(255, 0, 0), (0, 255, 0), (0, 128, 255), (255, 255, 0), (255, 0, 255), (0, 255, 255), (255, 128, 0), (160, 255, 0)]
for ri, r in enumerate(recs):
    if flt and not flt.search(r['name']):
        continue
    col = palette[r['id'] % len(palette)] + (150,)
    for t in r['tris']:
        pts = [cam(t[0:3]), cam(t[3:6]), cam(t[6:9])]
        for a, b in ((0, 1), (1, 2), (2, 0)):
            e = clip_edge(pts[a], pts[b])
            if e:
                pa, pb = proj(e[0]), proj(e[1])
                dr.line([pa, pb], fill=col, width=1)
    if labels and r['tris']:
        p0 = cam(r['tris'][0][0:3])
        if p0[2] > 1:
            x, y = proj(p0)
            if 0 <= x < 1280 and 0 <= y < 720:
                dr.text((x, y), '%s' % r['name'][:12], fill=(255, 255, 255, 255))
res = Image.alpha_composite(im, ov).convert('RGB')
res.save(out)
print('saved', out)
