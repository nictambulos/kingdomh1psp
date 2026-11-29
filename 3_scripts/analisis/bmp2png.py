"""bmp2png.py IN.bmp OUT.png - convert the renderer's 24-bit frame dumps (gs_frame_NNNN.bmp) to PNG, no dependencies.
Also prints how many pixels are not black."""
import struct
import sys
import zlib

src, dst = sys.argv[1], sys.argv[2]
b = open(src, "rb").read()
off, = struct.unpack_from("<I", b, 10)
w, h = struct.unpack_from("<ii", b, 18)
stride = (w * 3 + 3) & ~3
rows, lit = [], 0
for y in range(h):
    r = b[off + (h - 1 - y) * stride: off + (h - 1 - y) * stride + w * 3]
    px = bytearray()
    for x in range(w):
        bl, g, rd = r[3 * x], r[3 * x + 1], r[3 * x + 2]
        lit += 1 if (bl or g or rd) else 0
        px += bytes((rd, g, bl))
    rows.append(b"\x00" + bytes(px))


def chunk(t, d):
    return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))


open(dst, "wb").write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
                      chunk(b"IDAT", zlib.compress(b"".join(rows))) + chunk(b"IEND", b""))
print("%s: %dx%d, %d non-black pixels" % (dst, w, h, lit))
