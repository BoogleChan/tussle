#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Hazard Mode's fighter stills: works out each one's pose and hits from the player's own disc files and writes them as
src/sourceport/game/shim/mu_hazard_moves.h (numbers only).

    python tools/hazard_moves.py <folder with Pl*.dat> [sizes.txt]

A still is posed in the frame its strong hit reaches the farthest from the fighter's hips, of the frames where the most
hitboxes are out. Its weak hit is the move's own late one, or what the same frames deal away from the sweet spot.
sizes.txt: lines "still <n> <middle x y z> <w> <h> <its corners cut: 4>" as the game measures them (mu_hazard_wire.c prints them in a test
build); without it the last header's are kept.
"""
import os, re, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from move_hits import Fighter

# code, move, strong frame, weak: a frame of the late hit / 'sour' / None, name, what is said
MOVES = [
    ('Mr', 'AttackS4S', 12, 'sour', 'FIRE PALM', "Mario's forward smash: the fire is the strong part."),
    ('Lg', 'SpecialHi', 5, 6, 'SUPER JUMP', "Luigi's fire punch, or the one coin it is worth when it misses."),
    ('Dr', 'AttackAirN', 20, 3, 'DOCTOR KICK', "Dr. Mario's air kick: it is strong late, not early."),
    ('Kp', 'AttackAirF', 8, 'sour', 'CLAW', "Bowser's claws, swung in the air."),
    ('Pe', 'AttackAirB', 6, 10, 'HIP SWING', "Peach's back air."),
    ('Ys', 'AttackAirN', 3, 7, 'YOSHI KICK', "Yoshi's air kick, early or late."),
    ('Dk', 'AttackAirB', 7, 9, 'BACK KICK', "Donkey Kong's back air."),
    ('Ca', 'AttackAirF', 14, 17, 'KNEE', "Captain Falcon's knee, or the same knee a moment late."),
    ('Gn', 'AttackAirLw', 16, None, 'STOMP', "Ganondorf's stomp: straight down. It has one strength only."),
    ('Fc', 'AttackAirLw', 5, 15, 'DRILL', "Falco's spinning kick: it sends you down."),
    ('Fx', 'AttackHi4', 7, 10, 'FLIP KICK', "Fox's up smash."),
    ('Ns', 'AttackAirB', 10, 12, 'SPARK KICK', "Ness's back air: the sparks are the strong part."),
    ('Pp', 'AttackS4', 13, 'sour', 'HAMMER', "The Ice Climbers' forward smash."),
    ('Kb', 'AttackS4S', 13, 16, 'SMASH KICK', "Kirby's forward smash."),
    ('Ss', 'AttackAirB', 9, 'sour', 'HEEL KICK', "Samus's back air."),
    ('Zd', 'AttackAirF', 8, 'sour', 'LIGHTNING', "Zelda's kick: lightning at the toe, a tap elsewhere."),
    ('Sk', 'AttackAirB', 4, 8, 'NINJA KICK', "Sheik's back air."),
    ('Lk', 'AttackAirHi', 5, 8, 'UP THRUST', "Link's sword, held up."),
    ('Cl', 'AttackAirLw', 16, 13, 'DOWN THRUST', "Young Link's sword, held down: it burns."),
    ('Pc', 'AttackS4', 31, 16, 'SPARKS', "Pichu's forward smash: the last spark, or one before it."),
    ('Pk', 'AttackHi4', 8, 14, 'TAIL FLIP', "Pikachu's up smash."),
    ('Pr', 'SpecialLwR', 1, None, 'REST', "Jigglypuff asleep: tiny, and the worst of them all."),
    ('Mt', 'AttackS4', 18, 'sour', 'DARK HANDS', "Mewtwo's forward smash, strong at the fingertips."),
    ('Gw', 'AttackAirF', 10, 13, 'CEMENT', "Mr. Game & Watch's forward air."),
    ('Ms', 'AttackS4', 10, 'sour', 'SWORD TIP', "Marth's forward smash: the tip is the strong part."),
    ('Fe', 'AttackS4', 12, 'sour', 'SWORD HILT', "Roy's forward smash: strong close to the hilt."),
]
KIND = dict(Mr='Mario', Lg='Luigi', Dr='DrMario', Kp='Koopa', Pe='Peach', Ys='Yoshi', Dk='Donkey', Ca='Captain', Gn='Ganon', Fc='Falco', Fx='Fox', Ns='Ness',
            Pp='Popo', Kb='Kirby', Ss='Samus', Zd='Zelda', Sk='Seak', Lk='Link', Cl='CLink', Pc='Pichu', Pk='Pikachu', Pr='Purin', Mt='Mewtwo', Gw='GameWatch', Ms='Mars', Fe='Emblem')

# which variant of each of its model parts a fighter shows as a match starts (ft/kinds, OnDeath), in the first costume; -1: none
PARTS = dict(Cl=[0, 0, 0], Lk=[0, 0, 0], Fe=[0, 0, -1], Gw=[0, -1, 0, 0, -1, -1, -1, -1, -1, -1, -1], Gn=[0, -1], Kb=[0, 0], Ms=[0, 0], Pe=[0, 0, 0, -1, 0, -1, 0],
             Pc=[0, -1, -1, -1], Pk=[0, 0], Pp=[0, 0], Sk=[0, -1], Zd=[0, 0])

# the joints a fighter's table lacks: neck, head
LACKS = dict(Gn=(52, 54), Pr=(0, 6))
OWNER = dict(Mr='Mario', Lg='Luigi', Dr='Dr. Mario', Kp='Bowser', Pe='Peach', Ys='Yoshi', Dk='Donkey Kong', Ca='Captain Falcon', Gn='Ganondorf', Fc='Falco', Fx='Fox',
             Ns='Ness', Pp='The Ice Climbers', Kb='Kirby', Ss='Samus', Zd='Zelda', Sk='Sheik', Lk='Link', Cl='Young Link', Pc='Pichu', Pk='Pikachu', Pr='Jigglypuff',
             Mt='Mewtwo', Gw='Mr. Game & Watch', Ms='Marth', Fe='Roy')

# every fighter's: the animations it can be (the first there is), the card's name, what is said
COMMON = [
    ('Attack11', 'JAB', 'jab'), ('Attack12', 'JAB 2', 'second jab'), ('Attack13', 'JAB 3', 'third jab'), ('Attack100Loop', 'RAPID JABS', 'rapid jabs'),
    ('AttackDash', 'DASH ATTACK', 'dash attack'), ('AttackS3S AttackS3 AttackS31', 'FORWARD TILT', 'forward tilt'), ('AttackHi3', 'UP TILT', 'up tilt'),
    ('AttackLw3', 'DOWN TILT', 'down tilt'), ('AttackS4S AttackS4 AttackS41', 'FORWARD SMASH', 'forward smash'), ('AttackS42', 'SECOND SMASH', 'second forward smash'),
    ('AttackHi4', 'UP SMASH', 'up smash'), ('AttackLw4', 'DOWN SMASH', 'down smash'), ('AttackAirN', 'NEUTRAL AIR', 'neutral air'),
    ('AttackAirF', 'FORWARD AIR', 'forward air'), ('AttackAirB', 'BACK AIR', 'back air'), ('AttackAirHi', 'UP AIR', 'up air'), ('AttackAirLw', 'DOWN AIR', 'down air'),
    ('DownAttackU', 'GETUP ATTACK', 'attack from lying down'), ('CliffAttackQuick', 'LEDGE ATTACK', 'attack from the ledge')]
# specials: the animation on the ground, the one in the air ('': the same or none), the card's name, what is said after the owner's name
DANCE = [('SpecialS1', 'DANCE 1', 'first'), ('SpecialS2Hi', 'DANCE 2 UP', 'second'), ('SpecialS2Lw', 'DANCE 2', 'second'), ('SpecialS3Hi', 'DANCE 3 UP', 'third'),
         ('SpecialS3S', 'DANCE 3', 'third'), ('SpecialS3Lw', 'DANCE 3 DOWN', 'third'), ('SpecialS4Hi', 'DANCE 4 UP', 'last'), ('SpecialS4S', 'DANCE 4', 'last'), ('SpecialS4Lw', 'DANCE 4 DOWN', 'last')]
def dance(of): return [(a, '', n, '%s, the %s strike' % (of, w)) for a, n, w in DANCE]
SPECIAL = dict(
    Mr=[('SpecialS', 'SpecialSAir', 'CAPE', 'Cape'), ('SpecialHi', 'SpecialAirHi', 'JUMP PUNCH', 'Super Jump Punch'), ('SpecialLw', 'SpecialAirLw', 'TORNADO', 'Tornado')],
    Dr=[('SpecialS', 'SpecialSAir', 'SUPER SHEET', 'Super Sheet'), ('SpecialHi', 'SpecialAirHi', 'JUMP PUNCH', 'Super Jump Punch'), ('SpecialLw', 'SpecialAirLw', 'TORNADO', 'Tornado')],
    Lg=[('SpecialS', '', 'GREEN MISSILE', 'Green Missile'), ('SpecialLw', 'SpecialAirLw', 'CYCLONE', 'Cyclone'), ('Appeal', '', 'TAUNT', 'taunt. Yes, it hits')],
    Fx=[('SpecialHi', '', 'FIRE FOX', 'Fire Fox'), ('SpecialLwStart', 'SpecialAirLwStart', 'REFLECTOR', 'Reflector')],
    Fc=[('SpecialHi', '', 'FIRE BIRD', 'Fire Bird'), ('SpecialLwStart', 'SpecialAirLwStart', 'REFLECTOR', 'Reflector')],
    Ca=[('SpecialN', 'SpecialAirN', 'FALCON PUNCH', 'Falcon Punch'), ('SpecialS', 'SpecialAirS', 'RAPTOR BOOST', 'Raptor Boost'), ('SpecialHiCatch', '', 'FALCON DIVE', 'Falcon Dive'),
        ('SpecialLw', 'SpecialAirLw', 'FALCON KICK', 'Falcon Kick'), ('SpecialAirLwEnd', '', 'KICK LANDING', 'Falcon Kick as it lands')],
    Gn=[('SpecialN', 'SpecialAirN', 'WARLOCK PUNCH', 'Warlock Punch'), ('SpecialS', 'SpecialAirS', 'GERUDO DRAGON', 'Gerudo Dragon'), ('SpecialHiCatch', '', 'DARK DIVE', 'Dark Dive'),
        ('SpecialLw', 'SpecialAirLw', "WIZARD'S FOOT", "Wizard's Foot"), ('SpecialAirLwEnd', '', 'FOOT LANDING', "Wizard's Foot as it lands")],
    Dk=[('SpecialN', 'SpecialAirN', 'GIANT PUNCH', 'Giant Punch'), ('SpecialS', 'SpecialAirS', 'HEADBUTT', 'Headbutt'), ('SpecialHi', 'SpecialAirHi', 'SPINNING KONG', 'Spinning Kong'),
        ('SpecialLwLoop', '', 'HAND SLAP', 'Hand Slap')],
    Kb=[('SpecialS', 'SpecialAirS', 'KIRBY HAMMER', 'Hammer'), ('SpecialHi2', 'SpecialAirHi2', 'FINAL CUTTER', 'Final Cutter'), ('SpecialAirLw2', '', 'STONE', 'Stone')],
    Kp=[('SpecialSHit', 'SpecialAirSHit', 'KOOPA KLAW', 'Koopa Klaw'), ('SpecialHi', 'SpecialAirHi', 'FORTRESS', 'Whirling Fortress'), ('SpecialLwLanding', '', 'BOWSER BOMB', 'Bowser Bomb')],
    Lk=[('SpecialHi', 'SpecialAirHi', 'SPIN ATTACK', 'Spin Attack')], Cl=[('SpecialHi', 'SpecialAirHi', 'SPIN ATTACK', 'Spin Attack')],
    Sk=[('SpecialSStart', 'SpecialAirSStart', 'CHAIN', 'Chain')], Ns=[('SpecialHi', '', 'PK ROCKET', 'PK Thunder, struck by it')],
    Pe=[('SpecialHiStart', 'SpecialAirHiStart', 'PARASOL', 'Parasol')],
    Pp=[('SpecialN', 'SpecialAirN', 'ICE SHOT', 'Ice Shot: the hammer'), ('SpecialS1', 'SpecialAirS1', 'SQUALL HAMMER', 'Squall Hammer')],
    Pk=[('SpecialS', '', 'SKULL BASH', 'Skull Bash'), ('SpecialHiStart', 'SpecialAirHiStart', 'QUICK ATTACK', 'Quick Attack')], Pc=[('SpecialS', '', 'SKULL BASH', 'Skull Bash')],
    Ss=[('SpecialHi', 'SpecialAirHi', 'SCREW ATTACK', 'Screw Attack')], Ys=[('SpecialSLoop', '', 'EGG ROLL', 'Egg Roll'), ('SpecialLw', 'SpecialAirLw', 'YOSHI BOMB', 'Yoshi Bomb')],
    Pr=[('SpecialS', 'SpecialAirS', 'POUND', 'Pound'), ('SpecialHiR', 'SpecialAirHiR', 'SING', 'Sing: it puts to sleep')], Mt=[('SpecialNLoop', 'SpecialAirNLoop', 'SHADOW BALL', 'Shadow Ball as it charges')],
    Ms=[('SpecialNEnd', 'SpecialAirNEnd', 'SHIELD BREAKER', 'Shield Breaker'), *dance('Dancing Blade'), ('SpecialHi', 'SpecialAirHi', 'DOLPHIN SLASH', 'Dolphin Slash'), ('SpecialLwHit', 'SpecialAirLwHit', 'COUNTER', 'Counter')],
    Fe=[('SpecialNEnd', 'SpecialAirNEnd', 'FLARE BLADE', 'Flare Blade'), *dance('Double-Edge Dance'), ('SpecialHi', 'SpecialAirHi', 'BLAZER', 'Blazer'), ('SpecialLwHit', 'SpecialAirLwHit', 'COUNTER', 'Counter')],
    Zd=[('SpecialN', 'SpecialAirN', "NAYRU'S LOVE", "Nayru's Love"), ('SpecialHiStart', 'SpecialAirHiStart', "FARORE'S WIND", "Farore's Wind")],
    Gw=[('SpecialN', 'SpecialAirN', 'CHEF', 'Chef: the pan'), ('SpecialS', 'SpecialAirS', 'JUDGE', 'Judge'), ('SpecialHi', 'SpecialAirHi', 'FIRE', 'Fire'), ('SpecialLwShoot', 'SpecialAirLwShoot', 'OIL PANIC', 'Oil Panic')])

CATCHES = (8, 11)   # grabs, and what does nothing by itself
SLEEP = 6
def attacks(f, i):   # a move's stretches of frames with what really hits
    out = [(a, b, {k: q for k, q in h.items() if q['element'] not in CATCHES and (q['dmg'] or q['element'] == SLEEP)}) for a, b, h in f.windows(i)]
    return [x for x in out if x[2]]
def most(h): return max(q['dmg'] for q in h.values())
def by_rule(f):
    """This fighter's other moves: (animation, strong frame, weak, name, what is said)."""
    of = OWNER[f.code] + ("'" if f.code == 'Pp' else "'s"); own = {m[1] for m in MOVES if m[0] == f.code}; out = []
    def add(move, name, says):
        w = attacks(f, move); top = max(most(h) for _, _, h in w); n = next(k for k, x in enumerate(w) if most(x[2]) == top)
        late = [x for x in w[n + 1:] if most(x[2]) < top] or [x for x in w[:n] if most(x[2]) < top]
        weak = max(late, key=lambda x: most(x[2]))[0] if late else 'sour' if min(q['dmg'] for q in w[n][2].values()) < top else None
        out.append((move, w[n][0], weak, name, '%s %s.' % (of, says)))
    def deals(m): return sorted({most(h) for _, _, h in attacks(f, m)}) if m in f.moves else []
    for names, name, says in COMMON:
        move = next((m for m in names.split() if deals(m)), None)
        if move and move not in own: add(move, name, says)
    for ground, air, name, says in SPECIAL.get(f.code, []):
        if ground not in own and deals(ground): add(ground, name, says)
        if deals(air) and deals(air) != deals(ground): add(air, 'AIR ' + name if deals(ground) else name, says + (' in the air' if deals(ground) else ''))
    return out

