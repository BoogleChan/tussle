# look.py <log suffix> <slot> <frame> <n> <joint>: native vs ours around a frame
import sys, numpy as np, json
np.set_printoptions(precision=3,suppress=True,linewidth=220)
d="out/Game_"+sys.argv[1]; s=int(sys.argv[2]); f0=int(sys.argv[3]); n_=int(sys.argv[4]); J=int(sys.argv[5]); fol=int(sys.argv[6]) if len(sys.argv)>6 else 0
z=dict(np.load(d+"/ft_%d_%d.npz"%(s,fol))); a=dict(np.load(d+"/fta_%d_%d.npz"%(s,fol))); fr=z["frames"]; act=z["action"]
N={}
for l in open(d+"/native.jsonl"):
    j=json.loads(l)
    if f0-2<=j["f"]<=f0+n_+2:
        for x in j["ft"]:
            if x["s"]==s and x["fol"]==fol: N[j["f"]]=x
i0=np.searchsorted(fr,f0)
for k in range(i0,min(len(fr),i0+n_)):
    n=N.get(int(fr[k]),{}); w=[j for j in np.argsort(-a["ang"][k])[:3]]
    print(fr[k],act[k],z["af"][k],n.get("anim"),n.get("blend"),n.get("hitlag"),[(int(j),round(float(a["ang"][k,j]),1)) for j in w],"N",z["nf"][k,J,:4],hex(int(z["nfl"][k,J]))[-5:],"O",z["of"][k,J,:3])
