# SPDX-License-Identifier: GPL-2.0-or-later
"""The takes: every example on Training CE's event menu's television, recorded in the event itself (README.md).

name: the event played (record.py's list), the random seed, the frames shown (Slippi's: 0 is GO), how fast (1: as it was
played), the frames its end stays, the part of the picture (how much larger, and around where in it), the captions by frame,
and the controller: from each frame on, buttons (A B X Y Z L R S, D and a way for the D-pad) and sticks (sx sy cx cy, -100
to 100), nothing where nothing is said. "@ frame port x y facing" puts a player there first.
"""

def multishine(wait, again):   # shine, jump out of it, shine the first frame in the air
    s, t = ["60 B sy=-100", "62", "64 X", "65"], 64 + again
    while t < 150:
        s += ["%d B sy=-100" % t, "%d" % (t + 2), "%d X" % (t + wait), "%d" % (t + wait + 1)]
        t += wait + again
    return s


def ledgestall(first, every):   # let go of the ledge, Up-B, grab it again
    s = []
    for t in range(first, 360, every):
        s += ["%d sx=-100" % t, "%d B sy=60" % (t + 1), "%d" % (t + 4)]
    return s


TAKES = {
    "lab": dict(event="lab", seed=1, frames=(40, 185), rate=1, rest=40, view=(1.4, 0.47, 0.5),
        say=[(40, "Save any moment"), (66, "Try something"), (126, "Load it, try again")],
        pads=["@ 30 0 -8 0 1", "@ 30 1 6 0 -1", "50 DR", "62", "84 cx=100", "88", "146 DL", "150"]),
    "wavedash": dict(event="wavedash", seed=1, frames=(42, 100), rate=0.5, rest=40, view=(1.5, 0.33, 0.6),
        say=[(42, "Jump, airdodge down"), (63, "Slide")],
        pads=["60 Y", "61", "63 L sx=74 sy=-42", "70"]),
    "ledgedash": dict(event="ledgedash", seed=1, frames=(42, 94), rate=0.5, rest=40, view=(1.4, 0.36, 0.5),
        say=[(42, "Let go of the ledge"), (61, "Jump"), (65, "Airdodge on stage")],
        pads=["60 sx=-100", "61", "62 Y sx=60", "64 sx=60", "66 L sx=90 sy=-40", "71"]),
    "lcancel": dict(event="lcancel", seed=1, frames=(44, 104), rate=0.6, rest=40, view=(1.4, 0.33, 0.55),
        say=[(44, "Attack in the air"), (74, "L as you land"), (86, "Move twice as soon")],
        pads=["60 Y sx=40", "62 sx=40", "66 A", "69", "75 L", "76 L sy=-100", "79"]),
    "floatcancel": dict(event="floatcancel", seed=1, frames=(44, 124), rate=0.6, rest=40, view=(1.5, 0.33, 0.6),
        say=[(44, "Float low"), (77, "Attack"), (94, "Let go to land at once")],
        pads=["60 X sy=-100", "68 X sx=80", "78 X A sx=80", "81 X sx=80", "94"]),
    "sweetspot": dict(event="sweet_fox", seed=1, frames=(-72, 22), rate=0.7, rest=40, view=(1, 0.5, 0.5),
        say=[(-72, "Side-B at the ledge's height"), (-8, "Grab it under his sword")],
        pads=["-122 sx=100", "-69 Y sx=100", "-66 sx=100", "-27 B sx=100", "-23 sx=100", "-15"]),
    "sweetspot_falco": dict(event="sweet_falco", seed=4, frames=(-80, 14), rate=0.7, rest=40, view=(1, 0.5, 0.5),
        say=[(-80, "Side-B at the ledge's height"), (-18, "Grab it under his sword")],
        pads=["-122 sx=100", "-77 Y sx=100", "-74 sx=100", "-34 B sx=100", "-30 sx=100", "-22"]),
    "laserland": dict(event="laser_fox", seed=1, frames=(46, 108), rate=0.6, rest=40, view=(1, 0.5, 0.5),
        say=[(46, "Jump twice"), (82, "Laser at the top"), (94, "Land on top at once")],
        pads=["60 Y", "61", "68 Y", "70", "86 B", "88"]),
    "laserland_falco": dict(event="laser_falco", seed=1, frames=(46, 118), rate=0.6, rest=40, view=(1, 0.5, 0.5),
        say=[(46, "Jump twice"), (92, "Laser at the top"), (104, "Land on top at once")],
        pads=["60 Y", "61", "71 Y", "73", "96 B", "98"]),
    "combo": dict(event="combo", seed=1, frames=(50, 152), rate=0.8, rest=40, view=(1.2, 0.5, 0.45),
        say=[(50, "Start it"), (84, "Follow"), (112, "Finish it")],
        pads=["20 L", "22 L DU", "24 L", "26 L DU", "28 L", "30 L DU", "32", "60 Z", "63", "76 sy=100", "80", "110 Y",
              "113 Y", "114 A sy=100", "117"]),
    "techchase": dict(event="techchase", seed=1, frames=(-118, -35), rate=0.8, rest=40, view=(1, 0.5, 0.5),
        say=[(-118, "He techs away"), (-98, "See it, chase it"), (-70, "Grab")],
        pads=["-93 sx=100", "-79 sx=100 Z", "-76", "-52 A", "-49"]),
    "edgeguard": dict(event="edgeguard", seed=1, frames=(-72, 40), rate=0.8, rest=40, view=(1, 0.5, 0.5),
        say=[(-72, "He is coming back"), (-40, "Go out to meet him"), (-4, "Finish it")],
        pads=["-38 Y sx=100", "-32 sx=100", "-3 A sx=100", "0 sx=0"]),
    "onshield": dict(event="onshield", seed=1, frames=(40, 118), rate=0.6, rest=40, view=(1.3, 0.5, 0.55),
        say=[(40, "Hit the shield"), (78, "Stay safe after it")],
        pads=["50 sx=100", "54 Y sx=100", "56 sx=100", "67", "68 A", "69 sx=100", "74 sx=100 sy=-100", "77 L sx=100",
              "81", "90 B sy=-100", "93"]),
    "powershield": dict(event="powershield", seed=1, frames=(-123, -68), rate=0.7, rest=40, view=(1.3, 0.45, 0.5),
        say=[(-123, "Watch the laser"), (-99, "Shield as it arrives"), (-89, "Send it back")],
        pads=["-97 L", "-92"]),
    "reversal": dict(event="reversal", seed=1, frames=(-52, 50), rate=0.8, rest=40, view=(1.5, 0.48, 0.5),
        say=[(-52, "Shield his attack"), (-3, "Hit back out of shield")],
        pads=["-40 L", "-2 L Y", "0 L sx=100", "3 A", "5 sx=60", "20"]),
    "shielddrop": dict(event="shielddrop", seed=1, frames=(-58, 50), rate=0.7, rest=40, view=(1.5, 0.45, 0.42),
        say=[(-58, "Shield on the platform"), (-14, "Stick down, still shielding"), (-1, "Hit him from above")],
        pads=["-110 DL", "-105", "-100 DL", "-95", "-90 DL", "-85", "-50 L", "-12 L sy=-54", "-8 sx=100", "-2 Y sx=100",
              "-1 sx=100", "0 A", "2 sx=100", "25"]),
    "grabmash": dict(event="grabmash", seed=1, frames=(-90, 10), rate=1, rest=40, view=(1.5, 0.47, 0.5),
        say=[(-90, "He grabs you"), (-61, "Mash everything"), (-35, "Free")],
        pads=["-60 X sx=-100", "-59", "-58 Y sx=100", "-57", "-56 A sx=-100", "-55", "-54 B sx=100", "-53",
              "-52 X sx=-100", "-51", "-50 Y sx=100", "-49", "-48 A sx=-100", "-47", "-46 B sx=100", "-45",
              "-44 X sx=-100", "-43", "-42 Y sx=100", "-41", "-40 A sx=-100", "-39", "-38 B sx=100", "-37",
              "-36 X sx=-100", "-35", "-34 Y sx=100", "-33", "-32 A sx=-100", "-31"]),
    "sdi": dict(event="sdi", seed=1, frames=(80, 152), rate=0.5, rest=40, view=(1.2, 0.5, 0.4),
        say=[(80, "Up-air's first hit"), (111, "Flick the stick out"), (124, "The second misses")],
        pads=["112 sx=100", "113", "114 sx=100", "115", "116 sx=100", "117 sx=60", "150"]),
    "waveshine": dict(event="waveshine", seed=3, frames=(-66, 36), rate=0.5, rest=40, view=(1.4, 0.47, 0.5),
        say=[(-66, "Fox shines you"), (-32, "Flick the stick away"), (-3, "Shield his next one")],
        pads=["-31 sx=100", "-30", "-29 sx=100", "-28 cx=100", "-26", "-3 L", "40"]),
    "slideoff": dict(event="slideoff", seed=1, frames=(170, 250), rate=0.6, rest=40, view=(1, 0.5, 0.5),
        say=[(170, "He hits the platform"), (198, "Hold toward the edge"), (210, "Fall off and hit back")],
        pads=["198 sx=100 cy=-100", "209 sx=-100", "211 A sx=-100", "214 sx=-100", "235"]),
    "amsah": dict(event="amsah", seed=1, frames=(14, 106), rate=0.6, rest=40, view=(1, 0.5, 0.5),
        say=[(14, "Marth hits you with Up-B"), (49, "C-stick down, and tech"), (66, "Still on the ground")],
        pads=["20 DU", "23", "50 cy=-100 sx=-40 sy=-70", "54 cy=-100 L sx=-40 sy=-70", "60 cy=-100 sx=-40 sy=-70", "90"]),
    "ledgetech": dict(event="ledgetech", seed=1, frames=(16, 102), rate=0.6, rest=40, view=(1, 0.5, 0.5),
        say=[(16, "Recover low"), (67, "Tech against the wall"), (84, "Try the ledge again")],
        pads=["0 sx=60", "14 B sy=60", "17", "48 sx=75 sy=26", "62 sx=100", "68 L sx=100", "69 sx=100", "73", "90"]),
    "counter": dict(event="counter", seed=1, frames=(30, 122), rate=0.6, rest=40, view=(1, 0.5, 0.5),
        say=[(30, "He counters your recovery"), (89, "Tech against the wall")],
        pads=["0 sx=-60", "14 B sy=60", "17", "48 sx=-75 sy=40", "78 sx=-100", "90 L sx=-100", "94", "95 sx=-75 sy=-70",
              "96", "97 sx=-75 sy=-70", "110"]),
    "sheik": dict(event="sheik", seed=1, frames=(-92, 36), rate=0.7, rest=40, view=(1.4, 0.45, 0.5),
        say=[(-92, "Tech in place"), (-3, "Shine the first frame you can")],
        pads=["-30 L", "-26", "0 B sy=-100", "4"]),
    "dthrow": dict(event="dthrow", seed=4, frames=(-100, 12), rate=0.7, rest=40, view=(1, 0.5, 0.5),
        say=[(-100, "He throws you up"), (-28, "Airdodge away"), (-8, "The knee misses")],
        pads=["-66 sx=60", "-34", "-26 sy=100", "-25 L sy=100", "-24 L R sy=100", "-21"]),
    "eggs": dict(event="eggs", seed=1, frames=(-6, 102), rate=1, rest=40, view=(1, 0.5, 0.5),
        say=[(-6, "Find the egg"), (48, "Hit it hard"), (68, "On to the next")],
        pads=["0 sx=100", "51 Y sx=100", "52 A sy=100", "55"]),
    "slalom": dict(event="slalom", seed=1, frames=(-4, 170), rate=1, rest=0, view=(1, 0.5, 0.5),
        say=[(-4, "Around and back")],
        pads=["-20 sx=50", "-2 sx=0", "4 sx=100", "12 sx=-100", "31 sx=100", "85 sx=-100", "128 sx=100", "169"]),
    "shined": dict(event="shined_fox", seed=1, frames=(50, 146), rate=1, rest=10, view=(1.7, 0.3, 0.58),
        say=[(50, "Shine, jump, shine")],
        pads=multishine(5, 3)),
    "shined_falco": dict(event="shined_falco", seed=1, frames=(50, 146), rate=1, rest=10, view=(1.7, 0.3, 0.58),
        say=[(50, "Shine, jump, shine")],
        pads=multishine(5, 5)),
    "reaction": dict(event="reaction", seed=1, frames=(110, 206), rate=1, rest=40, view=(1.7, 0.5, 0.5),
        say=[(110, "Wait for it"), (163, "Now")],
        pads=["177 A", "183"]),
    "underfire": dict(event="underfire", seed=1, frames=(110, 184), rate=1, rest=2, view=(1.3, 0.35, 0.5),
        say=[(110, "Drop, Up-B, grab again")],
        pads=ledgestall(113, 37)),
}
