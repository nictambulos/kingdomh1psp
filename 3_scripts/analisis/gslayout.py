"""Offline check of GS PSMT8 / PSMT4 layouts against a GS memory dump: decode a texture with candidate in-block
orders and score how coherent it is (mean absolute difference of neighbouring indices; lower = more image-like).
Usage: python gslayout.py gs_mem.bin TBP TBW PSM(8|4) W H"""
import sys
import struct

mem = open(sys.argv[1], "rb").read()
tbp, tbw, psm, W, H = (int(a) for a in sys.argv[2:7])

block32 = [[0, 1, 4, 5, 16, 17, 20, 21], [2, 3, 6, 7, 18, 19, 22, 23], [8, 9, 12, 13, 24, 25, 28, 29],
           [10, 11, 14, 15, 26, 27, 30, 31]]
block4 = [[0, 2, 8, 10], [1, 3, 9, 11], [4, 6, 12, 14], [5, 7, 13, 15], [16, 18, 24, 26], [17, 19, 25, 27],
          [20, 22, 28, 30], [21, 23, 29, 31]]
c0 = [[0, 4, 16, 20, 32, 36, 48, 52, 2, 6, 18, 22, 34, 38, 50, 54], [8, 12, 24, 28, 40, 44, 56, 60, 10, 14, 26, 30, 42, 46, 58, 62],
      [33, 37, 49, 53, 1, 5, 17, 21, 35, 39, 51, 55, 3, 7, 19, 23], [41, 45, 57, 61, 9, 13, 25, 29, 43, 47, 59, 63, 11, 15, 27, 31]]
c1 = [[96, 100, 112, 116, 64, 68, 80, 84, 98, 102, 114, 118, 66, 70, 82, 86],
      [104, 108, 120, 124, 72, 76, 88, 92, 106, 110, 122, 126, 74, 78, 90, 94],
      [65, 69, 81, 85, 97, 101, 113, 117, 67, 71, 83, 87, 99, 103, 115, 119],
      [73, 77, 89, 93, 105, 109, 121, 125, 75, 79, 91, 95, 107, 111, 123, 127]]
col8 = c0 + c1 + [[v + 128 for v in r] for r in c0] + [[v + 128 for v in r] for r in c1]
d0 = [[0, 8, 32, 40, 64, 72, 96, 104, 2, 10, 34, 42, 66, 74, 98, 106, 4, 12, 36, 44, 68, 76, 100, 108, 6, 14, 38, 46, 70, 78, 102, 110],
      [16, 24, 48, 56, 80, 88, 112, 120, 18, 26, 50, 58, 82, 90, 114, 122, 20, 28, 52, 60, 84, 92, 116, 124, 22, 30, 54, 62, 86, 94, 118, 126],
      [65, 73, 97, 105, 1, 9, 33, 41, 67, 75, 99, 107, 3, 11, 35, 43, 69, 77, 101, 109, 5, 13, 37, 45, 71, 79, 103, 111, 7, 15, 39, 47],
      [81, 89, 113, 121, 17, 25, 49, 57, 83, 91, 115, 123, 19, 27, 51, 59, 85, 93, 117, 125, 21, 29, 53, 61, 87, 95, 119, 127, 23, 31, 55, 63]]
d1 = [[192, 200, 224, 232, 128, 136, 160, 168, 194, 202, 226, 234, 130, 138, 162, 170, 196, 204, 228, 236, 132, 140, 164, 172, 198, 206, 230, 238, 134, 142, 166, 174],
      [208, 216, 240, 248, 144, 152, 176, 184, 210, 218, 242, 250, 146, 154, 178, 186, 212, 220, 244, 252, 148, 156, 180, 188, 214, 222, 246, 254, 150, 158, 182, 190],
      [129, 137, 161, 169, 193, 201, 225, 233, 131, 139, 163, 171, 195, 203, 227, 235, 133, 141, 165, 173, 197, 205, 229, 237, 135, 143, 167, 175, 199, 207, 231, 239],
      [145, 153, 177, 185, 209, 217, 241, 249, 147, 155, 179, 187, 211, 219, 243, 251, 149, 157, 181, 189, 213, 221, 245, 253, 151, 159, 183, 191, 215, 223, 247, 255]]
col4 = d0 + d1 + [[v + 256 for v in r] for r in d0] + [[v + 256 for v in r] for r in d1]


def t8(order):
    pw = max(1, (tbw + 1) >> 1)
    out = []
    for y in range(H):
        row = []
        for x in range(W):
            page = (x >> 7) + (y >> 6) * pw
            blk = block32[(y >> 4) & 3][(x >> 4) & 7]
            inb = col8[y & 15][x & 15] if order == "gs" else (y & 15) * 16 + (x & 15) if order == "linear" else \
                col8[x & 15][y & 15] if order == "transposed" else col8[y & 15][(x & 15) ^ 8]
            a = (tbp * 256 + page * 8192 + blk * 256 + inb) & (len(mem) - 1)
            row.append(mem[a])
        out.append(row)
    return out


def t4(order):
    pw = max(1, (tbw + 1) >> 1)
    out = []
    for y in range(H):
        row = []
        for x in range(W):
            page = (x >> 7) + (y >> 7) * pw
            blk = block4[(y >> 4) & 7][(x >> 5) & 3]
            inb = col4[y & 15][x & 31] if order == "gs" else (y & 15) * 32 + (x & 31)
            n = (tbp * 512 + page * 16384 + blk * 512 + inb) & (len(mem) * 2 - 1)
            row.append((mem[n >> 1] >> ((n & 1) * 4)) & 15)
        out.append(row)
    return out


def score(img):
    h = sum(abs(r[x] - r[x + 1]) for r in img for x in range(len(r) - 1)) / max(1, sum(len(r) - 1 for r in img))
    v = sum(abs(img[y][x] - img[y + 1][x]) for y in range(len(img) - 1) for x in range(len(img[0]))) / max(1, (len(img) - 1) * len(img[0]))
    zeros = sum(1 for r in img for p in r if p == 0) / (len(img) * len(img[0]))
    return h, v, zeros


orders = ("gs", "linear", "transposed", "xswap") if psm == 8 else ("gs", "linear")
for o in orders:
    img = t8(o) if psm == 8 else t4(o)
    h, v, z = score(img)
    print("%-10s horiz %.2f vert %.2f zeros %.2f" % (o, h, v, z))
