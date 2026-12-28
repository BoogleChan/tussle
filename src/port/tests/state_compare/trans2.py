# trans2.py <from-name-substr> <to-name-substr>: the changes of that class, by kind and actions
import glob, sys, numpy as np, collections
from lib import *
A,B=sys.argv[1],sys.argv[2]
tot=collections.Counter(); allr=collections.Counter(); ex={}
for d in sorted(glob.glob("out/Game_*")):
    M=meta(d)
    for (s,fol),m in M.items():
        try: z=dict(np.load(d+"/ft_%d_%d.npz"%(s,fol))); a=dict(np.load(d+"/fta_%d_%d.npz"%(s,fol)))
        except Exception: continue
        act,fr,since,la,lj=z["action"],z["frames"],a["since"],a["la"],a["lj"]; K=m["kind"]
        gen=lambda x: aname(K,x) if x<341 else "own"
        i=0;n=len(fr)
        while i<n:
            if since[i]==0 and i>0 and fr[i]==fr[i-1]+1:
                j=i
                while j+1<n and since[j+1]>0 and since[j+1]<12: j+=1
                if A in gen(act[i-1]) and B in gen(act[i]):
                    key=(K,fol,aname(K,act[i-1]),aname(K,act[i])); bad=int((la[i:j+1]>3).sum()); allr[key]+=1
                    if bad: tot[key]+=bad; ex.setdefault(key,[]).append((d[-6:],s,int(fr[i]),round(float(la[i:j+1].max()),1),int(lj[i:j+1][np.argmax(la[i:j+1])])))
                i=j+1
            else: i+=1
for k,v in tot.most_common(25): print(v,"of",allr[k],k,ex[k][:3])
