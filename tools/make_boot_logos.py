#!/usr/bin/env python3
"""Make the boot-screen logos for the wearable's 128x64 OLED (Band_S3/Logo.h).

Usage:
    python3 tools/make_boot_logos.py ui_crest.png department_banner.png > logos.txt

  ui_crest.png           the University of Ibadan crest (colour, white background)
  department_banner.png  the department banner: UI crest, round Faculty of Computing seal, then the text.
                         The seal is cut from the box (76,20)-(128,73) of the 508x88 banner supplied.
                         For a different banner, change SEAL_BOX below.

Prints two C arrays (UI_CREST 32x40, FACULTY_SEAL 34x34) in XBM order (LSB first) to paste into Logo.h,
and writes logos_preview.png (8x enlarged) next to the output so the result can be checked by eye.
Method: classify colours at full size (white, blue, yellow parts of the crest; light centre of the seal),
area-average down to the OLED size, keep a 1-pixel outline so the shape reads on a monochrome screen.
Needs: pip install pillow numpy scipy
"""
import sys, math
import numpy as np
from PIL import Image, ImageDraw
from scipy import ndimage

SEAL_BOX = (76, 20, 128, 73)
CREST_W, CREST_H = 32, 40
SEAL_W, SEAL_TH, SEAL_FRAC = 34, 110, 0.22


def pool(lit, w, h, frac):
    """Area-average a bool image to w x h; a pixel is on when at least frac of its block is lit."""
    im = Image.fromarray((lit * 255).astype("uint8")).resize((w, h), Image.BOX)
    return np.asarray(im) >= frac * 255


def crest(path):
    a = np.asarray(Image.open(path).convert("RGB")).astype(int)
    r, g, b = a[..., 0], a[..., 1], a[..., 2]
    region = ndimage.binary_fill_holes(ndimage.binary_closing(a.sum(2) < 660, iterations=2))
    lab, n = ndimage.label(region)
    sizes = ndimage.sum(region, lab, range(1, n + 1))
    region = lab == (1 + int(np.argmax(sizes)))           # the crest itself, not stray marks
    ys, xs = np.where(region)
    y0, y1, x0, x1 = ys.min(), ys.max() + 1, xs.min(), xs.max() + 1
    yellow = region & (r > 170) & (g > 130) & (b < 140)
    white = region & (r > 200) & (g > 200) & (b > 200)
    blue = region & (b > 150) & (r < 150)
    edge = region & ~ndimage.binary_erosion(region, iterations=3)
    crop = lambda m: m[y0:y1, x0:x1]
    return pool(crop(white | blue | yellow), CREST_W, CREST_H, 0.55) | pool(crop(edge), CREST_W, CREST_H, 0.30)


def seal(path):
    bn = np.asarray(Image.open(path).convert("RGB").crop(SEAL_BOX)).astype(int)
    lum = 0.3 * bn[..., 0] + 0.59 * bn[..., 1] + 0.11 * bn[..., 2]
    h, w = lum.shape
    big = np.asarray(Image.fromarray(lum.clip(0, 255).astype("uint8")).resize((w * 6, h * 6), Image.LANCZOS)).astype(int)
    cy, cx = big.shape[0] / 2, big.shape[1] / 2
    yy, xx = np.mgrid[0:big.shape[0], 0:big.shape[1]]
    centre = (big > SEAL_TH) & (np.hypot(yy - cy, xx - cx) < min(cx, cy) * 0.62)
    s = pool(centre, SEAL_W, SEAL_W, SEAL_FRAC)
    ring = Image.new("1", (SEAL_W, SEAL_W), 0)
    d = ImageDraw.Draw(ring)
    d.ellipse((0, 0, SEAL_W - 1, SEAL_W - 1), outline=1)
    d.ellipse((3, 3, SEAL_W - 4, SEAL_W - 4), outline=1)
    s = s | np.asarray(ring)
    for k in range(0, 360, 14):                              # beads between the rings, gap at the bottom
        if 60 < k < 120:
            continue
        x = int(round(SEAL_W / 2 - 0.5 + (SEAL_W / 2 - 2.2) * math.cos(math.radians(k))))
        y = int(round(SEAL_W / 2 - 0.5 + (SEAL_W / 2 - 2.2) * math.sin(math.radians(k))))
        s[y, x] = True
    return s


def xbm(name, m):
    h, w = m.shape
    out = []
    for y in range(h):
        for bx in range(0, w, 8):
            v = 0
            for i in range(8):
                if bx + i < w and m[y, bx + i]:
                    v |= 1 << i
            out.append("0x%02X" % v)
    rows = [",".join(out[i:i + 16]) for i in range(0, len(out), 16)]
    return (f"const uint8_t {name}_W = {w}, {name}_H = {h};\n"
            f"static const unsigned char {name}_BITS[] PROGMEM = {{\n  " + ",\n  ".join(rows) + "};\n")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    c, s = crest(sys.argv[1]), seal(sys.argv[2])
    print(xbm("UI_CREST", c))
    print(xbm("FACULTY_SEAL", s))
    prev = Image.new("L", (128, 64), 0)
    prev.paste(Image.fromarray((c * 255).astype("uint8")), (0, 12))
    prev.paste(Image.fromarray((s * 255).astype("uint8")), (128 - SEAL_W, 15))
    prev.resize((128 * 8, 64 * 8), Image.NEAREST).save("logos_preview.png")
