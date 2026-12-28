import sys,re,glob,collections
def tot(p):
    t=collections.OrderedDict(); cur=None
    for l in open(p):
        m=re.match(r"=== (\S+) slot (\d+) kind (\d+): (\d+) frames",l)
        if m: cur=(m.group(2),m.group(3)); t[cur]={"frames":int(m.group(4))}; continue
        m=re.match(r"-- (.+?): (\d+) frames",l)
        if m and cur: t[cur].setdefault(m.group(1).split(" joint ")[0] if "item-hold" in m.group(1) or "shield" in m.group(1) else m.group(1),int(m.group(2)))
    return t
keys=["TopN depth (z) differs > 0.01","TopN rotation differs > 1 deg","TopN scale differs > 0.005","body joint rotation off > 3 deg","body joint translation off > 0.05","body joint scale off > 0.01"]
for d in sorted(glob.glob("out/Game_*")):
    a=tot(d+"/an4.log"); b=tot(d+"/an4.before.log") if glob.glob(d+"/an4.before.log") else None
    for k,v in a.items():
        row=" ".join(("%5d"%v.get(x,0))+(("(%5d)"%b[k].get(x,0)) if b and k in b else "") for x in keys)
        print(d[-15:],"slot",k[0],"kind %2s"%k[1],"%6d"%v["frames"],row)
