"""python profile.py SAMPLES melee_game.dbg: the functions VSLP_PROFILE's samples fell in."""
import bisect, collections, subprocess, sys
rows = sorted((int(l.split()[0], 16), l.split()[2]) for l in subprocess.run(['nm', sys.argv[2]], capture_output=True, text=True).stdout.splitlines() if len(l.split()) == 3 and l.split()[1] in 'tT')
at = [r[0] for r in rows]; c = collections.Counter(); n = 0
for l in open(sys.argv[1]):
    try: a = int(l, 16)
    except ValueError: continue
    n += 1; c[rows[bisect.bisect_right(at, a) - 1][1] if 0x82800000 <= a < 0x84000000 else 'outside %x' % (a >> 16)] += 1
for k, v in c.most_common(30): print('%5.1f%% %s' % (100 * v / n, k))
