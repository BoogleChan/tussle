import json,collections,sys,glob
ev=collections.Counter(); timed=collections.Counter()
for d in sorted(glob.glob("out/Game_20261121T*")):
    prev={}
    for l in open(d+"/native.jsonl"):
        j=json.loads(l)
        for x in j["ft"]:
            if "pa" not in x: continue
            k=(x["s"],x["fol"]); pa=tuple(tuple(p) for p in x["pa"]); p=prev.get(k)
            for s in range(5):
                t=x["pat"][3*s:3*s+3]
                if pa[s][1]!=-1 and t[0]!=0: timed[(x["kind"],s,pa[s][1],t[0],t[2])]+=1
                if p and p["pa"][s]!=pa[s]:
                    ev[(x["kind"],s,p["pa"][s],pa[s], "same action" if p["a"]==x["a"] else "action change")]+=1
            prev[k]={"pa":pa,"a":x["a"]}
print("timed:",sorted(timed.items())[:40])
byk=collections.defaultdict(list)
for k,v in ev.items(): byk[k[0]].append((v,k[1:]))
for k in sorted(byk): print(k, sorted(byk[k],key=lambda t:-t[0])[:14])
