#!/usr/bin/env python3
"""Every sound the game starts in a match against every one the preview starts: which, when, how loud, where from.

    SOUNDS=<OUT>/<name>.game.txt melee_port.exe ...     # the recorder (build_recorder.py), on a replay
    SOUNDS=<OUT>/<name>.prev.txt probe.exe ...          # the preview's (effects_sounds.cpp)
    python sound_starts.py <OUT> <symbols.txt> [name ...] [ids]    # ids: a line for each sound, not for each asker

A sound counts as there when the preview starts the same one within three frames. One of the same bank started then in its
place is "another" (the game picks some at random, and a replay does not say which)."""
import bisect, collections, glob, os, sys
SKIP = {"HSD_AudioSFXStartParam", "__wrap_HSD_AudioSFXStartParam", "fn_80023750", "lbAudioAx_800237A8", "lbAudioAx_80023870", "ft_80088478", "ft_80088510",
        "ft_800885A8", "ft_80088640", "ft_800881D8", "ft_80088328", "ft_PlaySFX", "ftAction_80071B50"}
def symbols(path):
    at = sorted((int(p[0], 16), p[2]) for p in (l.split() for l in open(path)) if len(p) == 3 and p[1] in "tT" and not p[2].startswith("."))
    return [a for a, _ in at], [n for _, n in at]
def main(out, sym, names, by_id):
    S = symbols(sym); cache = {}
    def who(chain):
        k = tuple(chain)
        if k not in cache:
            n = [S[1][bisect.bisect(S[0], int(a, 16)) - 1] for a in chain]
            cache[k] = " < ".join([x for x in n if x not in SKIP][:2])
        return cache[k]
    names = names or sorted(os.path.basename(f)[:-9] for f in glob.glob(out + "/*.prev.txt"))
    T = collections.defaultdict(lambda: [0, 0, 0, 0, set(), collections.Counter(), [], collections.Counter()]); extra = collections.defaultdict(lambda: [0, set(), []])
    total = found = other = more = loud = 0
    for n in names:
        if not all(os.path.exists(out + "/%s.%s.txt" % (n, k)) for k in ("game", "prev")): print(n, "is not there"); continue
        G = [l.split() for l in open(out + "/%s.game.txt" % n) if " start " in l]; P = [l.split() for l in open(out + "/%s.prev.txt" % n) if " start " in l]
        last = max([int(p[0]) for p in P] or [0])
        G = [g for g in G if -123 <= int(g[0]) <= last]
        left = collections.defaultdict(list)
        for i, p in enumerate(P): left[int(p[2]), int(p[0])].append(i)
        used = set(); miss = []
        for reach in (0, 1, 3):   # the nearest first
            again = G if reach == 0 else miss; miss = []
            for g in again:
                f = int(g[0]); best = [i for d in range(-reach, reach + 1) for i in left.get((int(g[2]), f + d), ()) if i not in used]
                if not best: miss.append(g); continue
                i = min(best, key=lambda i: abs(int(P[i][0]) - f)); used.add(i)
                t = T[int(g[2]) if by_id else who(g[8:])]; t[0] += 1; t[1] += 1; t[4].add(n); t[5][int(P[i][0]) - f] += 1; found += 1; total += 1
                if g[3:7] != P[i][3:7]: loud += 1; t[7]["%s for %s" % (" ".join(P[i][3:7]), " ".join(g[3:7]))] += 1
        at = collections.defaultdict(list)
        for i, p in enumerate(P):
            if i not in used: at[int(p[0])].append(i)
        for g in miss:
            f = int(g[0]); bank = int(g[2]) // 10000; hit = None
            for d in (0, 1, -1):
                hit = hit if hit is not None else next((i for i in at[f + d] if i not in used and int(P[i][2]) // 10000 == bank and P[i][5] == g[6 - 1]), None)
            t = T[int(g[2]) if by_id else who(g[8:])]; t[0] += 1; t[4].add(n); total += 1
            if hit is not None: used.add(hit); t[2] += 1; other += 1
            else:
                t[3] += 1
                if len(t[6]) < 4: t[6].append("%s@%d:%s" % (n, f, g[2]))
        for i, p in enumerate(P):
            if i not in used: e = extra[int(p[2])]; e[0] += 1; e[1].add(n); e[2].append("%s@%s" % (n, p[0])); more += 1
    print("%d matches: %d of the game's %d there (%.1f%%), %d another in its place, %d missing; %d of the preview's own; %d at another volume or track" %
          (len(names), found, total, 100.0 * found / max(1, total), other, total - found - other, more, loud))
    for k, t in sorted(T.items(), key=lambda e: -e[1][3])[:int(os.environ.get("N", 45))]:
        if t[3]: print("%5d missing of %5d (another %d) in %2d  %s   %s" % (t[3], t[0], t[2], len(t[4]), k, " ".join(t[6])))
    print("-- the preview's own")
    for k, e in sorted(extra.items(), key=lambda e: -e[1][0])[:int(os.environ.get("N", 45)) // 2]: print("%5d in %2d  %d   %s" % (e[0], len(e[1]), k, " ".join(e[2][:4])))
    for k, t in sorted(T.items(), key=lambda e: -sum(e[1][7].values()))[:12]:
        if t[7]: print("other volume or track: %s %s" % (k, dict(t[7].most_common(2))))
if __name__ == "__main__":
    a = [x for x in sys.argv[3:] if x != "ids"]; main(sys.argv[1], sys.argv[2], a, "ids" in sys.argv[3:])
