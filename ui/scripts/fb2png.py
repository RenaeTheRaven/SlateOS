#!/usr/bin/env python3
"""A raw framebuffer dump to PNG, with no libraries.

    fb2png.py RAW OUT.png WIDTH HEIGHT STRIDE BPP

32 bpp is read as XRGB8888 (little-endian B, G, R, X), 16 bpp as RGB565.
"""
import struct
import sys
import zlib


def main():
    raw, out = sys.argv[1], sys.argv[2]
    w, h, stride, bpp = (int(x) for x in sys.argv[3:7])
    data = open(raw, "rb").read()
    if len(data) < stride * h:
        sys.exit("fb2png: %d bytes, %d needed" % (len(data), stride * h))
    rows = bytearray()
    for y in range(h):
        line = data[y * stride:y * stride + w * bpp // 8]
        rows.append(0)
        if bpp == 32:
            px = bytearray(w * 3)
            px[0::3] = line[2::4]
            px[1::3] = line[1::4]
            px[2::3] = line[0::4]
            rows += px
        elif bpp == 16:
            for x in range(w):
                p = line[2 * x] | line[2 * x + 1] << 8
                rows += bytes(((p >> 11 & 31) << 3, (p >> 5 & 63) << 2, (p & 31) << 3))
        else:
            sys.exit("fb2png: %d bpp is not handled" % bpp)

    def chunk(t, d):
        c = struct.pack(">I", len(d)) + t + d
        return c + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)

    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(bytes(rows), 6)) + chunk(b"IEND", b"")
    open(out, "wb").write(png)


if __name__ == "__main__":
    main()
