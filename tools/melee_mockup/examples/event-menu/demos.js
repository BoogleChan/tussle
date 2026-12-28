// SPDX-License-Identifier: GPL-2.0-or-later
// The 28 events of Training CE (training_ce/src/events.c), sorted into tabs, and what the window shows of each: a short
// scene the disc's own fighters play with their own animations. Distances are the game's units, times its frames.
"use strict";
// who may play, by the character select's order: Falcon 0 DK 1 Fox 2 G&W 3 Kirby 4 Bowser 5 Link 6 Luigi 7 Mario 8 Marth 9 Mewtwo 10 Ness 11
// Peach 12 Pikachu 13 Ice Climbers 14 Jigglypuff 15 Samus 16 Yoshi 17 Zelda 18 Falco 19 Young Link 20 Dr. Mario 21 Roy 22 Pichu 23 Ganondorf 24
const SPACIES = [2, 19];
const R = 1, L = -1;   // facing
const flat = [[-60, 60, 0]];
const EV = {
lab: {n: "Training Lab", d: ["Free practice with", "complete control."], p: "1-4", own: 1, demo: {w: 70, cx: 2, len: 190, stage: flat,
  a: {who: "Fox", seq: [[0, "Wait1"], [54, "Dash"], [66, "AttackS4"], [106, "Wait1"], [122, "Wait1"]], path: [[0, -16, 0], [54, -16, 0], [66, 0, 0, "l"], [121, 0, 0], [122, -16, 0, "j"]]},
  b: {who: "Marth", face: L, seq: [[0, "Wait1"], [78, "DamageFlyN"], [122, "Wait1"]], path: [[0, 12, 0], [78, 12, 0], [98, 36, 12, "o"], [121, 48, 2, "d"], [122, 12, 0, "j"]]},
  pad: [[14, 30, "dr"], [54, 66, [1, 0]], [66, 72, "a"], [116, 126, "dl"]], fx: [[78, "hit", 9, 9], [122, "load"]], say: [[0, "Save any moment"], [44, "Try something"], [112, "Load it, try again"]]}},
wavedash: {n: "Wavedash Training", d: ["Practice timing your wavedash,", "a fundamental movement technique."], p: "1-4", own: 1, demo: {w: 60, len: 110, rate: .5, stage: flat,
  a: {who: "Fox", seq: [[0, "Wait1"], [20, "Landing", {r: 2}], [24, "JumpF"], [26, "EscapeAir"], [28, "Landing"], [58, "Wait1"]], path: [[0, -18, 0], [24, -18, 0], [26, -17, 2.2, "l"], [28, -14, 0, "l"], [56, 14, 0, "o"]]},
  pad: [[20, 24, "y"], [25, 29, "l"], [24, 34, [.8, -.6]]], say: [[0, "Jump"], [25, "Airdodge into the floor"], [44, "Slide"]]}},
ledgedash: {n: "Ledgedash Training", d: ["Practice Ledgedashes!", "Use D-Pad to change ledge."], p: "1-4", own: 1, demo: {w: 60, cx: 8, cy: -7, len: 130, rate: .5, stage: [[0, 60, 0, "ledge"]],
  a: {who: "Fox", seq: [[0, "CliffWait"], [29, "Fall"], [32, "JumpAerialF"], [44, "EscapeAir"], [48, "Landing"], [78, "Wait1"]], path: [[0, 0, 0], [28, 0, 0], [29, -4, -13, "j"], [32, -5, -15, "d"], [44, -2, 3, "o"], [48, 4, 0, "l"], [74, 24, 0, "o"]]},
  pad: [[28, 32, [-1, 0]], [32, 36, "y"], [32, 43, [.5, .5]], [44, 48, "l"], [44, 54, [.9, -.4]]], say: [[0, "Let go of the ledge"], [31, "Jump"], [43, "Airdodge on stage"]]}},
lcancel: {n: "L-Cancel Training", d: ["Practice L-Cancelling on", "a stationary CPU."], p: "1-4", own: 1, demo: {w: 60, len: 120, rate: .6, stage: flat,
  a: {who: "Fox", seq: [[0, "Wait1"], [16, "Landing", {r: 2}], [19, "JumpF"], [24, "AttackAirN"], [46, "LandingAirN", {r: 3.6}], [55, "Wait1"]], path: [[0, -18, 0], [19, -18, 0], [32, -9, 11, "o"], [46, 0, 0, "d"], [47, 0, 0]]},
  b: {who: "Marth", face: L, seq: [[0, "Wait1"], [30, "DamageN2"], [54, "Wait1"]], path: [[0, 9, 0], [30, 9, 0], [44, 13, 0, "o"]]},
  pad: [[16, 18, "y"], [24, 28, "a"], [41, 47, "l"]], fx: [[30, "hit", 4, 11], [46, "ring", 0, 0]], say: [[0, "Attack in the air"], [38, "L as you land"], [54, "Move twice as soon"]]}},
floatcancel: {n: "Float Cancel Training", d: ["Practice Peach's most important", "technique!"], p: "1", who: [12], demo: {w: 62, len: 120, rate: .6, stage: flat, cy: 3,
  a: {who: "Peach", seq: [[0, "Wait1"], [14, "Landing", {r: 2}], [18, "Fuwafuwa"], [34, "AttackAirF"], [56, "LandingAirF", {r: 2}], [71, "Wait1"]], path: [[0, -18, 0], [18, -18, 0], [22, -16, 4, "o"], [52, 2, 4, "l"], [56, 4, 0, "d"]]},
  b: {who: "Marth", face: L, seq: [[0, "Wait1"], [48, "DamageFlyN"], [92, "Wait1"]], path: [[0, 14, 0], [48, 14, 0], [66, 34, 14, "o"], [84, 50, 0, "d"], [92, 60, 0]]},
  pad: [[14, 52, "x"], [16, 24, [0, -1]], [22, 50, [1, 0]], [34, 38, "a"]], fx: [[48, "hit", 8, 13]], say: [[0, "Float low"], [32, "Attack"], [51, "Let go to land at once"]]}},
sweetspot: {n: "Side-B Sweetspot", d: ["Use a sweetspot Side-B to avoid Marth's", "down-tilt and grab the ledge!"], p: "1", who: SPACIES, vs: [9], demo: {w: 84, cx: -14, cy: -7, len: 130, rate: .7, stage: [[0, 60, 0, "ledge"]],
  a: {who: "Fox", seq: [[0, "Fall"], [14, "SpecialAirSStart"], [34, "SpecialAirS"], [40, "CliffCatch"], [48, "CliffWait"]], path: [[0, -44, 2], [14, -42, -4, "d"], [34, -40, -8, "l"], [39, -7, -10, "l"], [40, 0, 0, "j"]]},
  b: {who: "Marth", face: L, seq: [[0, "Wait1"], [34, "AttackLw3"], [84, "Wait1"]], path: [[0, 9, 0]]},
  pad: [[13, 18, "b"], [12, 22, [1, 0]]], say: [[0, "Side-B at the ledge's height"], [40, "Grab it under his sword"]]}},
laserland: {n: "Laser Land Training", d: ["Use a laser to board platforms", "instantly!"], p: "1", who: SPACIES, demo: {w: 72, cx: 2, cy: 5, len: 110, rate: .6, stage: [[-60, 60, 0], [-14, 22, 20, "plat"]],
  a: {who: "Fox", seq: [[0, "Wait1"], [18, "Landing", {r: 2}], [21, "JumpF"], [28, "SpecialAirNStart"], [33, "SpecialAirNLoop"], [38, "Landing", {r: 2}], [52, "Wait1"]], path: [[0, 0, 0], [21, 0, 0], [38, 2, 20, "o"]]},
  pad: [[18, 24, "y"], [27, 31, "b"]], fx: [[34, "laser", 6, 26, 2.6, "red"]], say: [[0, "Jump"], [26, "Laser as you rise"], [38, "Land on top at once"]]}},
combo: {n: "Combo Training", d: ["L+DPad adjusts percent.", "DPad down moves the CPU."], p: "1-4", own: 1, vs: 1, demo: {w: 88, cx: 2, len: 130, rate: .8, stage: flat,
  a: {who: "Fox", seq: [[0, "Wait1"], [14, "AttackHi3"], [38, "Landing", {r: 2}], [41, "JumpF"], [52, "AttackAirHi"], [84, "Landing"], [98, "Wait1"]], path: [[0, -6, 0], [41, -6, 0], [60, 1, 25, "o"], [84, 4, 0, "d"]]},
  b: {who: "Marth", face: L, seq: [[0, "Wait1"], [20, "DamageFlyHi"], [62, "DamageFlyHi"]], path: [[0, 3, 0], [20, 3, 0], [44, 5, 34, "o"], [62, 6, 30, "d"], [90, 10, 90, "o"]]},
  pad: [[14, 18, "a"], [14, 18, [0, .6]], [38, 42, "y"], [52, 58, [0, 1]], [52, 56, "a"]], fx: [[20, "hit", 2, 12], [62, "hit", 5, 36]], say: [[0, "Start it"], [40, "Follow"], [58, "Finish it"]]}},
techchase: {n: "Techchase Training", d: ["Practice chasing techs! A", "useful tool to extend combos."], p: "1-4", own: 1, vs: 1, demo: {w: 74, cx: 2, len: 140, rate: .8, stage: flat,
  a: {who: "Fox", seq: [[0, "Wait1"], [34, "Dash"], [52, "Catch"], [62, "CatchWait"], [92, "CatchAttack"], [112, "CatchWait"]], path: [[0, -20, 0], [34, -20, 0], [52, 11, 0, "l"], [62, 14, 0, "o"]]},
  b: {who: "Falco", face: L, seq: [[0, "DamageFlyN"], [12, "PassiveStandB"], [52, "Wait1"], [60, "DamageN2", {hold: 1}]], path: [[0, -4, 10], [12, 0, 0, "d"], [46, 24, 0, "l"]]},
  pad: [[34, 50, [1, 0]], [52, 56, "z"], [92, 96, "a"]], fx: [[96, "hit", 21, 9]], say: [[0, "He techs away"], [30, "See it, chase it"], [52, "Grab"]]}},
edgeguard: {n: "Edgeguard Training", d: ["Finish off the enemy", "after you hit them offstage!"], p: "1", vs: [2, 19, 18, 0, 9], demo: {w: 100, cx: 20, cy: -10, len: 130, rate: .8, stage: [[-60, 0, 0, "ledge"]],
  a: {who: "Fox", face: L, seq: [[0, "Wait1"], [20, "JumpF"], [34, "AttackAirB"], [60, "Fall"]], path: [[0, -10, 0], [20, -10, 0], [36, 14, 8, "o"], [74, 24, -60, "d"]]},
  b: {who: "Falco", face: L, seq: [[0, "Fall"], [14, "SpecialAirSStart"], [32, "SpecialAirS"], [40, "DamageFlyN"]], path: [[0, 56, 14], [14, 52, 10, "d"], [32, 48, 6, "l"], [40, 27, 6, "l"], [74, 74, -30, "d"]]},
  pad: [[20, 24, "y"], [22, 32, [1, 0]], [34, 38, "a"], [34, 40, [1, 0]]], fx: [[40, "hit", 23, 14]], say: [[0, "He is coming back"], [22, "Go out to meet him"], [40, "Finish it"]]}},
onshield: {n: "Attack on Shield", d: ["Practice attacks on a shielding opponent", "Pause to change their OoS option."], p: "1-4", own: 1, vs: 1, demo: {w: 62, cx: -3, len: 130, rate: .6, stage: flat,
  a: {who: "Fox", seq: [[0, "Wait1"], [14, "JumpF"], [20, "AttackAirN"], [42, "LandingAirN", {r: 3.6}], [51, "SpecialLwStart"], [55, "SpecialLwLoop"], [68, "SpecialLwEnd"], [86, "Wait1"]], path: [[0, -20, 0], [14, -20, 0], [28, -9, 10, "o"], [42, -1, 0, "d"]]},
  b: {who: "Marth", face: L, seq: [[0, "GuardOn"], [8, "Guard"], [28, "GuardDamage"], [48, "Guard"], [53, "GuardDamage"], [73, "Guard"]], path: [[0, 9, 0], [28, 9, 0], [40, 11, 0, "o"]]},
  pad: [[14, 17, "y"], [20, 24, "a"], [38, 43, "l"], [51, 56, "b"], [50, 57, [0, -1]]], fx: [[0, "shield", 1, 130, "b"], [28, "hit", 3, 10], [51, "shine", 4, 18]], say: [[0, "Hit the shield"], [44, "Stay safe after it"]]}},
powershield: {n: "Powershield Training", d: ["Powershield Falco's laser!"], p: "1", own: 1, vs: [19], demo: {w: 74, len: 110, rate: .7, stage: flat,
  a: {who: "Fox", seq: [[0, "Wait1"], [40, "GuardOn"], [48, "Guard"], [58, "GuardOff"], [73, "Wait1"]], path: [[0, -22, 0]]},
  b: {who: "Falco", face: L, seq: [[0, "Wait1"], [14, "SpecialNStart"], [21, "SpecialNLoop"], [45, "SpecialNEnd"], [66, "Wait1"]], path: [[0, 24, 0]]},
  pad: [[39, 48, "l"]], fx: [[25, "laser", 16, 9, -2.2, "blue", 41], [40, "shield", .8, 58, "a"], [41, "flash", -18, 9], [41, "laser", -16, 9, 2.6, "blue", 58]], say: [[0, "Watch the laser"], [36, "Shield as it arrives"], [44, "Send it back"]]}},
reversal: {n: "Reversal Training", d: ["Practice OoS punishes! DPad left/right", "moves characters closer and further apart."], p: "1", own: 1, vs: 1, demo: {w: 64, len: 130, rate: .8, stage: flat,
  a: {who: "Fox", seq: [[0, "Guard"], [28, "GuardDamage"], [46, "Guard"], [50, "Landing", {r: 2}], [53, "AttackHi4"], [96, "Wait1"]], path: [[0, -10, 0], [28, -10, 0], [40, -12, 0, "o"], [53, -12, 0], [60, 0, 0, "o"]]},
  b: {who: "Marth", face: L, seq: [[0, "Wait1"], [16, "AttackS4"], [60, "DamageFlyHi"]], path: [[0, 12, 0], [60, 12, 0], [92, 26, 80, "o"]]},
  pad: [[0, 50, "l"], [50, 53, "y"], [53, 57, "a"], [52, 58, [0, 1]]], fx: [[0, "shield", 1, 50, "a"], [28, "hit", -7, 9], [60, "hit", 8, 14]], say: [[0, "Shield his attack"], [48, "Hit back out of shield"]]}},
shielddrop: {n: "Shield Drop Training", d: ["Counter with a shield-drop aerial!", "DPad left/right moves players apart."], p: "1", own: 1, vs: 1, demo: {w: 76, cx: 2, cy: 6, len: 130, rate: .7, stage: [[-60, 60, 0], [-22, 18, 22, "plat"]],
  a: {who: "Fox", face: L, seq: [[0, "Guard"], [32, "GuardDamage"], [44, "Pass"], [50, "AttackAirB"], [74, "LandingAirB", {r: 2}], [90, "Wait1"]], path: [[0, 0, 22], [44, 0, 22], [74, 1, 0, "d"]]},
  b: {who: "Marth", face: L, seq: [[0, "Wait1"], [22, "AttackAirHi"], [58, "DamageFlyN"]], path: [[0, 12, 0], [22, 12, 0], [32, 11, 8, "o"], [44, 11, 0, "d"], [58, 11, 0], [84, 52, 12, "o"], [97, 70, 0, "d"]]},
  pad: [[0, 44, "l"], [42, 48, [-.6, -.7]], [50, 54, "a"], [50, 56, [1, 0]]], fx: [[0, "shield", 1, 44, "a"], [32, "hit", 4, 22], [58, "hit", 8, 11]], say: [[0, "Shield on the platform"], [42, "Stick down, still shielding"], [50, "Hit him from above"]]}},
grabmash: {n: "Grab Mash Training", d: ["Mash buttons to escape the grab", "as quickly as possible!"], p: "1", own: 1, vs: [9], demo: {w: 50, len: 130, stage: flat,
  a: {who: "Fox", seq: [[0, "Wait1"], [20, "CapturePulledHi"], [32, "CaptureWaitHi"], [84, "CaptureCut"], [114, "Wait1"]], path: [[0, -9, 0], [20, -9, 0], [28, -3, 0, "o"], [84, -3, 0], [100, -14, 0, "o"]]},
  b: {who: "Marth", face: L, seq: [[0, "Wait1"], [12, "Catch"], [32, "CatchWait"], [84, "CaptureCut"], [114, "Wait1"]], path: [[0, 9, 0], [84, 9, 0], [100, 16, 0, "o"]]},
  pad: [[34, 82, "mash"]], say: [[0, "He grabs you"], [32, "Mash everything"], [84, "Free"]]}},
sdi: {n: "SDI Training", d: ["Use Smash DI to escape", "Fox's up-air!"], p: "1", own: 1, vs: [2], demo: {w: 80, cx: 12, len: 120, rate: .5, stage: flat,
  a: {who: "Marth", seq: [[0, "DamageFlyHi", {f: 20}], [22, "DamageHi2"], [34, "Fall"], [74, "Landing"], [94, "Wait1"]], path: [[0, 0, 24], [22, 1, 21, "l"], [23, 5, 21, "l"], [26, 5, 21], [27, 10, 21, "l"], [30, 10, 21], [31, 15, 21, "l"], [40, 24, 22, "o"], [74, 30, 0, "d"]]},
  b: {who: "Fox", seq: [[0, "JumpF"], [14, "AttackAirHi"], [54, "Fall"], [66, "Landing"], [84, "Wait1"]], path: [[0, -6, 0], [22, -2, 12, "o"], [36, 0, 13, "o"], [66, 2, 0, "d"]]},
  pad: [[22, 24, [1, 0]], [26, 28, [1, 0]], [30, 32, [1, 0]]], fx: [[22, "hit", 2, 26]], say: [[0, "Up-air's first hit"], [21, "Flick the stick out"], [36, "The second misses"]]}},
waveshine: {n: "Waveshine SDI", d: ["Use Smash DI to get out", "of Fox's waveshine!"], p: "1", who: [21, 8, 5, 12, 17, 1, 0, 24, 11, 16, 18, 6], vs: [2], demo: {w: 92, cx: 7, len: 120, rate: .5, stage: flat,
  a: {who: "Peach", face: L, seq: [[0, "Wait1"], [22, "DamageN2"], [46, "Wait1"]], path: [[0, 4, 0], [22, 4, 0], [23, 9, 0, "l"], [26, 9, 0], [27, 15, 0, "l"], [46, 30, 0, "o"]]},
  b: {who: "Fox", seq: [[0, "Dash"], [18, "SpecialLwStart"], [22, "SpecialLwLoop"], [28, "JumpF"], [31, "EscapeAir"], [34, "Landing"], [56, "Wait1"]], path: [[0, -26, 0], [18, -6, 0, "l"], [28, -6, 0], [31, -5, 2, "l"], [34, -2, 0, "l"], [56, 10, 0, "o"]]},
  pad: [[22, 24, [1, 0]], [26, 28, [1, 0]]], fx: [[18, "shine", -6, 28, "b"], [22, "hit", 0, 8]], say: [[0, "Fox shines you"], [21, "Flick the stick away"], [34, "Out of his reach"]]}},
slideoff: {n: "Slide-Off Training", d: ["Use Slide-Off DI to slide off", "the platform and counter attack!"], p: "1", own: 1, vs: [9], demo: {w: 76, cx: 2, cy: 6, len: 130, rate: .6, stage: [[-60, 60, 0], [-24, 10, 22, "plat"]],
  a: {who: "Fox", seq: [[0, "Wait1"], [30, "DamageN2"], [40, "MissFoot"], [46, "AttackAirB"], [72, "LandingAirB", {r: 2}], [88, "Wait1"]], path: [[0, 2, 22], [30, 2, 22], [40, 12, 22, "l"], [72, 16, 0, "d"]]},
  b: {who: "Marth", seq: [[0, "Wait1"], [20, "AttackAirHi"], [54, "DamageFlyN"]], path: [[0, 4, 0], [20, 4, 0], [30, 5, 8, "o"], [42, 5, 0, "d"], [54, 5, 0], [80, -36, 14, "o"], [95, -60, 0, "d"]]},
  pad: [[30, 42, [1, 0]], [46, 50, "a"], [46, 52, [-1, 0]]], fx: [[30, "hit", 4, 24], [54, "hit", 9, 13]], say: [[0, "He hits the platform"], [29, "Hold toward the edge"], [45, "Fall off and hit back"]]}},
amsah: {n: "Amsah-Tech Training", d: ["Taunt to have Marth Up-B,", "then ASDI down and tech!"], p: "1", own: 1, vs: [9], demo: {w: 74, len: 120, rate: .6, stage: flat,
  a: {who: "Fox", seq: [[0, "Wait1"], [25, "DamageFlyN"], [32, "Passive"], [58, "Wait1"]], path: [[0, -4, 0], [25, -4, 0], [28, -6, 1.5, "l"], [32, -8, 0, "l"]]},
  b: {who: "Marth", face: L, seq: [[0, "Wait1"], [20, "SpecialHi"], [60, "Fall"], [76, "Landing"], [100, "Wait1"]], path: [[0, 7, 0], [24, 5, 0, "l"], [44, 0, 34, "o"], [76, 0, 0, "d"], [77, 0, 0]]},
  pad: [[24, 34, "cd"], [27, 33, "l"]], fx: [[25, "hit", 0, 9]], say: [[0, "Marth hits you with Up-B"], [23, "C-stick down, and tech"], [38, "Still on the ground"]]}},
ledgetech: {n: "Ledgetech Training", d: ["Practice ledgeteching", "Falco's down-smash!"], p: "1", own: 1, vs: [19], demo: {w: 72, cx: -4, cy: -14, len: 120, rate: .6, stage: [[0, 60, 0, "ledge"]],
  a: {who: "Fox", seq: [[0, "SpecialHiHoldAir", {f: 10}], [22, "SpecialHi"], [32, "PassiveWall"], [58, "Fall"]], path: [[0, -22, -26], [22, -22, -26], [32, -6, -10, "l"], [52, -7, -10], [90, -14, -50, "d"]]},
  b: {who: "Falco", face: L, seq: [[0, "Wait1"], [24, "AttackLw4"], [74, "Wait1"]], path: [[0, 9, 0]]},
  pad: [[20, 30, [.7, .7]], [29, 34, "l"], [30, 38, [1, 0]]], fx: [[31, "hit", -2, -3], [32, "ring", -3, -6]], say: [[0, "Recover low"], [26, "Tech against the wall"], [40, "Try the ledge again"]]}},
counter: {n: "Ledgetech Marth Counter", d: ["Practice ledgeteching", "Marth's counter!"], p: "1", who: SPACIES, vs: [9], demo: {w: 72, cx: -4, cy: -14, len: 130, rate: .6, stage: [[0, 60, 0, "ledge"]],
  a: {who: "Fox", seq: [[0, "SpecialHiHoldAir", {f: 10}], [22, "SpecialHi"], [36, "PassiveWall"], [62, "Fall"]], path: [[0, -24, -26], [22, -24, -26], [30, -6, -9, "l"], [56, -7, -9], [92, -14, -50, "d"]]},
  b: {who: "Marth", face: L, seq: [[0, "Wait1"], [18, "SpecialLw"], [30, "SpecialLwHit"], [66, "Wait1"]], path: [[0, 8, 0]]},
  pad: [[20, 30, [.7, .7]], [32, 38, "l"], [30, 40, [1, 0]]], fx: [[30, "flash", 4, 10], [35, "hit", -2, -2], [36, "ring", -3, -6]], say: [[0, "He counters your recovery"], [30, "Tech against the wall"]]}},
sheik: {n: "Escape Sheik Techchase", d: ["Practice escaping the tech chase with a", "frame perfect shine or jab SDI!"], p: "1", who: [17, 0, 19, 2, 13], vs: [25], demo: {w: 66, cx: -6, len: 130, rate: .7, stage: flat,
  a: {who: "Fox", seq: [[0, "DamageFlyN"], [10, "Passive"], [36, "SpecialLwStart"], [40, "SpecialLwLoop"], [60, "SpecialLwEnd"], [78, "Wait1"]], path: [[0, 0, 8], [10, 4, 0, "d"]]},
  b: {who: "Sheik", seq: [[0, "Wait"], [18, "Dash"], [32, "CatchDash"], [39, "Wait"]], path: [[0, -26, 0], [18, -26, 0], [32, -8, 0, "l"], [38, -4, 0, "o"], [58, -24, 0, "o"]]},
  pad: [[8, 13, "l"], [35, 39, "b"], [34, 41, [0, -1]]], fx: [[36, "shine", 4, 60, "a"], [38, "hit", 1, 8]], say: [[0, "Tech in place"], [28, "Shine the first frame you can"]]}},
dthrow: {n: "Escape DThrow Knee", d: ["Airdodge out of Falcon's down", "throw knee kill confirm!"], p: "1", who: [12, 8, 21, 7, 10, 18, 14, 9], vs: [0], demo: {w: 96, cx: 12, cy: 2, len: 130, rate: .7, stage: flat,
  a: {who: "Peach", face: L, seq: [[0, "DamageFlyHi"], [28, "EscapeAir"], [66, "Fall"], [84, "Landing"], [104, "Wait1"]], path: [[0, 3, 6], [28, 6, 30, "o"], [54, 28, 26, "o"], [84, 32, 0, "d"]]},
  b: {who: "Falcon", seq: [[0, "ThrowLw", {f: 18}], [14, "JumpF"], [24, "AttackAirF"], [62, "LandingAirF"], [84, "Wait1"]], path: [[0, -6, 0], [14, -6, 0], [36, 6, 22, "o"], [62, 12, 0, "d"]]},
  pad: [[27, 32, "l"], [27, 40, [1, 0]]], say: [[0, "He throws you up"], [26, "Airdodge away"], [40, "The knee misses"]]}},
eggs: {n: "Eggs-ercise", d: ["Break the eggs! Only strong hits will", "break them. Start = more options."], p: "1-4", own: 1, demo: {w: 72, cx: -2, len: 140, stage: flat,
  a: {who: "Fox", seq: [[0, "Wait1"], [14, "Dash"], [28, "AttackS4"], [66, "Dash"], [80, "AttackHi4"], [118, "Wait1"]], path: [[0, -26, 0], [14, -26, 0], [28, -8, 0, "l"], [66, -4, 0, "o"], [80, 14, 0, "l"]]},
  pad: [[14, 28, [1, 0]], [28, 33, "a"], [66, 80, [1, 0]], [80, 85, "a"], [79, 86, [0, 1]]], fx: [[0, "egg", 4, 6, 38], [38, "hit", 4, 9], [38, "egg", 18, 17, 90], [90, "hit", 18, 19], [90, "egg", -20, 4, 140]], say: [[0, "Find the egg"], [28, "Hit it hard"], [66, "On to the next"]]}},
slalom: {n: "Slalom", d: ["Dash-dance around poles", "as quickly as you can!"], p: "1", own: 1, demo: {w: 74, len: 96, stage: flat, rest: 0,
  a: {who: "Fox", seq: [[0, "Dash"], [14, "Run"], [40, "Turn", {r: 3}], [44, "Dash"], [58, "Run"], [88, "Turn", {r: 3}], [92, "Wait1"]], face: [[0, R], [44, L], [92, R]], path: [[0, -26, 0], [40, 24, 0, "l"], [44, 26, 0, "o"], [88, -24, 0, "l"], [92, -26, 0, "o"]]},
  pad: [[0, 40, [1, 0]], [40, 88, [-1, 0]]], fx: [[0, "pole", -16], [0, "pole", 0], [0, "pole", 16]], say: [[0, "Around and back"]]}},
shined: {n: "Shined Blind", d: ["How many shines can you", "perform in 10 seconds?"], p: "1", who: SPACIES, demo: {w: 50, len: 120, stage: flat, rest: 10,
  a: {who: "Fox", seq: [[0, "Wait1"], ...[0, 1, 2, 3, 4, 5].flatMap(i => [[12 + i * 14, "SpecialLwStart", {r: 1}], [16 + i * 14, "SpecialLwLoop"], [21 + i * 14, "Landing", {r: 2}]]), [100, "Wait1"]], path: [[0, 0, 0]]},
  pad: [0, 1, 2, 3, 4, 5].flatMap(i => [[12 + i * 14, 16 + i * 14, "b"], [12 + i * 14, 17 + i * 14, [0, -1]], [20 + i * 14, 23 + i * 14, "y"]]), fx: [0, 1, 2, 3, 4, 5].map(i => [12 + i * 14, "shine", 0, 21 + i * 14, "a"]), say: [[0, "Shine, jump, shine"]]}},
reaction: {n: "Reaction Test", d: ["Test your reaction time by pressing", "any button when you see/hear Fox shine!"], p: "1", own: 1, vs: [2], demo: {w: 44, len: 130, stage: flat,
  b: {who: "Fox", face: L, seq: [[0, "Wait1"], [66, "SpecialLwStart"], [70, "SpecialLwLoop"], [92, "SpecialLwEnd"], [110, "Wait1"]], path: [[0, 0, 0]]},
  pad: [[78, 86, "a"]], fx: [[66, "shine", 0, 92, "b"]], say: [[0, "Wait for it"], [66, "Now"]]}},
underfire: {n: "Under Fire", d: ["Ledgestall to remain", "invincible while the lava rises!"], p: "1", own: 1, time: 1, demo: {w: 72, cx: -2, cy: -14, len: 120, rest: 2, stage: [[0, 60, 0, "ledge"]],
  a: {who: "Fox", seq: [[0, "CliffCatch"], [8, "CliffWait"], [31, "Fall"], [38, "SpecialHiHoldAir", {f: 34}], [46, "SpecialHi"], [58, "CliffCatch"], [66, "CliffWait"], [85, "Fall"], [92, "SpecialHiHoldAir", {f: 34}], [100, "SpecialHi"], [112, "CliffCatch"]], path: [[0, 0, 0], [30, 0, 0], [31, -5, -13, "j"], [46, -9, -26, "d"], [57, -5, -11, "l"], [58, 0, 0, "j"], [84, 0, 0], [85, -5, -13, "j"], [100, -9, -26, "d"], [111, -5, -11, "l"], [112, 0, 0, "j"]]},
  pad: [[30, 34, [-1, 0]], [38, 42, "b"], [38, 48, [0, 1]], [84, 88, [-1, 0]], [92, 96, "b"], [92, 102, [0, 1]]], fx: [[0, "lava", -29, -14]], say: [[0, "Drop, Up-B, grab again"]]}},
};
const TABS = [
  {k: "lab", rows: ["lab"]},
  {k: "move", rows: ["wavedash", "ledgedash", "lcancel"]},
  {k: "attack", rows: ["combo", "techchase", "edgeguard", "onshield"]},
  {k: "defense", rows: ["powershield", "reversal", "shielddrop", "grabmash", "sdi", "slideoff", "amsah", "ledgetech"]},
  {k: "chars"},   // the events only some fighters may play (allowed_characters.hmn), by fighter
  {k: "mini", rows: ["eggs", "slalom", "reaction", "underfire"]},
];
// the fighters with events of their own: their techniques, and apart from them the events against them (cpuKind, where only some may play)
const OWN = {12: ["floatcancel"], 19: ["sweetspot", "laserland", "shined"], 2: ["sweetspot", "laserland", "shined"]}, AGAINST = {2: ["waveshine"], 9: ["counter"], 0: ["dthrow"], 25: ["sheik"]};
// every fighter in the character select's order, Sheik beside Zelda (their stock icon is 25)
const WHO = [[21, "Dr. Mario"], [8, "Mario"], [7, "Luigi"], [5, "Bowser"], [12, "Peach"], [17, "Yoshi"], [1, "Donkey Kong"], [0, "Captain Falcon"], [24, "Ganondorf"],
  [19, "Falco"], [2, "Fox"], [11, "Ness"], [14, "Ice Climbers"], [4, "Kirby"], [16, "Samus"], [18, "Zelda"], [25, "Sheik"], [6, "Link"],
  [20, "Young Link"], [23, "Pichu"], [13, "Pikachu"], [15, "Jigglypuff"], [10, "Mewtwo"], [3, "Mr. Game & Watch"], [9, "Marth"], [22, "Roy"]];
const has = c => (OWN[c] || []).concat(AGAINST[c] || []);
// an event as the window shows it: "sweetspot:19" is Side-B Sweetspot played by Falco
const shownAs = {};
function look(s) {
  if (shownAs[s]) return shownAs[s];
  const [k, c] = s.split(":"), e = EV[k], m = {2: "Fox", 12: "Peach", 19: "Falco"}[c], d = e.demo; if (!(OWN[c] || []).includes(k)) return shownAs[s] = e;
  return shownAs[s] = {...e, who: [+c], demo: {...d, a: {...d.a, who: m}, fx: (d.fx || []).map(f => f[1] === "laser" && m === "Falco" ? [...f.slice(0, 5), "blue"] : f)}};
}
// what the Lab's own menu offers (lab.h, LabOptions_Main), for its tab
const IN_LAB = ["Save and load any moment", "Set how the CPU acts", "Record and play back inputs", "Frame data on screen", "Choose Peach's, Luigi's, G&W's luck", "Import and export recordings"];
