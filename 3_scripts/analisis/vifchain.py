"""vifchain.py - parse a VIF1 DMA source chain of the game ELF (tags + VIF codes, with or without the tag words, TTE).
Usage: python vifchain.py SLPS_251.05 26f370 1   (address in hex; last argument 1 = the tags' upper words are VIF codes)
Prints every tag and VIF command with its stream offset; a clean chain ends exactly at the end of the stream."""
import struct
import sys

elf = open(sys.argv[1], "rb").read()
chain = int(sys.argv[2], 16)
tte = int(sys.argv[3])
phoff, = struct.unpack_from("<I", elf, 28)
phentsize, phnum = struct.unpack_from("<HH", elf, 42)
segs = []
for k in range(phnum):
    ptype, off, vaddr, paddr, filesz = struct.unpack_from("<IIIII", elf, phoff + k * phentsize)
    if ptype == 1:
        segs.append((vaddr, off, filesz))


def rd(a, n):
    for v, o, f in segs:
        if v <= a and a + n <= v + f:
            return elf[o + a - v:o + a - v + n]
    return bytes(n)


stream = bytearray()
cur = chain
asr = []
for _ in range(4096):
    t = rd(cur, 16)
    lo, = struct.unpack_from("<Q", t, 0)
    n, tid, addr = lo & 0xFFFF, (lo >> 28) & 7, (lo >> 32) & 0x7FFFFFF0
    print("tag %08x id %d qwc %d addr %08x upper %08x %08x  (stream +%d)" % ((cur, tid, n, addr) + struct.unpack_from("<II", t, 8) + (len(stream),)))
    if tte:
        stream += t[8:16]
    end = False
    if tid == 0: data, end = addr, True
    elif tid == 1: data = cur + 16; cur = data + 16 * n
    elif tid == 2: data = cur + 16; cur = addr
    elif tid in (3, 4): data = addr; cur += 16
    elif tid == 5: data = cur + 16; asr.append(data + 16 * n); cur = addr
    elif tid == 6:
        data = cur + 16
        if asr: cur = asr.pop()
        else: end = True
    else: data, end = cur + 16, True
    stream += rd(data, 16 * n)
    if end:
        break

cl = wl = 1
k = 0
L = len(stream)
while k + 4 <= L:
    code, = struct.unpack_from("<I", stream, k)
    cmd, num, imm = (code >> 24) & 0x7F, (code >> 16) & 0xFF, code & 0xFFFF
    at = k
    k += 4
    size = 0
    name = "?%02x" % cmd
    if cmd == 0: name = "NOP"
    elif cmd == 1:
        name = "STCYCL"; cl, wl = imm & 0xFF, (imm >> 8) & 0xFF
        if not wl: wl = cl or 1
        if not cl: cl = wl
    elif cmd == 2: name = "OFFSET"
    elif cmd == 3: name = "BASE"
    elif cmd == 4: name = "ITOP"
    elif cmd == 5: name = "STMOD"
    elif cmd == 6: name = "MSKPATH3"
    elif cmd == 7: name = "MARK"
    elif cmd in (0x10, 0x11, 0x13): name = "FLUSH*"
    elif cmd in (0x14, 0x15): name = "MSCAL"
    elif cmd == 0x17: name = "MSCNT"
    elif cmd == 0x20: name, size = "STMASK", 4
    elif cmd in (0x30, 0x31): name, size = "STROW/COL", 16
    elif cmd == 0x4A: name, size = "MPG", (num or 256) * 8
    elif cmd in (0x50, 0x51): name, size = "DIRECT", 16 * (imm or 65536)
    elif cmd >= 0x60:
        vn, vl = (cmd >> 2) & 3, cmd & 3
        nn = num or 256
        eb, comps = 32 >> vl, vn + 1
        if vn == 3 and vl == 3: eb, comps = 16, 1
        m = cl * (nn // wl) + min(nn % wl, cl) if cl < wl else nn
        size = ((eb * comps * m + 31) // 32) * 4
        name = "UNPACK V%d-%d%s n%d" % (vn + 1, 32 >> vl, " m" if cmd & 0x10 else "", nn)
    print("+%6d %08x %s%s" % (at, code, name, (" (%d bytes)" % size) if size else ""))
    k += size
print("stream %d bytes, parse ends at %d" % (L, k))