# What they hold or swing that isn't of their own model (mu_hazard_arms.inc): how, which of the file's articles, the part that
# holds it, the article's animation and its frame, all as they are in a match at the still's frame.
HELD = {
    ('Mr', 'SpecialS'): ('ITEM', 2, 42, 0, 12), ('Mr', 'SpecialSAir'): ('ITEM', 2, 42, 1, 12), ('Dr', 'SpecialS'): ('ITEM', 3, 42, 0, 12),
    ('Pe', 'SpecialHiStart'): ('ITEM', 2, 109, 1, 16),
    ('Ns', 'AttackS4'): ('ITEM', 9, 42, -1, 0), ('Ns', 'AttackHi4'): ('YOYO', 10, 42, -1, 0), ('Ns', 'AttackLw4'): ('YOYO', 10, 42, -1, 0),
    ('Kb', 'SpecialS'): ('ITEM', 1, 44, 0, 23), ('Kb', 'SpecialAirS'): ('ITEM', 1, 44, 0, 6), ('Kb', 'SpecialHi2'): ('EFFECT', 0, 44, 0, 23),
    ('Sk', 'SpecialSStart'): ('CHAIN', 3, 26, -1, 0),
    ('Gw', 'Attack11'): ('ITEM', 0, 32, 1, 4), ('Gw', 'Attack100Loop'): ('ITEM', 0, 32, 2, 6), ('Gw', 'AttackLw3'): ('ITEM', 1, 32, 0, 6),
    ('Gw', 'AttackS4'): ('ITEM', 2, 32, 0, 14), ('Gw', 'AttackAirN'): ('ITEM', 3, 1, 0, 20), ('Gw', 'AttackAirB'): ('ITEM', 4, 17, 0, 10),
    ('Gw', 'AttackAirHi'): ('ITEM', 5, 21, 0, 21), ('Gw', 'SpecialHi'): ('UNDER', 9, 0, 0, 3), ('Gw', 'SpecialLwShoot'): ('ITEM', 7, 0, 0, 23),
    ('Gw', 'SpecialS'): ('NUMBER', 6, 32, 0, 1),
}
# Hits that go along a chain, which the fighter's script puts in the hand: how far from it once it is out (measured in a match).
ALONG = {('Sk', 'SpecialSStart'): ((0, 0), (8.98, -0.31), (17.98, -0.30), (28.48, -0.28))}

