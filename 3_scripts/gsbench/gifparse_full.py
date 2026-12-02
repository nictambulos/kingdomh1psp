"""Stateful GIF stream parser for PCSX2 GS dumps (.gs, decompressed) and the port's recordings (.khgs).
python gifparse.py FILE [--frame N] [--match TEXT] [--max N]
Prints, for frame N (VSync count, default 2): every draw as a header line + vertices (screen = XYZ - XYOFFSET),
then a histogram of draws per (FRAME bp, tbp, psm)."""
import struct
import sys
from collections import Counter

args = sys.argv[1:]
fn = args[0]
frame_want = int(args[args.index("--frame") + 1]) if "--frame" in args else 2
match = args[args.index("--match") + 1] if "--match" in args else None
maxl = int(args[args.index("--max") + 1]) if "--max" in args else 400

d = open(fn, "rb").read()
packets = []                                        # (kind, data) kind 0 = GIF, 1 = vsync
if d[:4] == b"KHGS":
    p = 8 + 4 * 1024 * 1024
    while p < len(d):
        t = d[p]; p += 1
        if t == 1:
            packets.append((1, None)); continue
        (n,) = struct.unpack_from("<I", d, p); p += 4
        packets.append((0, d[p:p + n])); p += n
else:
    _, hs = struct.unpack_from("<II", d, 0)
    (ss,) = struct.unpack_from("<I", d, 12)
    p = 8 + hs + ss + 8192
    while p < len(d):
        t = d[p]; p += 1
        if t == 0:
            (n,) = struct.unpack_from("<I", d, p + 1); p += 5
            packets.append((0, d[p:p + n])); p += n
        elif t == 1:
            p += 1; packets.append((1, None))
        elif t == 2:
            p += 4
        elif t == 3:
            p += 8192
        else:
            raise SystemExit("bad packet %d" % t)


def f32(u):
    return struct.unpack("<f", struct.pack("<I", u & 0xFFFFFFFF))[0]


