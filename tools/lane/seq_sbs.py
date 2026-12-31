# seq_sbs.py RUNDIR PORTDIR TAGSWAP.json SHIFT OUT.png TAG[,TAG..] [X0,Y0,X1,Y1]: side-by-side (original left, port right) of sequence stops; RUNDIR holds shots/snap/<tag>/shot_*.ppm, PORTDIR sw_<swap>.ppm.
import json, sys, glob
from PIL import Image
# sbs2.py RUNDIR PORTDIR TAGSWAP SHIFT OUT TAG[,TAG..] [x0,y0,x1,y1]
run, port, tsf, shift, out = sys.argv[1], sys.argv[2], sys.argv[3], int(sys.argv[4]), sys.argv[5]
tags = sys.argv[6].split(',')
crop = tuple(int(x) for x in sys.argv[7].split(',')) if len(sys.argv) > 7 else None
ts = json.load(open(tsf))
ims = []
for t in tags:
    o = glob.glob('%s/shots/snap/%s/shot_*.ppm' % (run, t))[0]
    p = '%s/sw_%05d.ppm' % (port, ts[t] + shift)
    a = Image.open(o).convert('RGB'); b = Image.open(p).convert('RGB')
    if crop:
        a = a.crop(crop); b = b.crop(crop)
    else:
        a = a.resize((640, 360)); b = b.resize((640, 360))
    ims.append((a, b))
w, h = ims[0][0].size
W = Image.new('RGB', (w * 2 + 4, (h + 4) * len(ims)), (255, 0, 255))
for i, (a, b) in enumerate(ims):
    W.paste(a, (0, i * (h + 4))); W.paste(b, (w + 4, i * (h + 4)))
W.save(out)
print(W.size)