def main():
    disc = sys.argv[1]; out = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'src/sourceport/game/shim/mu_hazard_moves.h')
    old = open(sys.argv[2] if len(sys.argv) > 2 else out).read() if len(sys.argv) > 2 or os.path.exists(out) else ''
    size = {(m[1], m[2]): [float(x) for x in m[3].split()] for m in re.finditer(r'still (\w\w) (\w+)((?: -?[\d.]+){9})', old)}
    codes = list(KIND); fighters = {c: Fighter(disc, c) for c in codes}
    todo = MOVES + [(c, *m) for c in codes for m in by_rule(fighters[c])]
    rows, pool, missing = [], [], 0
    for n, (code, move, first, weak, name, says) in enumerate(todo):
        f = fighters[code]; i = f.moves[move]; w = attacks(f, i)
        a, b, strong = next(x for x in w if x[0] <= first < x[1])
        same = [x for x in w if x[2] == strong or [(q['dmg'], q['angle'], q['growth'], q['base']) for q in x[2].values()] == [(q['dmg'], q['angle'], q['growth'], q['base']) for q in strong.values()]]
        best = max(((len(h), round(f.reach(i, s, s + 1, h)[0], 2), -s) for a, b, h in same for s in range(int(a), max(int(a) + 1, min(int(b), int(a) + 40)))))
        at = -best[2]
        strong = next(h for a, b, h in same if a <= at < max(a + 1, b))   # as they are then: a hit that grows or moves out is there twice
        if weak == 'sour':   # every hitbox deals what the weakest does
            q = min(strong.values(), key=lambda q: (q['dmg'], q['base'])); late = {k: dict(h, **{x: q[x] for x in ('dmg', 'angle', 'growth', 'fixed', 'base', 'element', 'shield', 'severity', 'sound')}) for k, h in strong.items()}
        else: late = next((x[2] for x in w if weak is not None and x[0] <= weak < x[1]), {})
        missing += (code, move) not in size
        mx, my, mz, wide, high, *cut = size.get((code, move), (0, 6, 0, 16, 16, 0, 0, 0, 0))
        show = list(PARTS.get(code, [0])); f.script(i)
        for t, m, v in f.models:
            if t <= at and m < len(show): show[m] = v
        show += [-1] * (11 - len(show))
        def put(hits):   # Sing deals nothing; from an item, which a piece is, only a hit that hurts does anything: 1%
            got = f.hits_at(i, at, hits)[:4]
            for h, far in zip(got, ALONG.get((code, move), ())): h['at'] = (h['at'][0] + far[0], h['at'][1] + far[1], h['at'][2])
            for h in got: pool.append('{ %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d }' % (round((h['at'][0] - mx)*100), round((h['at'][1] - my)*100), round(h['r']*100), h['dmg'] or 1, h['angle'], h['growth'], h['fixed'], h['base'], h['element'], h['severity'], h['sound']))
            return len(got)
        start = len(pool); a = put(strong); b = put(late)
        rows.append('    /* %d: still %s %s %s */' % (n, code, move, ' '.join('%.2f' % v for v in (mx, my, mz, wide, high, *cut))))
        rows.append('    { "%s", "%s", %d, %d, %d, %d, %d, %d, %d, { %s }, { %s }, { %s }, { %s } },' % (name, says, codes.index(code), i, at, most(strong) >= 25 or (code, move) == ('Pr', 'SpecialLwR'), a, b, start,
                    ', '.join(str(round(v*100)) for v in (mx, my, mz)), ', '.join(str(round(v*100)) for v in (wide, high, *cut)), ', '.join(map(str, show)), 'HZ_HOLDS_%s, %d, %d, %d, %d' % HELD.get((code, move), ('NOTHING', 0, 0, 0, 0))))
    open(out, 'w', newline='\n').write('''/* Hazard Mode's fighter stills, made by tools/hazard_moves.py from the disc's Pl*.dat: change that, not this.
 * A row (HzMove): name, what is said, whose, the animation, its frame, one of the strongest, how many hits, how many weak
 * ones, the first of them, the still's middle, its size and corners, its model's parts, what it holds. A hit (HzMoveHit): x and y from the
 * middle as it faces right, radius, damage, angle, growth, set and base knockback, element, how loud and which sound: a
 * move's strong ones, then its weak ones, both with the fighter in the same pose. Lengths in hundredths.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#ifdef HZ_MOVE_FIGHTERS
%s
#elif defined HZ_MOVE_ROWS
%s
#elif defined HZ_MOVE_HITS
%s
#else
enum { HZ_STILLS = %d };
#endif
''' % ('\n'.join('    { Ft_Kind_%s, "%s", %d, %d, "%s" },' % (KIND[c], c, *LACKS.get(c, (0, 0)), OWNER[c].replace('The ', '').upper()) for c in codes), '\n'.join(rows), '\n'.join('    ' + ', '.join(pool[k:k + 3]) + ',' for k in range(0, len(pool), 3)), len(todo)))
    assert not set(HELD) - {(c, m) for c, m, *_ in todo}, set(HELD) - {(c, m) for c, m, *_ in todo}
    print(len(todo), 'stills', len(pool), 'hits;', missing, 'without a size yet; with a weak hit', sum(m[3] is not None for m in todo))
if __name__ == '__main__': main()
