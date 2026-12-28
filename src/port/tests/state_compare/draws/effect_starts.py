#!/usr/bin/env python3
"""Every particle effect the game starts against every one the preview starts, by the effect's number.

    bash record.sh effects <replay.slp> ...          # OUT as for the draws: $OUT/e/<name>.{game,prev}.txt
    python effect_starts.py <OUT> [name ...] [all]    # all: the ones that agree too

The numbers are the game's own (which particle, not where or how many come of it), and the game's side also says which
function asked. An effect the preview never starts shows as "never", whatever stage or fighter it is of, and however
random its particles are. A stage's own (bank 30) are counted stage by stage: each stage numbers its from 30000 on, so one
stage's would hide another's (the stage of a replay is in $OUT/e/<name>.stage, written by record.sh). Effects only ever started by a particle (children) are left out: they follow from their parents."""
import bisect, collections, glob, os, sys
SKIP = ("mu_trace", "__wrap", "hsd_8039", "grLib_801C9", "efLib_", "efSync_Spawn", "efAsync_", "ps")
def symbols(path):
    at = []
    for l in open(path):
        p = l.split()
        if len(p) == 3 and p[1] in "tT" and not p[2].startswith("."): at.append((int(p[0], 16), p[2]))
    at.sort(); return [a for a, _ in at], [n for _, n in at]
def who(chain, S):
    names = [S[1][bisect.bisect(S[0], int(a, 16)) - 1] for a in chain]
    names = [n for n in names if not n.startswith(SKIP)]
    if names and names[0] == "HSD_GObj_RunProcs": return None   # made by a particle as the particles run
    return " < ".join(names[:3]) or "?"
STAGES = {2: "Fountain", 3: "Stadium", 8: "Yoshi's", 28: "Dream Land", 31: "Battlefield", 32: "FD"}
def stage_of(slp):
    b = open(slp, "rb").read(4000); i = b.find(b"raw[$U#l") + 12; p = i + 1 + b[i + 1]   # its game start event follows the event sizes
    return int.from_bytes(b[p + 19:p + 21], "big")
def main(out, names, every):
    S = symbols(out + "/efx/symbols.txt" if os.path.exists(out + "/efx/symbols.txt") else out + "/game/symbols.txt")
    names = names or [os.path.basename(f)[:-9] for f in sorted(glob.glob(out + "/e/*.game.txt"))]
    tot = collections.defaultdict(lambda: [0, 0, set(), set(), set(), []]); child = set(); off = collections.defaultdict(collections.Counter)
    for n in names:
        g = [l.split() for l in open(out + "/e/%s.game.txt" % n)]; p = [l.split() for l in open(out + "/e/%s.prev.txt" % n)]
        if not g or not p: print(n, "has no", "game" if not g else "preview"); continue
        sf = out + "/e/%s.stage" % n; stage = int(open(sf).read()) if os.path.exists(sf) else -1
        last = min(int(g[-1][0]), int(p[-1][0])); first = int(p[0][0])
        for l in g:
            if len(l) < 5 or int(l[0]) > last: continue
            k = (int(l[2]), int(l[3]), stage if l[2] == "30" else -1); w = who(l[4:], S)
            t = tot[k]; t[0] += 1
            if w is None: child.add(k); continue
            t[2].add(w); t[3].add(n)
            if len(t[5]) < 3: t[5].append("%s@%s" % (n, l[0]))
        F = collections.defaultdict(list); P = collections.defaultdict(list)   # when: each of the game's against the nearest of the preview's
        for l in p: P[(int(l[2]), int(l[3]), stage if l[2] == "30" else -1)].append(int(l[0]))
        for l in g:
            if len(l) >= 5 and int(l[0]) <= last and who(l[4:], S) is not None: F[(int(l[2]), int(l[3]), stage if l[2] == "30" else -1)].append(int(l[0]))
        for k in F:
            for f in F[k]:
                i = bisect.bisect(P[k], f); near = P[k][max(0, i - 1):i + 1]
                if near: off[k][min((q - f for q in near), key=abs)] += 1
        for l in p:
            if int(l[0]) > last: continue
            t = tot[(int(l[2]), int(l[3]), stage if l[2] == "30" else -1)]; t[1] += 1; t[4].add(n)
    print("%d matches" % len(names))
    for k, (g, p, w, a, b, ex) in sorted(tot.items(), key=lambda e: (e[1][1] > 0, -e[1][0])):
        if not w and k in child: continue
        same = abs(g - p) <= max(2, 0.12 * max(g, p)); o = off[k]; n = sum(o.values()); on = o[0] + o[1] + o[-1]
        timed = n < 3 or on >= 0.7 * n; far = [(d, c) for d, c in o.most_common(4) if abs(d) > 1]
        if same and timed and not every: continue
        print("%-9s bank %2d %5d (0x%X) %-11s game %4d  preview %4d   %s   %s" % ("ok" if same and timed else "when" if same else "never" if not p else "not game" if not g else "differs", k[0], k[1], k[1], STAGES.get(k[2], str(k[2])) if k[2] >= 0 else "", g, p, "; ".join(sorted(w)[:3])[:190], " ".join(ex) if not same else "" if timed else "on the frame %d of %d, else off by %s; %s" % (on, n, far, " ".join(ex))))
if __name__ == "__main__" and sys.argv[1] == "stage": print(stage_of(sys.argv[2]))
elif __name__ == "__main__": main(sys.argv[1], [a for a in sys.argv[2:] if a != "all"], "all" in sys.argv[2:])
