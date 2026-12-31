#!/usr/bin/env python3
"""sheet.py OUT.png COLS SCALE file1 file2 ... : contact sheet (labels = file names)"""
import sys
from PIL import Image, ImageDraw
out, cols, scale = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
files = sys.argv[4:]
ims = [Image.open(f).convert("RGB") for f in files]
w, h = ims[0].size
w2, h2 = w // scale, h // scale
rows = (len(ims) + cols - 1) // cols
sheet = Image.new("RGB", (cols * w2, rows * (h2 + 12)), (30, 30, 30))
d = ImageDraw.Draw(sheet)
for i, im in enumerate(ims):
    x, y = (i % cols) * w2, (i // cols) * (h2 + 12)
    sheet.paste(im.resize((w2, h2)), (x, y + 12))
    d.text((x + 2, y), files[i].split("/")[-1][-34:], fill=(255, 255, 0))
sheet.save(out)
