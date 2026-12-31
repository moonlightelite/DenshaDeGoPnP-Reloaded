#!/usr/bin/env python3
"""compare_menu.py — pixel comparison harness for the menu standalone.

Usage:
    python3 tools/compare_menu.py <standalone_ppm> <reference_png> [--region x0,y0,x1,y1]

Compares the standalone PPM output to the original reference PNG.
Resizes the standalone to match the reference, then reports:
  - Overall pixel difference (mean abs error per channel)
  - Bounding box of content
  - Per-region comparison if --region is specified
  - Saves a diff visualization PPM
"""
import sys
import struct
from pathlib import Path

def load_ppm(path):
    with open(path, 'rb') as f:
        content = f.read()
    idx = 0
    assert content[idx:idx+2] == b'P6'
    idx += 2
    def skip_ws(data, i):
        while i < len(data):
            if data[i:i+1] == b'#':
                while i < len(data) and data[i:i+1] != b'\n':
                    i += 1
            elif data[i:i+1] in (b' ', b'\t', b'\n', b'\r'):
                i += 1
            else:
                break
        return i
    idx = skip_ws(content, idx)
    ws = idx
    while idx < len(content) and content[idx:idx+1].isdigit():
        idx += 1
    w = int(content[ws:idx])
    idx = skip_ws(content, idx)
    ws = idx
    while idx < len(content) and content[idx:idx+1].isdigit():
        idx += 1
    h = int(content[ws:idx])
    idx = skip_ws(content, idx)
    ws = idx
    while idx < len(content) and content[idx:idx+1].isdigit():
        idx += 1
    maxval = int(content[ws:idx])
    assert maxval == 255
    idx = skip_ws(content, idx)
    return w, h, content[idx:idx + w*h*3]

