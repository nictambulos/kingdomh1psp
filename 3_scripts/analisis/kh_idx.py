"""kh_idx.py ISO [name ...] - Kingdom Hearts (SLPS-25105) KINGDOM.IDX: name hash and file lookup.

KINGDOM.IDX (57 344 bytes at ISO lsn 2428) = 3584 entries of 16 bytes, sorted by hash:
    u32 hash | u32 flags (bit 0) | u32 lsn (relative: physical lsn = lsn + 282) | u32 size in bytes
Hash (the game's fn_0011ff40): h = 0; for each byte c (signed): h = (h << 1) ^ ((c << 16) % 0x11021)  (C int %).
Prints, for every name given: hash, entry, physical lsn and size.
"""
import struct
import sys

IDX_LSN, IDX_SIZE, LSN_BASE = 2428, 57344, 282


def kh_hash(name):
    h = 0
    for ch in name.encode("ascii"):
        c = ch - 256 if ch >= 128 else ch
        v = c << 16
        r = abs(v) % 0x11021
        if v < 0:
            r = -r                                   # C remainder: the sign of the dividend
        h = ((h << 1) ^ r) & 0xFFFFFFFF
    return h


def read_index(iso):
    with open(iso, "rb") as f:
        f.seek(IDX_LSN * 2048)
        raw = f.read(IDX_SIZE)
    return [struct.unpack_from("<4I", raw, 16 * i) for i in range(IDX_SIZE // 16)]


def lookup(index, name):
    h = kh_hash(name)
    for e in index:
        if e[0] == h and (e[2] or e[3]):
            return {"name": name, "hash": h, "flags": e[1], "lsn": e[2] + LSN_BASE, "size": e[3]}
    return None


if __name__ == "__main__":
    idx = read_index(sys.argv[1])
    for n in sys.argv[2:]:
        r = lookup(idx, n)
        print("%-16s hash %08x -> %s" % (n, kh_hash(n), "lsn %(lsn)d size %(size)d flags %(flags)d" % r if r else
                                           "not in KINGDOM.IDX"))
