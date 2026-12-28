# align.py <rec.pkl> <prev.pkl> <preview first replay frame>: for each recorded frame, the preview
# frame whose draws' matrices agree best (draws with the same key, matrices within 0.01).
import pickle, sys, collections
R = pickle.load(open(sys.argv[1], "rb")); P = pickle.load(open(sys.argv[2], "rb")); base = int(sys.argv[3])
def index(draws):
    d = collections.defaultdict(list)
    for x in draws: d[x["key"]].append(x)
    return d
def score(a, b):
    good = tot = 0
    for k, xs in a.items():
        if k not in b: continue
        for x in xs[:4]:
            tot += 1
            for y in b[k]:
                if x["m"].keys() == y["m"].keys() and all(max(abs(u - v) for u, v in zip(x["m"][i], y["m"][i])) < 0.01 for i in x["m"]): good += 1; break
    return good, tot
PI = [(fi, index(d)) for fi, d in P]
prev_best = None
for fi, d in R[::max(1, len(R) // 12)]:
    a = index(d)
    common = sum(1 for k in a if any(k in b for _, b in PI[:1]))
    best = max(((score(a, b), pf) for pf, b in PI), key=lambda t: t[0][0])
    print("rec %3d: keys %d, shared with preview %d; best preview frame %d (replay %d): %d of %d draws match" % (fi, len(a), common, best[1], best[1] + base, best[0][0], best[0][1]))
