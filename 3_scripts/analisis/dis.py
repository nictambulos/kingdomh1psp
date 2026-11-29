"""dis.py ELF START [COUNT] - disassemble guest code with PS2RC's decoder (run from the PS2RC checkout)."""
import struct
import sys

sys.path.insert(0, ".")
from ps2rc.r5900.decode import decode  # noqa: E402

elf = open(sys.argv[1], "rb").read()
start = int(sys.argv[2], 16)
count = int(sys.argv[3]) if len(sys.argv) > 3 else 64
phoff, = struct.unpack_from("<I", elf, 0x1C)
phnum, = struct.unpack_from("<H", elf, 0x2C)
seg = None
for i in range(phnum):
    typ, off, vaddr, _pa, filesz = struct.unpack_from("<IIIII", elf, phoff + 32 * i)
    if typ == 1 and vaddr <= start < vaddr + filesz:
        seg = (off, vaddr)
if not seg:
    raise SystemExit("address not in a PT_LOAD segment")
for k in range(count):
    pc = start + 4 * k
    w, = struct.unpack_from("<I", elf, seg[0] + pc - seg[1])
    ins = decode(w, pc)
    print("%08x  %08x  %s" % (pc, w, getattr(ins, "text", None) or ins))
    if getattr(ins, "mnem", "") == "jr" and k > 2:
        nxt, = struct.unpack_from("<I", elf, seg[0] + pc + 4 - seg[1])
        print("%08x  %08x  %s" % (pc + 4, nxt, decode(nxt, pc + 4)))
        break
