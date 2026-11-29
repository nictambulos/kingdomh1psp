"""Metrowerks CodeWarrior static code overlays ('MWo3' overlay files of PS2 programs).

Layout (0x40-byte header, loaded together with the payload at load_addr):
  0x00 'MWo3' | 0x04 u32 id (1-based overlay slot) | 0x08 u32 load address | 0x0C u32 text size | 0x10 u32 data size
  0x14 u32 bss size | 0x18 u32 ctor table start | 0x1C u32 ctor table end | 0x20 char name[32]
File size = 0x40 + text + data; memory size = 0x40 + text + data + bss (== ELF overlay-slot memsz).
"""
import struct
from dataclasses import dataclass

HEADER_SIZE = 0x40
MAGIC = b"MWo3"


class OverlayError(Exception):
    pass


@dataclass
class Overlay:
    path: str
    id: int
    load_addr: int
    text_size: int
    data_size: int
    bss_size: int
    ctor_start: int
    ctor_end: int
    name: str
    raw: bytes      # file bytes (header + text + data); mapped at load_addr
    header_size: int = HEADER_SIZE   # 0 for a raw overlay (scheme "raw": no header, code from load_addr)

    @property
    def memsz(self):
        return self.header_size + self.text_size + self.data_size + self.bss_size

    @property
    def text_addr(self):
        return self.load_addr + self.header_size

    def memory(self):
        """Bytes of the overlay window after loading (bss zero-filled)."""
        return self.raw + bytes(self.bss_size)


def load_raw_overlay(path, ov_id, load_addr):
    """A raw code overlay (pack [overlays] scheme "raw", e.g. Kingdom Hearts' *.x): position-dependent code and data
    with no header, loaded by the game at a fixed address. The whole file is the code range function discovery
    starts from; the pack gives the id (its 1-based position in overlays.files) and the load address."""
    raw = open(path, "rb").read()
    name = path.replace("\\", "/").rsplit("/", 1)[-1]
    text = len(raw) & ~3                      # whole instruction words only (a file may end in a partial word)
    pad = (-len(raw)) & 15                    # memory zero-filled to a 16-byte boundary, like a bss
    return Overlay(path, ov_id, load_addr, text, len(raw) - text, pad, load_addr, load_addr, name, raw,
                   header_size=0)


def load_overlay(path):
    raw = open(path, "rb").read()
    if len(raw) < HEADER_SIZE or raw[:4] != MAGIC:
        raise OverlayError("%s: not an MWo3 overlay" % path)
    ov_id, load, text, data, bss, c0, c1 = struct.unpack_from("<7I", raw, 4)
    name = raw[0x20:0x40].split(b"\0", 1)[0].decode("ascii", "replace")
    if len(raw) != HEADER_SIZE + text + data:
        raise OverlayError("%s: size %d != header+text+data %d" % (path, len(raw), HEADER_SIZE + text + data))
    return Overlay(path, ov_id, load, text, data, bss, c0, c1, name, raw)
