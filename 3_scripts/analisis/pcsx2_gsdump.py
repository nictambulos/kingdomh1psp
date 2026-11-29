"""Parse a PCSX2 GS dump (decompressed .gs): write the initial GS memory (ref_vram.bin) and print the register stream
in the same shape as the port's FT trace. Usage: python gsdump.py ref.gs [maxlines]"""
import struct
import sys

d = open(sys.argv[1], "rb").read()
maxl = int(sys.argv[2]) if len(sys.argv) > 2 else 4000
_, hs = struct.unpack_from("<II", d, 0)
ver, ssize = struct.unpack_from("<II", d, 8)
st = 8 + hs
VM_OFF = st + 372
open("ref_vram.bin", "wb").write(d[VM_OFF:VM_OFF + 4 * 1024 * 1024])
p = st + ssize + 8192
out = []


def log(s):
    if len(out) < maxl:
        out.append(s)


reg = {}
ctx = [dict(), dict()]
prim = 0
vq = []
rgbaq = (0, 1.0)
stq = (0.0, 0.0)
uv = (0, 0)
stats = {}


def name(r):
    return {0x06: "TEX0_1", 0x07: "TEX0_2", 0x4C: "FRAME_1", 0x4D: "FRAME_2"}.get(r)


def vertex(x, y, z, kick):
    global vq
    vq.append(dict(x=x / 16.0, y=y / 16.0, z=z, c=rgbaq[0], q=rgbaq[1], s=stq[0], t=stq[1], u=uv[0] / 16.0, v=uv[1] / 16.0))
    pt = prim & 7
    need = {0: 1, 1: 2, 2: 2, 3: 3, 4: 3, 5: 3, 6: 2}.get(pt, 1)
    if len(vq) >= need:
        if kick:
            draw(pt, vq[-need:])
        if pt in (2,):
            vq = vq[-1:]
        elif pt == 4:
            vq = vq[-2:]
        elif pt == 5:
            vq = [vq[0], vq[-1]]
        else:
            vq = []


def draw(pt, vs):
    k = ctx[(prim >> 9) & 1]
    fr = k.get(0x4C, 0)
    fbp = (fr & 0x1FF) * 32
    tex0 = k.get(0x06, 0)
    tx = (prim >> 4) & 1
    tbp = tex0 & 0x3FFF
    key = (fbp, tx and tbp, tx and (tex0 >> 20) & 63)
    stats[key] = stats.get(key, 0) + 1
    if True:
        xo = k.get(0x18, 0)
        ox, oy = (xo & 0xFFFF) / 16.0, ((xo >> 32) & 0xFFFF) / 16.0
        log("XYOFF %x,%x SCI %x " % (xo & 0xFFFF, (xo >> 32) & 0xFFFF, k.get(0x40, 0)) + "PRIM %03x fbp %u fbw %u fpsm %02x fbmsk %08x TEX0 %016x CLAMP %x TEX1 %x ALPHA %x TEST %x ZBUF %x" % (
            prim & 0x7FF, fbp, (fr >> 16) & 63, (fr >> 24) & 63, fr >> 32, tex0, k.get(0x08, 0), k.get(0x14, 0),
            k.get(0x42, 0), k.get(0x47, 0), k.get(0x4E, 0)))
        for j, v in enumerate(vs):
            log("  v%d xy %.2f,%.2f z %08x c %08x uv %.2f,%.2f stq %g %g %g" % (j, v["x"] - ox, v["y"] - oy, v["z"], v["c"],
                                                                         v["u"], v["v"], v["s"], v["t"], v["q"]))


def f32(u):
    return struct.unpack("<f", struct.pack("<I", u & 0xFFFFFFFF))[0]


