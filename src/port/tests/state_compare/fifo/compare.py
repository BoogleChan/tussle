# compare.py <rec.pkl> <prev.pkl> <rec frame of preview frame 0>: the game's draws against the preview's,
# frame by frame, by mesh (the draw's own bytes). Per model of the preview (its marker): draws whose
# matrices match, are off, or which the game does not draw; then the game's draws the preview lacks,
# by texture. For matched draws: TEV colour registers, material colours and texture data compared.
import pickle, sys, collections
R = dict(pickle.load(open(sys.argv[1], "rb"))); P = dict(pickle.load(open(sys.argv[2], "rb"))); off = int(sys.argv[3])
def name(w):
    if w == 0xFFFFFF: return "unlabelled model"
    if w == 0xFFFFFE: return "particles and pictures"
    if w >= 600000: return "shadow of port %d" % (w - 600000 + 1)
    if w >= 500000: return "stage part %d" % (w - 500000)
    if w >= 400000: return "fighter port %d%s" % ((w - 400000) // 10 + 1, " follower" if w % 10 else "")
    if w >= 300000: return "platform"
    if w >= 200000: return "fighter item %d" % (w - 200000)
    if w >= 100000: return "common item %d" % (w - 100000)
    return "effect bank %d model %d" % (w // 1000, w % 1000)
def merr(x, y):
    if x["m"].keys() != y["m"].keys(): return 99.0
    return max(max(abs(u - v) for u, v in zip(x["m"][i], y["m"][i])) for i in x["m"])
per = collections.defaultdict(lambda: collections.Counter())
worst = collections.defaultdict(lambda: (0, None))
colr = collections.Counter(); texd = collections.Counter(); matd = collections.Counter()
lack = collections.Counter(); lack_ex = {}
ex = {}
for r, rd in sorted(R.items()):
    p = r - off
    if p not in P: continue
    pd = P[p]
    byk = collections.defaultdict(list)
    for y in pd: byk[y["key"]].append(y)
    used = set()
    for x in rd:
        cands = [y for y in byk.get(x["key"], []) if id(y) not in used]
        if not cands:
            t = x["tex"][0][4] if x["tex"] else "no texture"
            lack[t] += 1; lack_ex.setdefault(t, (r, x["n"], x["tex"][:1]))
            continue
        y = min(cands, key=lambda c: merr(x, c)); used.add(id(y))
        who = name(y["who"]); e = merr(x, y)
        cls = "ok" if e < 0.01 else "off <0.1" if e < 0.1 else "off <1" if e < 1 else "off >=1"
        per[who][cls] += 1
        if e > worst[who][0]: worst[who] = (e, (r, r + 76 - off + off, x["key"]))
        if x["regs"] != y["regs"]: colr[who] += 1; ex.setdefault(("col", who), (r, x["regs"], y["regs"]))
        if x["mat"] != y["mat"]: matd[who] += 1; ex.setdefault(("mat", who), (r, x["mat"], y["mat"]))
        if [t[4] for t in x["tex"]] != [t[4] for t in y["tex"]]: texd[who] += 1; ex.setdefault(("tex", who), (r, x["tex"], y["tex"]))
    for y in pd:
        if id(y) not in used: per[name(y["who"])]["preview only"] += 1
print("%-28s %8s %8s %8s %8s %12s | %6s %6s %6s  worst" % ("preview model", "ok", "<0.1", "<1", ">=1", "preview only", "colour", "mat", "tex"))
for who in sorted(per):
    c = per[who]
    print("%-28s %8d %8d %8d %8d %12d | %6d %6d %6d  %.3f" % (who, c["ok"], c["off <0.1"], c["off <1"], c["off >=1"], c["preview only"], colr[who], matd[who], texd[who], worst[who][0]))
print("\ndraws only the game makes, by first texture (draw-frames):")
for t, n in lack.most_common(25): print("  %6d  %s  e.g. frame %d, %d vertices, %s" % (n, t, *lack_ex[t]))
print("\nexamples:")
for k, v in list(ex.items())[:30]: print(" ", k, v)
