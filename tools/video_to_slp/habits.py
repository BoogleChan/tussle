"""What players usually press when a fighter goes from one action to another, counted over replays that are NOT the one to be
rebuilt. python habits.py OUT.habits NAME_TO_LEAVE_OUT[,NAME...] GAME.slp ...

Sticks are kept by the way the fighter faces (x > 0 is forward), gathered in squares of 8 with the commonest value standing
for each. Text: "k character before after" lines, each followed by its inputs, commonest first. "p" lines are the same for the
frame before the change (a stick let go of before a dash, a jump let go of before the next)."""
import collections, struct, sys
from slp import parse
out, leave = sys.argv[1], sys.argv[2].split(',')
T = collections.defaultdict(lambda: collections.defaultdict(collections.Counter))
used = 0
for path in sys.argv[3:]:
    if any(n in path for n in leave): continue
    r = parse(path); info = r['info']; used += 1
    human = [i for i in range(4) if info[0x61 + 0x24 * i] == 0]
    for (fr0, p, fol), b in r['pre'].items():
      for lead in (0, 1):
        fr = fr0 + lead
        if fol or p not in human: continue
        a, z = r['post'].get((fr - 1, p, 0)), r['post'].get((fr, p, 0))
        if a is None or z is None: continue
        ch = info[0x60 + 0x24 * p]
        before, after = struct.unpack('>H', a[7:9])[0], struct.unpack('>H', z[7:9])[0]
        if before == after: continue
        face = 1 if struct.unpack('>f', a[17:21])[0] > 0 else -1
        x = struct.unpack('b', b[0x3A:0x3B])[0]; y, cx, cy = struct.unpack('3b', b[0x3F:0x42])
        x = max(-127, x * face); cx = max(-127, cx * face)
        if abs(cx) < 23 and abs(cy) < 23: cx = cy = 0
        bt = struct.unpack('>H', b[0x30:0x32])[0] & 0xF70
        an = max(struct.unpack('>f', b[0x32:0x36])[0], struct.unpack('>f', b[0x36:0x3A])[0])
        t = 0 if an <= 0.3 or bt & 0x60 else 70
        for key in ((ch, before, after, lead), (ch, -1, after, lead), (-1, before, after, lead), (-1, -1, after, lead)):
            T[key][(x // 8, y // 8, cx // 24, cy // 24, t, bt)][(x, y, cx, cy, t, bt)] += 1
with open(out, 'w') as o:
    for key, groups in T.items():
        o.write('%s %d %d %d\n' % ('kp'[key[3]], *key[:3]))
        top = sorted(groups.values(), key=lambda c: -sum(c.values()))[:32]
        for c in top: o.write('%d %d %d %d %d %d %d\n' % (sum(c.values()), *c.most_common(1)[0][0]))
print(used, 'replays,', sum(not k[3] for k in T), 'changes')