def write(r, v):
    global prim, vq, rgbaq, stq, uv
    if r == 0x00:
        prim = v; vq = []
    elif r == 0x01:
        rgbaq = (v & 0xFFFFFFFF, f32(v >> 32))
    elif r == 0x02:
        stq = (f32(v), f32(v >> 32))
    elif r == 0x03:
        uv = (v & 0x3FFF, (v >> 16) & 0x3FFF)
    elif r in (0x04, 0x05, 0x0C, 0x0D):
        z = (v >> 32) & (0xFFFFFF if r in (0x04, 0x0C) else 0xFFFFFFFF)
        vertex(v & 0xFFFF, (v >> 16) & 0xFFFF, z, r in (0x04, 0x05))
    elif r in (0x06, 0x07):
        ctx[r - 6][0x06] = v
        log("TEX0_%u %016x tbp %u tbw %u psm %02x cbp %u cpsm %u csm %u csa %u cld %u" % (
            r - 6, v, v & 0x3FFF, (v >> 14) & 63, (v >> 20) & 63, (v >> 37) & 0x3FFF, (v >> 51) & 15, (v >> 55) & 1,
            (v >> 56) & 31, (v >> 61) & 7))
    elif r in (0x16, 0x17):
        m = 0xFFFFFFE003F00000
        t = ctx[r - 0x16].get(0x06, 0)
        ctx[r - 0x16][0x06] = (t & ~m) | (v & m)
        log("TEX2_%u %016x" % (r - 0x16, v))
    elif r in (0x08, 0x09, 0x14, 0x15, 0x18, 0x19, 0x40, 0x41, 0x42, 0x43, 0x47, 0x48, 0x4C, 0x4D, 0x4E, 0x4F):
        base = {0x08: 0x08, 0x09: 0x08, 0x14: 0x14, 0x15: 0x14, 0x18: 0x18, 0x19: 0x18, 0x40: 0x40, 0x41: 0x40,
                0x42: 0x42, 0x43: 0x42, 0x47: 0x47, 0x48: 0x47, 0x4C: 0x4C, 0x4D: 0x4C, 0x4E: 0x4E, 0x4F: 0x4E}[r]
        ctx[r - base][base] = v
    elif r == 0x50:
        reg["bbuf"] = v
    elif r == 0x51:
        reg["pos"] = v
    elif r == 0x52:
        reg["trx"] = v
    elif r == 0x53:
        log("XFER dir %u BITBLTBUF %016x TRXPOS %x TRXREG %x" % (v & 3, reg.get("bbuf", 0), reg.get("pos", 0), reg.get("trx", 0)))
    elif r == 0x3B:
        reg["texa"] = v
        log("TEXA %x" % v)
    elif r == 0x1C:
        log("TEXCLUT %x" % v)


def packed(r, a, b):
    if r == 0x0:
        write(0x00, a & 0x7FF)
    elif r == 0x1:
        write(0x01, (a & 0xFF) | ((a >> 32) & 0xFF) << 8 | (b & 0xFF) << 16 | ((b >> 32) & 0xFF) << 24 | (rgbaq_q() << 32))
    elif r == 0x2:
        global last_q
        last_q = b & 0xFFFFFFFF
        write(0x02, a)
    elif r == 0x3:
        write(0x03, (a & 0x3FFF) | ((a >> 32) & 0x3FFF) << 16)
    elif r == 0x4:
        adc = (b >> 47) & 1
        write(0x0C if adc else 0x04, (a & 0xFFFF) | ((a >> 32) & 0xFFFF) << 16 | ((b >> 4) & 0xFFFFFF) << 32)
    elif r == 0x5:
        adc = (b >> 47) & 1
        write(0x0D if adc else 0x05, (a & 0xFFFF) | ((a >> 32) & 0xFFFF) << 16 | (b & 0xFFFFFFFF) << 32)
    elif r == 0xE:
        write(b & 0xFF, a)
    elif r == 0xF:
        pass
    else:
        write(r, a)


last_q = 0x3F800000


def rgbaq_q():
    return last_q


def gif(data):
    i = 0
    n = len(data)
    while i + 16 <= n:
        lo, hi = struct.unpack_from("<QQ", data, i)
        i += 16
        nloop = lo & 0x7FFF
        pre = (lo >> 46) & 1
        pr = (lo >> 47) & 0x7FF
        flg = (lo >> 58) & 3
        nreg = (lo >> 60) & 15 or 16
        regs = [(hi >> (4 * j)) & 15 for j in range(nreg)]
        if pre and flg != 2:
            write(0x00, pr)
        if flg == 0:
            for _ in range(nloop):
                for r in regs:
                    if i + 16 > n:
                        return
                    a, b = struct.unpack_from("<QQ", data, i)
                    i += 16
                    packed(r, a, b)
        elif flg == 1:
            tot = nloop * nreg
            for j in range(tot):
                if i + 8 > n:
                    return
                (v,) = struct.unpack_from("<Q", data, i)
                i += 8
                if regs[j % nreg] != 0xF:
                    write(regs[j % nreg], v)
            if tot & 1:
                i += 8
        else:
            i += nloop * 16


frames = 0
while p < len(d):
    t = d[p]
    p += 1
    if t == 0:
        path = d[p]
        (size,) = struct.unpack_from("<I", d, p + 1)
        p += 5
        gif(d[p:p + size])
        p += size
    elif t == 1:
        p += 1
        frames += 1
        log("VSYNC %d" % frames)
    elif t == 2:
        p += 4
    elif t == 3:
        p += 8192
    else:
        print("unknown packet", t, "at", p)
        break
print("\n".join(out))
print("== draws per (FRAME bp, tbp, psm):")
for k, v in sorted(stats.items(), key=lambda kv: -kv[1])[:40]:
    print(v, k)
