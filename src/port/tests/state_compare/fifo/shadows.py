# shadows.py <rec.pkl> <prev.pkl> <off> [frames...]: the shadow passes: projections, draws, and each
# game shadow-pass draw against the preview's of the same mesh (key) and port.
import pickle, sys, numpy as np, collections
R=dict(pickle.load(open(sys.argv[1],"rb"))); P=dict(pickle.load(open(sys.argv[2],"rb"))); off=int(sys.argv[3])
frames=[int(a) for a in sys.argv[4:]] or sorted(R)[::20]
tot=collections.Counter(); errs=[]
for r in frames:
    p=r-off
    if p not in P: continue
    gp=[x for x in R[r] if abs(x["proj"][1])<1e-6 and 0.01<x["proj"][0]<0.2 and x["m"]]
    pp=[y for y in P[p] if y["who"] in (600000,600001,600002,600003)]
    byk=collections.defaultdict(list)
    for y in pp: byk[y["key"]].append(y)
    for x in gp:
        c=[y for y in byk.get(x["key"],[]) if abs(y["proj"][0]-x["proj"][0])<1e-4]
        if not c: tot["game only"]+=1; continue
        y=c[0]
        if x["m"].keys()!=y["m"].keys(): tot["other matrices"]+=1; continue
        e=max(max(abs(u-v) for u,v in zip(x["m"][i],y["m"][i])) for i in x["m"]); errs.append(e); tot["matched"]+=1
    tot["preview draws"]+=len(pp); tot["game draws"]+=len(gp)
print(dict(tot))
if errs: e=np.array(errs); print("matched matrices: median %.4f, 90%% %.4f, max %.4f, within 0.01: %d of %d" % (np.median(e), np.percentile(e,90), e.max(), (e<0.01).sum(), len(e)))
