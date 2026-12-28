#!/usr/bin/env python3
"""Every compared match together: python summary.py <results folder> [list.json of the replays] [--what stage|fighter|...]

Totals for each of the preview's models over all matches, then for each kind of difference the matches where it is most
common (with one example: frame, game draw, preview draw, for show.py)."""
import collections, glob, json, os, sys
folder = sys.argv[1]; names = {}
if len(sys.argv) > 2 and sys.argv[2].endswith(".json"):
    for r in json.load(open(sys.argv[2])): names[os.path.splitext(os.path.basename(str(r.get("name", r.get("file", "")))))[0]] = r
total = collections.defaultdict(collections.Counter); where = collections.defaultdict(list); only = collections.Counter(); only_ex = {}; extra = collections.Counter(); n = 0
for f in sorted(glob.glob(os.path.join(folder, "*.json"))):
    d = json.load(open(f)); m = os.path.basename(f)[:-5]; n += 1
    ex = {(e[0], e[1]): e[2:] for e in d["examples"]}
    for w, c in d["per"].items():
        total[w].update(c)
        for k, v in c.items():
            if k != "ok": where[(w, k)].append((v, m, ex.get((w, k), d["worst"].get(w) if k.startswith("off") else None)))
    for e in d["game only"]:
        only[tuple(e[:4])] += e[4]; only_ex.setdefault(tuple(e[:4]), (m, *e[5:]))
    for e in d["preview only"]: extra[tuple(e[:3])] += e[3]
F = ["ok", "off<0.1", "off<1", "off>=1"]; size = lambda w: sum(total[w][k] for k in F)
print("%d matches\n%-24s" % (n, "preview model") + "".join("%10s" % c for c in F) + "   differs in")
for w in sorted(total, key=lambda w: -size(w)):
    print("%-24s" % w + "".join("%10d" % total[w][k] for k in F) + "   " + ", ".join("%s %d" % (k, v) for k, v in total[w].most_common() if k not in F))
print("\nmost common differences, and where:")
for (w, k), l in sorted(where.items(), key=lambda e: -sum(x[0] for x in e[1]))[:60]:
    l.sort(key=lambda x: -x[0]); print("%-24s %-9s %8d in %d: " % (w, k, sum(x[0] for x in l), len(l)) + "; ".join("%s %d %s" % (m, v, e) for v, m, e in l[:4]))
print("\nonly the game draws (3d):"); [print("  %7d" % v, *k, only_ex[k]) for k, v in only.most_common(400) if k[0] == "3d" and v > 5]
print("\nonly the preview draws:"); [print("  %7d" % v, *k) for k, v in extra.most_common(25)]
