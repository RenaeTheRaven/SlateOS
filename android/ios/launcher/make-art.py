#!/usr/bin/env python3
"""Draws the launcher's icon and launch picture: make-art.py OUTDIR"""
import sys, os
from PIL import Image, ImageDraw, ImageFont

def font(px):
    for p in ('/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf', '/usr/share/fonts/TTF/DejaVuSans.ttf'):
        if os.path.exists(p):
            return ImageFont.truetype(p, px)
    return ImageFont.load_default()

def icon(n):
    im = Image.new('RGB', (n, n), (38, 50, 56))
    d = ImageDraw.Draw(im)
    m = n // 5
    d.rectangle([m, m, n - m, n - m], fill=(84, 110, 122))
    d.rectangle([m + n // 12, m + n // 12, n - m - n // 12, n - m - n // 12], fill=(207, 216, 220))
    return im

def launch(w, h):
    im = Image.new('RGB', (w, h), (38, 50, 56))
    d = ImageDraw.Draw(im)
    lines = [(48, 'Slate OS is starting'), (0, ''), (28, 'In about a minute the screen goes dark.'),
             (28, 'Then press Home once.'), (0, ''), (28, 'To stay in iOS, press Home now.')]
    y = h // 3
    for px, t in lines:
        if not t:
            y += 30; continue
        f = font(px)
        tw = d.textlength(t, font=f)
        d.text(((w - tw) // 2, y), t, font=f, fill=(236, 239, 241))
        y += px + 18
    return im

out = sys.argv[1]
os.makedirs(out, exist_ok=True)
icon(76).save(os.path.join(out, 'Icon-76.png'))
icon(120).save(os.path.join(out, 'Icon-60@2x.png'))
launch(768, 1024).save(os.path.join(out, 'Default-Portrait~ipad.png'))
launch(1024, 768).save(os.path.join(out, 'Default-Landscape~ipad.png'))
launch(320, 480).save(os.path.join(out, 'Default.png'))
