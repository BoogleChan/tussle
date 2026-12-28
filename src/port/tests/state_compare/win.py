# win.py <log suffix> <slot> <frame> <n> [fol]: per frame the action, frame, native anim/blend/hitlag, worst joints, and the native mv
import sys, numpy as np, json
from lib import *
import glob; d=glob.glob("out/Game_*"+sys.argv[1])[0]; s=int(sys.argv[2]); f0=int(sys.argv[3]); n_=int(sys.argv[4]); fol=int(sys.argv[5]) if len(sys.argv)>5 else 0
z=np.load(d+"/ft_%d_%d.npz"%(s,fol)); a=np.load(d+"/fta_%d_%d.npz"%(s,fol)); fr=z["frames"]
N={}
for l in open(d+"/native.jsonl"):
    j=json.loads(l)
    if f0-2<=j["f"]<=f0+n_+2:
        for x in j["ft"]:
            if x["s"]==s and x["fol"]==fol: N[j["f"]]=x
i0=np.searchsorted(fr,f0)
for k in range(i0,min(len(fr),i0+n_)):
    n=N.get(int(fr[k]),{}); B=a["body"]; w=B[np.argsort(-a["ang"][k][B])[:4]]
    print(int(fr[k]),aname(n.get("kind",0),z["action"][k]),z["af"][k],"anim",n.get("anim"),"bl",n.get("blend"),"hl",n.get("hitlag"),"gnd",n.get("gnd"),[(int(j),round(float(a["ang"][k,j]),1)) for j in w],"mv",[round(v,3) for v in n.get("mv",[])[:4]])
