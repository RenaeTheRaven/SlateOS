#!/usr/bin/env python3
"""A game's cover from a Doom WAD: its TITLEPIC (a picture in Doom's patch
format) in the colours of its PLAYPAL, as a P6 PPM.

    wad-cover.py freedoom1.wad cover.ppm

Freedoom's title picture is under Freedoom's BSD licence, like the rest of
the WAD the package already carries."""
import struct
import sys


def lumps(data):
    ident, n, off = struct.unpack_from("<4sii", data, 0)
    if ident not in (b"IWAD", b"PWAD"):
        raise SystemExit("not a WAD")
    out = {}
    for i in range(n):
        pos, size, name = struct.unpack_from("<ii8s", data, off + 16 * i)
        out.setdefault(name.rstrip(b"\0").decode("ascii", "replace"), data[pos:pos + size])
    return out


def main():
    wad, out = sys.argv[1], sys.argv[2]
    with open(wad, "rb") as f:
        L = lumps(f.read())
    pal = L["PLAYPAL"][:768]
    pic = L["TITLEPIC"]
    w, h, _, _ = struct.unpack_from("<hhhh", pic, 0)
    px = bytearray(pal[0:3] * (w * h))       # colour 0 where nothing is drawn
    for x in range(w):
        p = struct.unpack_from("<I", pic, 8 + 4 * x)[0]
        while pic[p] != 0xFF:                # posts: top, length, pad, pixels, pad
            top, n = pic[p], pic[p + 1]
            for i in range(n):
                y = top + i
                if y < h:
                    c = pic[p + 3 + i]
                    px[(y * w + x) * 3:(y * w + x) * 3 + 3] = pal[c * 3:c * 3 + 3]
            p += n + 4
    with open(out, "wb") as f:
        f.write(b"P6 %d %d 255\n" % (w, h))
        f.write(px)
    print(f"cover: {out}, {w}x{h}")


if __name__ == "__main__":
    main()
