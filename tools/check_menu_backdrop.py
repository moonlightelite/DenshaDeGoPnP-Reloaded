#!/usr/bin/env python3
"""Check that a settled TopMenu capture contains its photographic backdrop.

This is a missing-background regression check, not a visual-parity verdict.
The sampled left margin excludes the original's menu buttons and title.
Run against a game-window capture (not a desktop screenshot).
"""
import argparse
import json
from PIL import Image, ImageStat


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image")
    args = parser.parse_args()
    image = Image.open(args.image).convert("RGB")
    width, height = image.size
    region = image.crop((int(width * .11), int(height * .35),
                         int(width * .19), int(height * .70)))
    pixels = list(region.getdata())
    visible = sum(max(pixel) > 8 for pixel in pixels) / len(pixels)
    variation = max(ImageStat.Stat(region).stddev)
    passed = visible > .5 and variation > 3
    print(json.dumps({"image": args.image, "visible_fraction": visible,
                      "max_channel_stddev": variation,
                      "backdrop_present": passed}))
    return 0 if passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
