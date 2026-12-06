#!/usr/bin/env python3
"""Draws the native launcher's icon and launch pictures: make-art.py OUTDIR

Black, with a white outlined slate.  The launch pictures are plain black so
the app's own screen appears without a flash.
"""
import sys, os
from PIL import Image, ImageDraw

def icon(n):
    im = Image.new('RGB', (n, n), (0, 0, 0))
    d = ImageDraw.Draw(im)
    m, t = n * 26 // 100, max(2, n // 24)
    d.rounded_rectangle([m, m - n // 14, n - m, n - m + n // 14], radius=n // 12, outline=(255, 255, 255), width=t)
    d.line([n * 42 // 100, n - m - n // 60, n * 58 // 100, n - m - n // 60], fill=(255, 255, 255), width=t)
    return im

out = sys.argv[1]
os.makedirs(out, exist_ok=True)
icon(76).save(os.path.join(out, 'Icon-76.png'))
icon(120).save(os.path.join(out, 'Icon-60@2x.png'))
for name, size in (('Default-Portrait~ipad.png', (768, 1024)), ('Default-Landscape~ipad.png', (1024, 768)),
                   ('Default.png', (320, 480)), ('Default@2x.png', (640, 960)), ('Default-568h@2x.png', (640, 1136))):
    Image.new('RGB', size, (0, 0, 0)).save(os.path.join(out, name))
