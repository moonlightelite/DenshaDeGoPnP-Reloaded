#!/usr/bin/env python3
"""Presence check for TOP's cyan title ring, not pixel-exact parity."""
import argparse
from PIL import Image

parser = argparse.ArgumentParser()
parser.add_argument("image")
args = parser.parse_args()
im = Image.open(args.image).convert("RGB")
scale = im.height / 420
offset = (im.width - 600 * scale) / 2
region = im.crop((round(offset + 5 * scale), round(2 * scale),
                  round(offset + 110 * scale), round(105 * scale)))
count = sum(g > 110 and b > 110 and min(g, b) > r * 1.12
            for r, g, b in region.getdata())
print(f"cyan title ring pixels={count}")
raise SystemExit(0 if count >= 500 else 1)
