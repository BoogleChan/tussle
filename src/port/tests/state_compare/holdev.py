# holdev.py: around every change of the hand's part-pose slot (slot 1, x11) in the game, does the
# preview's hand match? by (held before, held after, action changed, item before, item after)
import glob, json, numpy as np, collections, sys
from lib import *
res=collections.defaultdict(lambda: collections.Counter()); ex={}
for d in sorted(glob.glob("out/Game_*")):
    M=meta(d); N={}
    for l in open(d+"/native.jsonl"):
        j=json.loads(l)
        for x in j["ft"]:
            if "pa" in x: N[(j["f"],x["s"],x["fol"])]=(x["pa"][1][1], x["item"]!=0, x["a"])
    for (s,fol),m in M.items():
        try: z=dict(np.load(d+"/ft_%d_%d.npz"%(s,fol))); a=dict(np.load(d+"/fta_%d_%d.npz"%(s,fol)))
        except Exception: continue
        hold=m["hold"]; par=m["parents"]
        hand=[j for j in range(len(par)) if j==hold or (lambda q: any(True for _ in iter(lambda: None, 1)) )(j) is None]
        fr=z["frames"]
        for i in range(2,len(fr)-2):
            f=int(fr[i]); p=N.get((f-1,s,fol)); c=N.get((f,s,fol))
            if not p or not c or p[0]==c[0]: continue
            for k,off in ((i-1,-1),(i,0),(i+1,1),(i+2,2)):
                bad=float(a["ang"][k][hold:hold+12].max()) if hold>0 else 0
                key=("held" if p[0]>=0 else "free")+"->"+("held" if c[0]>=0 else "free")+(" act" if p[2]!=c[2] else "")+(" item%d%d"%(p[1],c[1]))
                res[key][off]+= bad>3
                res[key]["n%d"%off]+=1
                if bad>3: ex.setdefault((key,off),(d[-6:],s,f))
for k,v in res.items(): print(k, {o:"%d/%d"%(v[o],v["n%d"%o]) for o in (-1,0,1,2)}, [ex.get((k,o)) for o in (0,1)])
