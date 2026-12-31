import sys
import numpy as np
from PIL import Image
from scipy import ndimage

for p in sys.argv[1:]:
    a = np.asarray(Image.open(p).convert("RGB")).astype(int)
    m = a.sum(axis=2) <= 6
    lab, n = ndimage.label(m)
    out = []
    for i, sl in enumerate(ndimage.find_objects(lab), 1):
        area = (lab[sl] == i).sum()
        if area >= 400:
            y, x = sl
            out.append((x.start, y.start, x.stop, y.stop, int(area)))
    print(p, out)
