#!/usr/bin/env python3
"""A/B menu/scene comparison: MAD + block diff map + side-by-side + heat.
Usage: ab_compare.py ORIG IMPL OUTPREFIX
Both images are resized to 1280x720 if needed. Outputs:
  <prefix>_sbs.png   (orig | impl)
  <prefix>_heat.png  (diff amplified x4)
  <prefix>_map.txt   (16x9 block MAD map)
"""
import sys
from PIL import Image

def load(p):
    im = Image.open(p).convert("RGB")
    if im.size != (1280, 720):
        im = im.resize((1280, 720), Image.LANCZOS)
    return im

def main():
    orig = load(sys.argv[1]); impl = load(sys.argv[2]); pre = sys.argv[3]
    po = orig.load(); pi = impl.load()
    W, H = 1280, 720
    tot = 0
    # per-block (16x9 of 80x80) sums
    bw, bh = W // 16, H // 9
    blocks = [[0, 0] for _ in range(144)]
    for y in range(H):
        by = y // bh
        for x in range(W):
            a = po[x, y]; b = pi[x, y]
            d = abs(a[0]-b[0]) + abs(a[1]-b[1]) + abs(a[2]-b[2])
            tot += d
            blocks[by * 16 + x // bw][0] += d
            blocks[by * 16 + x // bw][1] += 1
    mad = tot / (W * H * 3)
    print(f"overall MAD = {mad:.2f} / 255")
    # map
    import math
    chars = " .:-=+*#%@"
    with open(pre + "_map.txt", "w") as f:
        for by in range(9):
            row = []
            for bx in range(16):
                s, n = blocks[by * 16 + bx]
                m = s / max(n, 1) / 3  # per-channel MAD for block
                row.append(f"{m:6.1f}")
            f.write(" ".join(row) + "\n")
        f.write("\ncoarse:\n")
        for by in range(9):
            line = ""
            for bx in range(16):
                s, n = blocks[by * 16 + bx]
                m = s / max(n, 1) / 3
                line += chars[min(9, int(m / 6))]
            f.write(f"y={by*80:3d} {line}\n")
    # sbs + heat
    sbs = Image.new("RGB", (W * 2, H))
    sbs.paste(orig, (0, 0)); sbs.paste(impl, (W, 0))
    sbs.save(pre + "_sbs.png")
    heat = Image.new("RGB", (W, H))
    ph = heat.load()
    for y in range(H):
        for x in range(W):
            a = po[x, y]; b = pi[x, y]
            d = min(255, (abs(a[0]-b[0]) + abs(a[1]-b[1]) + abs(a[2]-b[2])) // 3 * 4)
            ph[x, y] = (d, d // 2, 0)
    heat.save(pre + "_heat.png")
    print(f"saved {pre}_sbs.png {pre}_heat.png {pre}_map.txt")

main()
