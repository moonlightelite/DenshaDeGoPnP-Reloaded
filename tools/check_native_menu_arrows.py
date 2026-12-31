#!/usr/bin/env python3
"""Check for the original red TOP selection arrows in a captured frame."""
import argparse
from PIL import Image

parser = argparse.ArgumentParser()
parser.add_argument("image")
parser.add_argument("--row", type=int, choices=range(4), default=0)
args = parser.parse_args()
im = Image.open(args.image).convert("RGB")
scale = im.height / 420
offset = (im.width - 600 * scale) / 2
x = 250 - 60 * args.row
y = 120 + 66 * args.row
counts = []
for center in (x - 24, x + 296):
    box = (round(offset + (center - 12) * scale), round((y + 18) * scale),
           round(offset + (center + 12) * scale), round((y + 42) * scale))
    counts.append(sum(r > 150 and r > g * 1.8 and r > b * 1.8
                      for r, g, b in im.crop(box).getdata()))
print(f"red arrow pixels left={counts[0]} right={counts[1]}")
raise SystemExit(0 if min(counts) >= 8 else 1)
