#!/usr/bin/env python3
"""The P1-P4 tags, the match camera and its shakes, frame by frame: the game (TAGS=<file> with the recorder) against the
preview (TAGS=<file> with the probe).

    python tag_check.py <game.txt> <prev.txt> ...      # pairs"""
import sys
def read(p):
    tags, cam = {}, {}
    for w in (l.split() for l in open(p)):
        if len(w) == 11 and w[0] == "camera": cam[int(w[1])] = list(map(float, w[2:]))
        elif len(w) >= 5 and w[0] not in ("camera", "quake"): tags[int(w[0]), int(w[1])] = (int(w[2]), float(w[3]), float(w[4]))
    return tags, cam
def runs(frames, gap=4):
    out = []
    for f in frames:
        if out and f - out[-1][1] <= gap: out[-1][1] = f
        else: out.append([f, f])
    return out
for g, p in zip(sys.argv[1::2], sys.argv[2::2]):
    (a, ca), (b, cb) = read(g), read(p); both = sorted(a.keys() & b.keys())
    when = [k for k in both if a[k][0] != b[k][0]]
    off = sorted((max(abs(a[k][1] - b[k][1]), abs(a[k][2] - b[k][2])), k) for k in both if a[k][0] and b[k][0])
    print(g.replace("\\", "/").split("/")[-1], "frames", len(both), "| shown at other frames", len(when), when[:3],
          "| most apart %.1f px, over 2 px on %d %s" % (off[-1][0], sum(o > 2 for o, _ in off), [k for o, k in off[-3:] if o > 2]) if off else "")
    fs = sorted(ca.keys() & cb.keys())[:-1]   # (the last: the game is already leaving the match)
    for what, cols, by in (("camera", range(7), .05), ("shake", (7, 8), .02)):
        r = runs([f for f in fs if max(abs(ca[f][k] - cb[f][k]) for k in cols) > by])
        print("   %s: %s" % (what, "the same on %d frames" % len(fs) if not r else "apart on %s" % ", ".join("%d..%d" % tuple(x) for x in r[:8])))
