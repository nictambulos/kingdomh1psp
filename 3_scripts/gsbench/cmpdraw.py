import sys
def blocks(fn, tbp):
    out=[]; cur=None
    for l in open(fn):
        if l.startswith("PRIM"):
            t=int(l.split("TEX0 ")[1].split()[0],16)&0x3FFF
            cur=[l.strip()] if t==tbp else None
            if cur is not None: out.append(cur)
        elif l.startswith("  v") and cur is not None: cur.append(l.strip())
        elif not l.startswith("  "): cur=None
    return out
tbp=int(sys.argv[3]); a=blocks(sys.argv[1],tbp); b=blocks(sys.argv[2],tbp)
print(len(a),len(b)); nd=0
for i,(x,y) in enumerate(zip(a,b)):
    if x!=y:
        nd+=1
        if nd<=3:
            print("--- draw",i); print("REF ","\n     ".join(x[:6])); print("PORT","\n     ".join(y[:6]))
print("diff draws",nd)
