#!/usr/bin/env python3
"""Presence check for TOP's gold credit icon and digits, not parity."""
import argparse
from PIL import Image

parser = argparse.ArgumentParser()
parser.add_argument("image")
args = parser.parse_args()
im = Image.open(args.image).convert("RGB")
scale = im.height / 420
offset = (im.width - 600 * scale) / 2
counts = []
for x, y, w, h in ((440, 350, 50, 40), (540, 355, 50, 30)):
    region = im.crop((round(offset + x * scale), round(y * scale),
                      round(offset + (x + w) * scale), round((y + h) * scale)))
    counts.append(sum(r > 140 and g > 120 and b < min(r, g) * .7
                      for r, g, b in region.getdata()))
print(f"gold credit icon pixels={counts[0]} digit pixels={counts[1]}")
raise SystemExit(0 if counts[0] >= 100 and counts[1] >= 10 else 1)
