import struct, sys, os, pickle
def slp_seeds(path):
    b = open(path, "rb").read()
    i = b.index(b"raw[$U#l") + 8; n = struct.unpack(">I", b[i:i + 4])[0]; i += 4; end = i + n if n else len(b)
    sizes = {}
    assert b[i] == 0x35; ps = b[i + 1]
    for k in range((ps - 1) // 3): c, z = struct.unpack(">BH", b[i + 2 + 3 * k:i + 5 + 3 * k]); sizes[c] = z
    i += 1 + ps; seeds = {}
    while i < end:
        c = b[i]
        if c not in sizes: break
        if c == 0x3A: f, s = struct.unpack(">iI", b[i + 1:i + 9]); seeds[f] = s
        i += 1 + sizes[c]
    return seeds
def step(s): return (s * 214013 + 2531011) & 0xFFFFFFFF
def randi(s, n): s = step(s); return s, ((s >> 16) * n) >> 16
if __name__ == "__main__":
    R = os.path.expanduser("~/mnt/slippi-crt-recomp/replays/")
    for L, events in (("Game_20261118T205233", [(3997, 2947)]), ("Game_20261119T141813", [(2980, 5580 - 2980 - 3)]), ("Game_20261119T122847", [(3092, 5916 - 3092 - 3), (6515, 9723 - 6515 - 3)])):
        sd = slp_seeds(R + L + ".slp"); st = pickle.load(open("out/%s/seeds.pkl" % L, "rb"))
        print(L[-6:], "slp seed -123 %08x -122 %08x | log bookend %08x %08x ; frames with seeds %d" % (sd[-123], sd[-122], st[-123], st[-122], len(sd)))
        for f, timer in events:
            for df in (-1, 0, 1):
                s = sd[f + df]; hits = []
                for n in range(400):
                    s2, v = randi(s, 1200)
                    if v + 2400 == timer: hits.append(n)
                    s = step(s)
                print("   timer reset seen at bookend %d = %d: draws after frame %d's seed that give it: %s" % (f, timer, f + df, hits[:6]))