class GS:
    def __init__(self):
        self.ctx = [dict(), dict()]
        self.prim = 0
        self.vq = []
        self.rgba = 0
        self.q = 1.0
        self.st = (0.0, 0.0)
        self.uv = (0, 0)
        self.frame = 1
        self.hist = Counter()
        self.lines = 0
        # GIF parser state (persists across packets)
        self.active = False
        self.flg = self.nreg = self.nloop = self.l = self.r = 0
        self.regs = 0
        self.pending = b""
        self.bbuf = self.trxpos = self.trxreg = 0
        self.ups = Counter()
        self.tex13824 = Counter()

    def out(self, s):
        if self.frame == frame_want and self.lines < maxl and (match is None or match in s):
            print(s)
            self.lines += 1

    def draw(self, pt, vs):
        k = self.ctx[(self.prim >> 9) & 1]
        fr = k.get(0x4C, 0)
        fbp = (fr & 0x1FF) * 32
        tex0 = k.get(0x06, 0)
        tx = (self.prim >> 4) & 1
        if self.frame == frame_want:
            self.hist[(fbp, (tex0 & 0x3FFF) if tx else 0, ((tex0 >> 20) & 63) if tx else 0)] += 1
        xo = k.get(0x18, 0)
        ox, oy = (xo & 0xFFFF) / 16.0, ((xo >> 32) & 0xFFFF) / 16.0
        h = ("FRAME %x SCISSOR %x FBA %x TEX1 %x | " % (fr, k.get(0x40,0), k.get(0x4A,0), k.get(0x14,0))) + "PRIM %03x fbp %u fbw %u TEX0 %016x CLAMP %x ALPHA %x TEST %x ZBUF %x" % (
            self.prim & 0x7FF, fbp, (fr >> 16) & 63, tex0 if tx else 0, k.get(0x08, 0), k.get(0x42, 0),
            k.get(0x47, 0), k.get(0x4E, 0))
        if self.frame == frame_want and self.lines < maxl and (match is None or match in h):
            print(h)
            for j, v in enumerate(vs):
                print("  v%d xy %.1f,%.1f z %x c %08x uv %.1f,%.1f stq %.4g %.4g %.4g" % (
                    j, v[0] / 16.0 - ox, v[1] / 16.0 - oy, v[2], v[3], v[6] / 16.0, v[7] / 16.0, v[4], v[5], v[8]))
            self.lines += 1

    def vertex(self, x, y, z, kick):
        self.vq.append((x, y, z, self.rgba, self.st[0], self.st[1], self.uv[0], self.uv[1], self.q))
        pt = self.prim & 7
        need = {0: 1, 1: 2, 2: 2, 3: 3, 4: 3, 5: 3, 6: 2}.get(pt, 1)
        if len(self.vq) >= need:
            if kick:
                self.draw(pt, self.vq[-need:])
            if pt == 2:
                self.vq = self.vq[-1:]
            elif pt == 4:
                self.vq = self.vq[-2:]
            elif pt == 5:
                self.vq = [self.vq[0], self.vq[-1]]
            else:
                self.vq = []

    def write(self, r, v):
        if r == 0x00:
            self.prim = v & 0x7FF; self.vq = []
        elif r == 0x01:
            self.rgba = v & 0xFFFFFFFF; self.q = f32(v >> 32)
        elif r == 0x02:
            self.st = (f32(v), f32(v >> 32))
        elif r == 0x03:
            self.uv = (v & 0x3FFF, (v >> 16) & 0x3FFF)
        elif r in (0x04, 0x05, 0x0C, 0x0D):
            z = (v >> 32) & (0xFFFFFF if r in (0x04, 0x0C) else 0xFFFFFFFF)
            self.vertex(v & 0xFFFF, (v >> 16) & 0xFFFF, z, r in (0x04, 0x05))
        elif r == 0x50:
            self.bbuf = v
        elif r == 0x51:
            self.trxpos = v
        elif r == 0x52:
            self.trxreg = v
        elif r == 0x53:
            if self.frame == frame_want:
                b = self.bbuf
                self.ups[(b >> 32) & 0x3FFF, (b >> 56) & 63, self.trxreg & 0xFFF, (self.trxreg >> 32) & 0xFFF] += 1
        elif r in (0x06, 0x07):
            self.ctx[r - 6][0x06] = v
            if self.frame == frame_want and (v & 0x3FFF) == 13824:
                self.tex13824[v & 0x1FFFFFFFFFFFFFFF] += 1
        elif r in (0x16, 0x17):
            m = 0xFFFFFFE003F00000
            t = self.ctx[r - 0x16].get(0x06, 0)
            self.ctx[r - 0x16][0x06] = (t & ~m) | (v & m)
        else:
            for base in (0x08, 0x14, 0x18, 0x40, 0x42, 0x47, 0x4C, 0x4E):
                if r in (base, base + 1):
                    self.ctx[r - base][base] = v

    def packed(self, r, a, b):
        if r == 0x1:
            self.write(0x01, (a & 0xFF) | ((a >> 32) & 0xFF) << 8 | (b & 0xFF) << 16 | ((b >> 32) & 0xFF) << 24)
        elif r == 0x2:
            self.st = (f32(a), f32(a >> 32)); self.q = f32(b)
        elif r == 0x3:
            self.uv = (a & 0x3FFF, (a >> 32) & 0x3FFF)
        elif r == 0x4:
            self.write(0x0C if (b >> 47) & 1 else 0x04, (a & 0xFFFF) | ((a >> 32) & 0xFFFF) << 16 | ((b >> 4) & 0xFFFFFF) << 32)
        elif r == 0x5:
            self.write(0x0D if (b >> 47) & 1 else 0x05, (a & 0xFFFF) | ((a >> 32) & 0xFFFF) << 16 | (b & 0xFFFFFFFF) << 32)
        elif r == 0xE:
            self.write(b & 0xFF, a)
        elif r in (0xA, 0xF):
            pass
        else:
            self.write(r, a)

    def feed(self, data):
        data = self.pending + data
        nq = len(data) // 16
        self.pending = data[nq * 16:]
        i = 0
        while i < nq:
            lo, hi = struct.unpack_from("<QQ", data, i * 16)
            if not self.active:
                self.nloop = lo & 0x7FFF
                self.flg = (lo >> 58) & 3
                self.nreg = (lo >> 60) & 15 or 16
                self.regs = hi
                self.l = self.r = 0
                if (lo >> 46) & 1 and self.flg == 0:
                    self.write(0x00, (lo >> 47) & 0x7FF)
                self.active = self.nloop != 0
                i += 1
                continue
            if self.flg == 0:
                self.packed((self.regs >> (4 * self.r)) & 15, lo, hi)
                i += 1
                self.r += 1
                if self.r == self.nreg:
                    self.r = 0; self.l += 1
                    if self.l == self.nloop:
                        self.active = False
            elif self.flg == 1:
                n = self.nloop * self.nreg
                for v in (lo, hi):
                    if not self.active:
                        break
                    k = self.l * self.nreg + self.r
                    reg = (self.regs >> (4 * self.r)) & 15
                    if reg not in (0xE, 0xF):
                        self.write(reg, v)
                    self.r += 1
                    if self.r == self.nreg:
                        self.r = 0; self.l += 1
                    if k + 1 == n:
                        self.active = False
                i += 1
            else:
                take = min(nq - i, self.nloop - self.l)
                self.l += take
                i += take
                if self.l == self.nloop:
                    self.active = False


g = GS()
for kind, data in packets:
    if kind == 1:
        g.frame += 1
        if g.frame > frame_want:
            break
    else:
        g.feed(data)
print("== uploads (dbp, dpsm, w, h):")
for k, v in g.ups.most_common(12):
    print(v, k)
print("== TEX0 at 13824:")
for k, v in g.tex13824.most_common(8):
    t = k
    print(v, "tbw %d psm %02x %dx%d cbp %d cld %d" % ((t >> 14) & 63, (t >> 20) & 63, 1 << ((t >> 26) & 15), 1 << ((t >> 30) & 15), (t >> 37) & 0x3FFF, (t >> 61) & 7))
print("== draws in frame %d per (FRAME bp, tbp, psm):" % frame_want)
for k, v in g.hist.most_common(25):
    print(v, k)
