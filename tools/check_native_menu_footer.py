#!/usr/bin/env python3
"""Check green help-text presence in a settled TOP capture, not full parity."""
import argparse
from PIL import Image

parser = argparse.ArgumentParser()
parser.add_argument("image")
args = parser.parse_args()
im = Image.open(args.image).convert("RGB")
scale = im.height / 420
offset = (im.width - 600 * scale) / 2
region = im.crop((round(offset + 10 * scale), round(396 * scale),
                  round(offset + 590 * scale), round(414 * scale)))
count = sum(g > 100 and g > r * 1.2 and g > b * 1.15
            for r, g, b in region.getdata())
print(f"green footer pixels={count}")
raise SystemExit(0 if count >= 150 else 1)