def load_png(path):
    try:
        from PIL import Image
        img = Image.open(path).convert('RGB')
        return img.size[0], img.size[1], img.tobytes()
    except ImportError:
        import zlib
        with open(path, 'rb') as f:
            raw = f.read()
        assert raw[:8] == b'\x89PNG\r\n\x1a\n'
        pos = 8
        width = height = None
        idat = []
        while pos < len(raw):
            ln = struct.unpack('>I', raw[pos:pos+4])[0]
            ct = raw[pos+4:pos+8]
            cd = raw[pos+8:pos+8+ln]
            if ct == b'IHDR':
                width, height = struct.unpack('>II', cd[:8])
            elif ct == b'IDAT':
                idat.append(cd)
            pos += 12 + ln
        decomp = zlib.decompress(b''.join(idat))
        bpp, stride = 3, width * 3
        out = bytearray()
        prev = bytearray(stride)
        ri = 0
        for y in range(height):
            ft = decomp[ri]; ri += 1
            row = bytearray(decomp[ri:ri+stride]); ri += stride
            if ft == 1:
                for x in range(bpp, stride): row[x] = (row[x] + row[x-bpp]) & 0xff
            elif ft == 2:
                for x in range(stride): row[x] = (row[x] + prev[x]) & 0xff
            elif ft == 3:
                for x in range(stride):
                    l = row[x-bpp] if x >= bpp else 0
                    row[x] = (row[x] + (l + prev[x]) // 2) & 0xff
            elif ft == 4:
                for x in range(stride):
                    a = row[x-bpp] if x >= bpp else 0
                    b, c = prev[x], (prev[x-bpp] if x >= bpp else 0)
                    p = a + b - c
                    pa, pb, pc = abs(p-a), abs(p-b), abs(p-c)
                    row[x] = (row[x] + (a if pa<=pb and pa<=pc else b if pb<=pc else c)) & 0xff
            out.extend(row)
            prev = row
        return width, height, bytes(out)

def save_ppm(path, w, h, data):
    with open(path, 'wb') as f:
        f.write(f'P6\n{w} {h}\n255\n'.encode())
        f.write(data)

def resize_nearest(w, h, data, nw, nh):
    out = bytearray(nw * nh * 3)
    for y in range(nh):
        sy = y * h // nh
        for x in range(nw):
            sx = x * w // nw
            si, di = (sy * w + sx) * 3, (y * nw + x) * 3
            out[di:di+3] = data[si:si+3]
    return bytes(out)

def compare_region(d1, d2, w, h, x0, y0, x1, y1):
    total = sum_err = max_err = diff_count = 0
    for y in range(y0, min(y1, h)):
        for x in range(x0, min(x1, w)):
            i = (y * w + x) * 3
            dr = abs(d1[i] - d2[i])
            dg = abs(d1[i+1] - d2[i+1])
            db = abs(d1[i+2] - d2[i+2])
            pe = (dr + dg + db) // 3
            total += 1
            sum_err += pe
            if pe > max_err: max_err = pe
            if pe > 8: diff_count += 1
    mae = sum_err / total if total else 0
    return mae, max_err, diff_count, total

def main():
    if len(sys.argv) < 3:
        print(f"Usage: {sys.argv[0]} <standalone_ppm> <reference_png> [--region x0,y0,x1,y1]")
        sys.exit(1)
    ppm_path, png_path = sys.argv[1], sys.argv[2]
    region = None
    if '--region' in sys.argv:
        idx = sys.argv.index('--region')
        region = tuple(int(v) for v in sys.argv[idx+1].split(','))

    print(f"Standalone: {ppm_path}")
    w1, h1, d1 = load_ppm(ppm_path)
    print(f"  {w1}x{h1}")
    print(f"Reference:  {png_path}")
    w2, h2, d2 = load_png(png_path)
    print(f"  {w2}x{h2}")

    if (w1, h1) != (w2, h2):
        print(f"Resizing standalone {w1}x{h1} -> {w2}x{h2}")
        d1 = resize_nearest(w1, h1, d1, w2, h2)
        w1, h1 = w2, h2

    # Full comparison
    mae, mx, dc, tot = compare_region(d1, d2, w1, h1, 0, 0, w1, h1)
    print(f"\nFull: MAE={mae:.2f} max={mx} diff={dc}/{tot} ({100*dc/tot:.1f}%)")

    # Content bounding boxes
    for name, d in [("Standalone", d1), ("Reference", d2)]:
        minx, miny, maxx, maxy = w1, h1, 0, 0
        cnt = 0
        for y in range(h1):
            for x in range(w1):
                i = (y * w1 + x) * 3
                if d[i] > 16 or d[i+1] > 16 or d[i+2] > 16:
                    cnt += 1
                    minx, maxx = min(minx,x), max(maxx,x)
                    miny, maxy = min(miny,y), max(maxy,y)
        if cnt:
            print(f"{name} content: x=[{minx},{maxx}] y=[{miny},{maxy}] ({cnt}px)")

    # Region comparison
    if region:
        x0, y0, x1, y1 = region
        mae_r, mx_r, dc_r, tot_r = compare_region(d1, d2, w1, h1, x0, y0, x1, y1)
        print(f"\nRegion ({x0},{y0})-({x1},{y1}): MAE={mae_r:.2f} max={mx_r} diff={dc_r}/{tot_r} ({100*dc_r/tot_r:.1f}%)")

    # Save diff visualization
    diff = bytearray(w1 * h1 * 3)
    for i in range(0, len(d1), 3):
        dr = abs(d1[i] - d2[i])
        dg = abs(d1[i+1] - d2[i+1])
        db = abs(d1[i+2] - d2[i+2])
        m = max(dr, dg, db)
        diff[i] = min(255, m * 2)    # amplify
        diff[i+1] = min(255, m)
        diff[i+2] = 0
    out = '/tmp/menu_diff.ppm'
    save_ppm(out, w1, h1, bytes(diff))
    print(f"\nDiff visualization: {out}")

if __name__ == '__main__':
    main()
