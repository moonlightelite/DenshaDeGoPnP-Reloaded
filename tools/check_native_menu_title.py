#!/usr/bin/env python3
"""Presence regression for yellow TOP title and auxiliary labels, not parity."""
import argparse
from PIL import Image

parser = argparse.ArgumentParser()
parser.add_argument("image")
args = parser.parse_args()
im = Image.open(args.image).convert("RGB")
scale = im.height / 420
offset = (im.width - 600 * scale) / 2
counts = []
for x, y, w, h in ((40, 28, 260, 62), (60, 112, 110, 45)):
    region = im.crop((round(offset + x * scale), round(y * scale),
                      round(offset + (x + w) * scale), round((y + h) * scale)))
    counts.append(sum(r > 120 and g > 120 and b < min(r, g) * 0.7
                      for r, g, b in region.getdata()))
print(f"yellow title pixels={counts[0]} auxiliary pixels={counts[1]}")
raise SystemExit(0 if min(counts) >= 100 else 1)
