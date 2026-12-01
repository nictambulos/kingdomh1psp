"""Incremental rebuild of the pack's hand-written HLE sources (no ISO, no translation, no full compile).

1. copies the pack's src/*.c / *.h that differ into the work folder's build/hle,
2. compiles only the changed .c files and the .c files that include a changed header (psp-gcc, the same flags as
   ps2rc.convert: taken from ps2rc.convert.build + build/prepare.json),
3. links again with the exact link command of the last full build (work/logs/build.log), fixup + strip,
4. replaces DATA.PSP inside the existing EBOOT.PBP and copies it to the output folder, re-creating disc/KINGDOM.IMG.

Usage: python build_incremental.py [--all-hle] (prints each step and its time)."""
import glob
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import time

PS2RC = r"C:\PS2_Workspace\PS2RC"
PACK_SRC = r"C:\PS2_Workspace\packs\SLPS-25105_v1.01\SLPS-25105_v1.01\src"
WORK = os.path.join(os.environ["LOCALAPPDATA"], "PS2RC", "work")
B = os.path.join(WORK, "build")
OUT = r"C:\PS2_Workspace\Output\PS2RC_SLPS25105"
ISO = r"C:\KH\king.iso"
TC = os.path.join(PS2RC, "toolchain")
sys.path.insert(0, PS2RC)
from ps2rc.convert.build import makefile_flags  # noqa: E402

t00 = time.time()


def say(msg):
    print("[%6.1f s] %s" % (time.time() - t00, msg), flush=True)


def run(argv, what):
    env = dict(os.environ)
    env["PATH"] = os.path.join(TC, "bin") + os.pathsep + env["PATH"]
    if argv[0].startswith("psp-"):
        argv = [os.path.join(TC, "bin", argv[0] + ".exe")] + list(argv[1:])
    t = time.time()
    r = subprocess.run(argv, cwd=B, env=env, capture_output=True, text=True, shell=False)
    out = (r.stdout + r.stderr).strip()
    errs = [l for l in out.splitlines() if "error" in l.lower()]
    say("%s: rc %d, %.1f s%s" % (what, r.returncode, time.time() - t, (" - " + errs[0]) if errs else ""))
    if r.returncode:
        print(out[-3000:])
        sys.exit(1)
    return out


# 1. sources
changed_c, changed_h = [], []
for p in sorted(glob.glob(os.path.join(PACK_SRC, "*.c")) + glob.glob(os.path.join(PACK_SRC, "*.h"))):
    dst = os.path.join(B, "hle", os.path.basename(p))
    if not os.path.exists(dst):
        continue                                      # not a unit of this build (generated elsewhere)
    if open(p, "rb").read() != open(dst, "rb").read():
        shutil.copyfile(p, dst)
        (changed_c if p.endswith(".c") else changed_h).append(os.path.basename(p))
say("changed: %s" % (", ".join(changed_c + changed_h) or "nothing"))
units = set(changed_c)
hle_c = sorted(f for f in os.listdir(os.path.join(B, "hle")) if f.endswith(".c"))
if "--all-hle" in sys.argv:
    units |= set(hle_c)
for h in changed_h:
    pat = re.compile(r'#\s*include\s+"%s"' % re.escape(h))
    units |= {f for f in hle_c if pat.search(open(os.path.join(B, "hle", f), encoding="utf-8", errors="ignore").read())}
# a unit whose object is older than its source (an interrupted earlier build)
for f in hle_c:
    o = os.path.join(B, "obj", "hle", f[:-2] + ".o")
    if not os.path.exists(o) or os.path.getmtime(o) < os.path.getmtime(os.path.join(B, "hle", f)):
        units.add(f)

# 2. compile
cflags, hleflags, _libs, _mem, _src = makefile_flags(PS2RC)
hle_defs = json.load(open(os.path.join(B, "prepare.json")))["hle_defs"]
inc = ["hle/rt", "hle", "gen", ".", os.path.join(TC, "psp", "include"), os.path.join(TC, "psp", "sdk", "include")]
cf = ["-I" + i for i in inc] + list(cflags) + ["-D_PSP_FW_VERSION=600"]
extra = ["-ffunction-sections"] if os.path.exists(os.path.join(B, "order.ld")) else []
say("units to compile: %s" % (", ".join(sorted(units)) or "none"))
for i, f in enumerate(sorted(units)):
    run(["psp-gcc"] + cf + list(hleflags) + hle_defs + extra + ["-c", "hle/" + f, "-o", "obj/hle/%s.o" % f[:-2]],
        "compile %d/%d %s" % (i + 1, len(units), f))

for f in sorted(x for x in os.listdir(os.path.join(B, "gen")) if x.endswith(".c")):   # a generated unit edited by hand
    o = os.path.join(B, "obj", "gen", f[:-2] + ".o")
    if os.path.exists(o) and os.path.getmtime(o) < os.path.getmtime(os.path.join(B, "gen", f)):
        run(["psp-gcc"] + cf + extra + ["-w", "-c", "gen/" + f, "-o", "obj/gen/%s.o" % f[:-2]], "compile gen/" + f)

for f in sorted(x for x in os.listdir(os.path.join(B, "hle")) if x.endswith(".S")):   # hle_ctx.S, own imports
    o = os.path.join(B, "obj", "hle", f[:-2] + ".o")
    if not os.path.exists(o) or os.path.getmtime(o) < os.path.getmtime(os.path.join(B, "hle", f)):
        run(["psp-gcc"] + cf + ["-c", "hle/" + f, "-o", "obj/hle/%s.o" % f[:-2]], "assemble " + f)

# 3. link (the last full build's command line), fixup, strip
log = open(os.path.join(WORK, "logs", "build.log"), encoding="utf-8", errors="ignore").read().splitlines()
link = [l[2:] for l in log if l.startswith("$ psp-gcc") and "-o ps2rc.elf" in l][-1]
for f in ("ps2rc.elf", "ps2rc_strip.elf"):
    if os.path.exists(os.path.join(B, f)):
        os.remove(os.path.join(B, f))
import shlex  # noqa: E402
run(shlex.split(link, posix=False), "link")
run(["psp-fixup-imports", "ps2rc.elf"], "fixup")
run(["psp-strip", "ps2rc.elf", "-o", "ps2rc_strip.elf"], "strip")

# 4. EBOOT: the existing one with the new DATA.PSP
eb = os.path.join(WORK, "EBOOT.PBP")
d = open(eb, "rb").read()
offs = list(struct.unpack_from("<8I", d, 8))
strip = open(os.path.join(B, "ps2rc_strip.elf"), "rb").read()
head = d[:offs[6]]
psar = d[offs[7]:]
offs[7] = offs[6] + len(strip)
new = bytearray(head) + strip + psar
struct.pack_into("<8I", new, 8, *offs)
open(eb, "wb").write(new)
shutil.copyfile(eb, os.path.join(OUT, "EBOOT.PBP"))
say("EBOOT.PBP: %d bytes -> %s" % (len(new), OUT))
disc = os.path.join(OUT, "disc")
os.makedirs(disc, exist_ok=True)
img = os.path.join(disc, "KINGDOM.IMG")
if not os.path.exists(img):
    subprocess.run(["cmd", "/c", "mklink", "/H", img, ISO], capture_output=True)
say("disc/KINGDOM.IMG: %s" % ("ok" if os.path.exists(img) and os.path.getsize(img) == os.path.getsize(ISO) else "MISSING"))
say("done")
