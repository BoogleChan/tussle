// SPDX-License-Identifier: GPL-2.0-or-later
// Hazard Mode (docs/hazard-mode-2026-12-26.md): Tennis's one-stock points, and after each point everyone knocked out takes one of
// eight cards, one of each category, and puts the piece on it into the stage, where it stays. The pieces are the game's own models; the cards are the
// character select's icons (their stripes, rim, name strip and the flash of a chosen one), their backs the wire frames' board with the
// Smash emblem; the stills are the fighters' own shapes on a frame of their attack, made into Fighting Wire Frames (KIT.wireframe). The movement of the
// fighters, and what the pieces do to them, are a stand-in for the game's.
"use strict";
const MOCKUP = (() => {
const PI = Math.PI, clamp = (v, a, b) => Math.max(a, Math.min(b, v)), ease = u => { u = clamp(u, 0, 1); return u * u * (3 - 2 * u); }, out = u => 1 - (1 - clamp(u, 0, 1)) ** 3;
const WHO = [{n: "Fox", s: "Fox", c: 2, run: 1.5, g: .17, up: 3.3, wait: "Wait1", air: "JumpAerialF"}, {n: "Marth", s: "Marth", c: 9, run: 1.35, g: .13, up: 3, wait: "Wait1", air: "JumpAerialF"},
  {n: "Puff", s: "Jigglypuff", c: 15, run: 1.05, g: .09, up: 2.5, wait: "Wait", air: "JumpAerialF1"}, {n: "Falcon", s: "C. Falcon", c: 0, run: 1.65, g: .16, up: 3.3, wait: "Wait1", air: "JumpAerialF"}];
const PORT = [[.93, .24, .24], [.30, .40, 1], [1, .72, .1], [.15, .72, .3]];
// ---- the stage: Battlefield, in its own units
const FLOORS = [[-68.4, 68.4, 0, 1], [-57.6, -20, 27.2], [20, 57.6, 27.2], [-18.8, 18.8, 54.4]], SPOT = [[-38.8, 27.2], [38.8, 27.2], [0, 0], [0, 54.4]];
const EDGE = [-105, 105, -25, 112], MOST = 12, PICK = 600, PUT = 900;

// ---- the pieces. cat: the category; art: scene, model, its joints; size; turn: "spin" by 45 degrees, "face" left or right; floor: it stands on one
const A = (s, m, j, o) => Object.assign({s, m: String(m), j}, o);
const P = {
  klap: {n: "KLAPTRAP", cat: "Stage hazard", says: "Snaps at whoever comes near. Jungle Japes'.", art: A("klap", 3, null, {anim: 1, show: 0}), k: 1.1, turn: "face", hurt: 30, big: 1},
  bill: {n: "BULLET BILL", cat: "Stage hazard", says: "Rams the ground below, then climbs back. Princess Peach's Castle's.", art: A("bill", 8, [1, 2]), k: .5, hurt: 25, big: 1},
  cannon: {n: "BARREL", cat: "Stage hazard", says: "Catches you and shoots you the way it points. Kongo Jungle's.", art: A("cannon", 5, null), k: .8, turn: "spin", launch: 1},
  goomba: {n: "GOOMBA", cat: "Stage hazard", says: "Walks its floor from end to end. Adventure's.", art: A("it", 43, null, {ry: .9}), k: 1.1, turn: "face", floor: 1, hurt: 7, walks: 1},
  ledge: {n: "PLATFORM", cat: "Platform", says: "A platform you can drop through. Rainbow Cruise's.", art: A("rc", 1, [21]), k: .62, plat: 1},
  wide: {n: "WIDE LEDGE", cat: "Platform", says: "Longer, and it drops through too. Rainbow Cruise's.", art: A("rc", 1, [23]), k: .95, plat: 1},
  block: {n: "BLOCK", cat: "Platform", says: "Solid on every side. Princess Peach's Castle's.", art: A("cs", 5, [2]), k: .9, plat: 2},
  brick: {n: "BRICK", cat: "Gimmick platform", says: "Breaks when hit from below, comes back later. Mushroom Kingdom's.", art: A("i1", 3, [3]), k: 1.4, plat: 2},
  spin: {n: "SPIN BLOCK", cat: "Gimmick platform", says: "Turns when hit, and you fall through it. Yoshi's Island's.", art: A("yt", 1, [10]), k: 1.4, plat: 2},
  carpet: {n: "CARPET", cat: "Gimmick platform", says: "Flies along a short path while someone rides it. Rainbow Cruise's.", art: A("carpet", 4, [2], {anim: 1, rx: .28, box: [40, 5]}), k: .8, plat: 1, moves: 1},
  tilt: {n: "TILT BOARD", cat: "Gimmick platform", says: "Tips under your weight. Rainbow Cruise's.", art: A("rc", 1, [9, 10]), k: .42, plat: 1},
  cloud: {n: "CLOUD", cat: "Gimmick platform", says: "Sinks while you stand on it, then comes back up. Yoshi's Island's.", art: A("yt", 1, [24]), k: 1.1, plat: 1},
  pulley: {n: "PULLEYS", cat: "Gimmick platform", says: "One side goes down, the other comes up. Mushroom Kingdom's.", art: A("i1", 3, [22], {jt: {24: [-28, 72, null], 25: [28, 72, null], 26: [28, 50, null], 28: [-28, 50, null]}, box: [84, 30], mid: [0, 34, 0]}), k: .72, plat: 3},
  fire: {n: "FIRE WALL", cat: "Glowing wall", says: "A slim wall that burns. Falco's target test's.", art: A("glow", 2, [14]), K: [.24, 1.9, 1], turn: "spin", hurt: 12},
  light: {n: "LIGHT WALL", cat: "Glowing wall", says: "Longer and weaker. Falco's target test's.", art: A("glow", 2, [13]), K: [.16, 2.6, 1], turn: "spin", hurt: 6},
  orb: {n: "FIRE BLOCK", cat: "Glowing wall", says: "Burns on every side. Falco's target test's.", art: A("glow", 2, [17]), k: .55, hurt: 15},
  neon: {n: "SHOCK BLOCK", cat: "Glowing wall", says: "Stuns whoever touches it. Jigglypuff's target test's.", art: A("neon", 2, [56]), k: 1.4, hurt: 8},
  knee: {n: "KNEE", cat: "Fighter move", says: "Strong. Captain Falcon's knee, held where it hits hardest.", still: ["Falcon", "AttackAirF", 14, 1], turn: "face", hurt: 18, air: 1},
  sword: {n: "SWORD TIP", cat: "Fighter move", says: "Strong at the tip. Marth's forward smash.", still: ["Marth", "AttackS4", 11, 1], turn: "face", hurt: 20},
  rest: {n: "REST", cat: "Fighter move", says: "Strong. Jigglypuff asleep: small, and the worst of them all.", still: ["Puff", "SpecialLwR", 2, 1], turn: "face", hurt: 28, big: 1, air: 1},
  stomp: {n: "STOMP", cat: "Fighter move", says: "Strong. Ganondorf's stomp, it sends you straight down.", still: ["Ganon", "AttackAirLw", 17, 1], turn: "face", hurt: 22, air: 1},
  upkick: {n: "BACK KICK", cat: "Fighter move", says: "Weak. Fox's back kick, late: it pokes more than it kills.", still: ["Fox", "AttackAirB", 9, 0], turn: "face", hurt: 7, air: 1},
  claw: {n: "CLAW", cat: "Fighter move", says: "Weak. Bowser's swipe overhead: tall, and mild.", still: ["Bowser", "AttackHi3", 9, 0], turn: "face", hurt: 9},
  mine: {n: "MINE", cat: "Item trap", says: "Blows up when stepped on, then arms itself for the next point.", art: A("it", 19, null), k: 1.3, floor: 1, hurt: 25, big: 1, once: 1},
  bobomb: {n: "BOB-OMB", cat: "Item trap", says: "Asleep until someone comes near. Once a point.", art: A("it", 6, null, {ry: .5}), k: 1, turn: "face", floor: 1, hurt: 26, big: 1, once: 1},
  bumper: {n: "BUMPER", cat: "Item trap", says: "Bounces everyone off, for as long as it stands.", art: A("it", 20, null, {ry: .4}), k: 1.2, hurt: 5, bounce: 1},
  freeze: {n: "FREEZIE", cat: "Item trap", says: "Freezes whoever touches it. Once a point.", art: A("it", 17, null), k: 1.1, floor: 1, hurt: 9, once: 1},
  oil: {n: "OIL", cat: "Item trap", says: "Slippery: you keep sliding. Flat Zone's.", art: A("fz", 3, [17, 18], {rx: -1.15}), k: 1.15, floor: 1, oil: 1},
  ray: {n: "RAY GUN", cat: "Projectile turret", says: "Shoots along a line every two seconds.", art: A("it", 16, null, {ry: PI / 2}), k: 1.7, turn: "spin", shoots: "ray", hurt: 5},
  scope: {n: "SCOPE", cat: "Projectile turret", says: "A slow, big shot every four seconds.", art: A("it", 21, null, {ry: PI / 2, rz: -PI / 2}), k: 1.7, turn: "spin", shoots: "scope", hurt: 14},
  flower: {n: "FIRE FLOWER", cat: "Projectile turret", says: "Breathes fire in short bursts.", art: A("it", 25, null, {rx: .25}), k: 1.4, turn: "face", floor: 1, shoots: "fire", hurt: 3},
  eraser: {n: "ERASER", cat: "Eraser", says: "Takes one piece off the stage, whoever put it there.", art: A("it", 28, null, {rz: .5, ry: .5}), k: 1, eraser: 1},
};
// one card from each of these, always in the same place; the eraser's stays face down while there is nothing to take away
const POOLS = [["Stage hazard", "Hazard"], ["Platform", "Platform"], ["Gimmick platform", "Gimmick"], ["Fighter move", "Fighter"], ["Glowing wall", "Wall"], ["Item trap", "Trap"], ["Projectile turret", "Turret"], ["Eraser", "Eraser"]].map(([cat, short]) => ({short, keys: Object.keys(P).filter(k => P[k].cat === cat)}));
const live8 = c => c.none ? 7 : 8;

// ---- a piece's model: turned and sized as P says, its middle at 0
const mul = HSD.mul, srt = HSD.srt;
const modelOf = d => d.still ? d.model : KIT.scenes[d.art.s].models[d.art.m];
function measure(d) {   // its middle and its width and height as it stands
  const a = d.art, o = pose(d, 0); let q; HSD.target("frozen", 16, 16, [0, 0, 0], () => { HSD.scene(page640); q = HSD.draw(modelOf(d), Object.assign({}, o, {root: d.own})); }); const lo = [1e9, 1e9, 1e9], hi = [-1e9, -1e9, -1e9];
  modelOf(d).forEach((j, i) => { if (q.V[i]) j.d.forEach((x, n) => { if (!o.hd || !o.hd.has(i + "," + n)) for (const g of x.mesh) for (let k = 0; k < g.pos.length; k += 3) for (let r = 0; r < 3; r++) {
    const v = g.env ? g.mp[k + r] : q.X[i][r] * g.pos[k] + q.X[i][4 + r] * g.pos[k + 1] + q.X[i][8 + r] * g.pos[k + 2] + q.X[i][12 + r]; lo[r] = Math.min(lo[r], v); hi[r] = Math.max(hi[r], v); } }); });
  const k = d.K ? 1 : d.k || 1; if (a && a.mid) { d.mid = a.mid.map(v => v * k); d.box = a.box.map(v => v * k); return; }
  d.mid = lo.map((v, r) => (v + hi[r]) / 2); d.box = a && a.box ? a.box.map(v => v * k) : [hi[0] - lo[0], hi[1] - lo[1]];
}
function pose(d, f) { const a = d.art; if (d.still) return {f: 0}; if (a.j && !a.hd) a.hd = new Set(modelOf(d).flatMap((j, i) => a.j.includes(i) ? [] : j.d.map((_, n) => i + "," + n))); return {f: a.anim ? f : 0, show: a.show === undefined ? 1 : a.show, hd: a.hd, jt: a.jt}; }
function prepare(d) {
  if (d.still) { const [n, an, f] = d.still; d.model = KIT.wireframe(n, an, f, PI / 2, 1.25, KIT.pictures.back); d.own = srt([1, 1, 1], [0, 0, 0], [0, 0, 0]); }
  else { const a = d.art, K = d.K || [d.k, d.k, d.k]; d.own = mul(srt([1, 1, 1], [0, 0, a.rz || 0], [0, 0, 0]), srt(K, [a.rx || 0, a.ry || 0, 0], [0, 0, 0])); }
  measure(d); d.own = mul(srt([1, 1, 1], [0, 0, 0], d.mid.map(v => -v)), d.own);
}
// x, y: its middle; turn: radians, or for "face" 1 or -1; size
function show(d, x, y, turn, f, size, tint, extra) {
  const spin = d.turn === "spin" ? turn : 0, face = d.turn === "face" && turn < 0 ? PI : 0, o = pose(d, f || 0);
  o.root = mul(srt([size, size, size], [0, face, 0], [x, y, 0]), mul(srt([1, 1, 1], [0, 0, spin], [0, 0, 0]), d.own)); if (tint) o.tint = tint; Object.assign(o, extra); HSD.draw(modelOf(d), o);
}
const boxOf = (d, turn) => { const [w, h] = d.box; if (d.turn !== "spin") return [w, h]; const c = Math.abs(Math.cos(turn)), s = Math.abs(Math.sin(turn)); return [w * c + h * s, w * s + h * c]; };

// ---- the match
let mode, t, age = 0, crew, pieces, losers, cards, eye, says = "", players = 2, shots = [], bits = [], point = 0, slow = 1, step = 0, who = "you", down = {};
function fighters() { crew = [...Array(players).keys()].map(i => ({i, x: SPOT[i][0], y: SPOT[i][1], vx: 0, vy: 0, on: 1, dir: SPOT[i][0] > 0 ? -1 : 1, a: WHO[i].wait, f: i * 13, jumps: 2, busy: 0, hurt: 0, out: 0, dmg: 0, was: {}, seed: 77 + i * 31 + point * 7})); }
function begin(n) { players = n; pieces = []; point = 0; cards = []; losers = []; shots = []; bits = []; fighters(); eye = MATCH(); fight(1); says = "The match. Knock-outs come by themselves, or press the button for one."; }
function fight(first) { mode = first ? "play" : "in"; t = 0; }
const MATCH = () => { const L = (crew || []).filter(p => !p.out); let x0 = -45, x1 = 45, y0 = 0, y1 = 45; for (const p of L) { x0 = Math.min(x0, p.x - 18); x1 = Math.max(x1, p.x + 18); y0 = Math.min(y0, p.y - 5); y1 = Math.max(y1, p.y + 25); } const h = clamp(Math.max((x1 - x0) * .75 + 12, y1 - y0 + 28), 88, 165); return [clamp((x0 + x1) / 2, -35, 35), clamp((y0 + y1) / 2 + 2, 14, 60), h]; };
const WHOLE = () => players > 3 ? [0, 26, 190] : [0, 28, 182];
function knocked(p) { p.out = age || 1; p.a = "DamageFlyN"; const left = crew.filter(q => !q.out); if (left.length <= 1 && mode === "play") { mode = "won"; t = 0; losers = crew.filter(q => q.out).map(q => q.i); point++; says = left[0] ? WHO[left[0].i].s + " takes the point." : "Nobody is left."; } }
// ---- the pause between points
function deal(keep) {   // one of each category; at most one of them hurts for 25% or more; new cards are all different from the last
  const hand = []; let big = 0;
  for (const i of POOLS.map((_, i) => [Math.random(), i]).sort((a, b) => a[0] - b[0]).map(q => q[1])) { const all = POOLS[i].keys, L = all.filter(k => !(big && P[k].big) && !(keep && all.length > 1 && keep[i] === k)); hand[i] = L[Math.random() * L.length | 0]; if (P[hand[i]].big) big = 1; }
  return hand;
}
function pause() {
  mode = "cards"; t = 0; fighters(); shots = []; bits = [];
  cards = losers.map((i, k) => ({i, k, hand: test.hand && k === 0 ? test.hand.slice() : deal(), none: !pieces.length, last: null, rolled: -1, used: 0, at: 0, state: "deal", s: 0, left: PICK, x: SPOT[i][0] * 1.95, y: 42, turn: 0, piece: null, seed: i * 91 + point * 17, was: {}, hx: 0, hy: 0}));
  says = cards.length > 1 ? "Everyone knocked out picks at once. You are player " + (cards[0].i + 1) + "." : "Pick a card.";
}
const mine = () => mode === "cards" && cards.find(c => c.state !== "done" && c === cards[0]) || null;
// what is in the way of a piece: "" when it can stand there
const over = (a, b) => Math.abs(a[0] - b[0]) < (a[2] + b[2]) / 2 - .01 && Math.abs(a[1] - b[1]) < (a[3] + b[3]) / 2 - .01;
function wrong(c, x, y) {
  const d = P[c.piece], [w, h] = boxOf(d, c.turn), me = [x, y, w, h];
  if (d.eraser) return pieces.some(q => under(q, x, y)) ? "" : "Point at a piece.";
  if (x - w / 2 < EDGE[0] || x + w / 2 > EDGE[1] || y - h / 2 < EDGE[2] || y + h / 2 > EDGE[3]) return "Too far out.";
  if (d.floor && c.stand === null) return "It needs a floor under it.";
  if (over(me, [0, -15.5, 137, 30])) return "Inside the stage.";
  if (FLOORS.slice(1).some(([x0, x1, top]) => over(me, [(x0 + x1) / 2, top - 2, x1 - x0, 4]))) return "Through a platform.";
  if (crew.some(p => over(me, [SPOT[p.i][0], SPOT[p.i][1] + 10, 14, 20]))) return "Someone starts there.";
  if (pieces.some(q => !q.gone && over(me, [q.x, q.y, ...boxOf(P[q.k], q.turn)])) || cards.some(o => o !== c && o.set && over(me, o.set))) return "Another piece is there.";
  return "";
}
const under = (q, x, y) => { const [w, h] = boxOf(P[q.k], q.turn); return !q.gone && Math.abs(q.x - x) < w / 2 + 3 && Math.abs(q.y - y) < h / 2 + 3; };
function snap(c) {   // on the grid's 5 units; a piece that stands goes down onto the floor below it
  const d = P[c.piece], [w, h] = boxOf(d, c.turn); c.gx = Math.round(c.x / 5) * 5; c.gy = Math.round(c.y / 5) * 5; c.stand = null;
  if (d.eraser) { c.gx = c.x; c.gy = c.y; }
  if (d.floor) { const F = floors().filter(([x0, x1, y]) => c.gx >= x0 && c.gx <= x1 && y <= c.y + 6).sort((a, b) => b[2] - a[2])[0]; if (F) { c.stand = F[2]; c.gy = F[2] + h / 2; } }
  c.why = wrong(c, c.gx, c.gy);
}
function floors() { const L = FLOORS.slice(); for (const q of pieces) { const d = P[q.k]; if (!d.plat || q.gone) continue; const [w, h] = d.box, y = q.y + h / 2 - (d.plat === 1 ? Math.min(h * .2, 2) : 0), x = q.x + (q.dx || 0);
  if (d.plat === 3) L.push([x - w / 2, x - w / 2 + 19, q.y + 9 * d.k + (q.dy || 0), 0, q], [x + w / 2 - 19, x + w / 2, q.y + 9 * d.k - (q.dy || 0), 0, q]); else L.push([x - w / 2, x + w / 2, y + (q.dy || 0), d.plat === 2 ? 1 : 0, q]); } return L; }
function go(c, state) { c.state = state; c.s = 0; }
function choose(c) { if (c.state !== "pick") return; c.piece = c.hand[c.at]; c.turn = P[c.piece].turn === "face" ? (c.x > 0 ? -1 : 1) : 0; go(c, "took"); if (c === cards[0]) says = P[c.piece].eraser ? "Point at the piece to take away." : "Put it anywhere the box is not red."; }
function reroll(c) { if (c.state !== "pick" || c.used) return; c.used = 1; c.last = c.hand; c.hand = deal(c.hand); c.rolled = 0; go(c, "deal"); c.s = 100; says = "New cards. Only once a point."; }
function put(c, force) {
  if (c.state !== "place") return; snap(c);
  if (c.why && force) near(c); if (c.why) { c.no = 12; if (!force) { says = c.why; return; } go(c, "done"); return; }
  const d = P[c.piece];
  if (d.eraser) { const q = pieces.find(q => under(q, c.gx, c.gy)); gone(q); says = "The " + P[q.k].n.toLowerCase() + " is gone."; }
  else {
    if (pieces.filter(q => !q.gone).length >= MOST) { gone(oldest()); }
    pieces.push({k: c.piece, x: c.gx, y: c.gy, turn: c.turn, by: c.i, born: age, dx: 0, dy: 0}); if (c === cards[0]) says = "It stays for the rest of the match.";
  }
  go(c, "done");
}
const oldest = () => pieces.find(q => !q.gone);
function gone(q) { if (!q) return; q.gone = age; bits.push([q.x, q.y, age, "break"]); }
function near(c) {   // time ran out: the nearest place where it can stand
  const X = c.x, Y = c.y; let best = null, far = 1e9;
  for (let x = -100; x <= 100; x += 5) for (let y = -20; y <= 105; y += 5) { c.x = x; c.y = y; snap(c); if (!c.why) { const q = Math.hypot(x - X, y - Y); if (q < far) { far = q; best = [x, y]; } } }
  if (best) { [c.x, c.y] = best; snap(c); }
}
function pilot(c) {   // the other players, and player 1 while the page plays by itself
  c.seed = (c.seed * 1103515245 + 12345) & 0x7fffffff; const luck = c.seed >> 8;
  if (c.state === "pick") { if (c.s % 26 === 25 && c.s < 60 + c.k * 25) c.at = luck % live8(c); if (c.s === 70 && !c.used && luck % 3 === 0) return reroll(c); if (c.s > 95 + c.k * 30) choose(c); }
  if (c.state === "place") {
    if (!c.goal || c.s % 60 === 59 && c.why) { if (P[c.piece].eraser) { const q = pieces.filter(q => !q.gone); const w = q[luck % q.length]; c.goal = [w.x, w.y]; } else { c.goal = [(luck % 31 - 15) * 5, 5 + (luck >> 6) % 14 * 5]; for (let n = 0; n < 20; n++) { const X = c.x, Y = c.y; [c.x, c.y] = c.goal; snap(c); const bad = c.why; c.x = X; c.y = Y; if (!bad) break; c.goal = [((luck + n * 7) % 37 - 18) * 5, 5 + (luck + n * 11) % 18 * 5]; } } if (P[c.piece].turn === "spin") c.turn = (luck >> 4) % 4 * PI / 4; }
    const dx = c.goal[0] - c.x, dy = c.goal[1] - c.y, n = Math.hypot(dx, dy); if (n > 1.4) { c.x += dx / n * 1.4; c.y += dy / n * 1.4; } else if (c.s > 60) put(c);
  }
}
function pauseStep() {
  if (mode !== "cards") return;
  for (const c of cards) {
    c.s++; if (c.no > 0) c.no--;
    if (c.state === "deal" && c.s >= (c.s >= 100 ? 144 : 100 - 48 + 36)) go(c, "pick");
    if (c.state === "took" && c.s >= 26) { go(c, "place"); c.left = PUT; c.goal = null; }
    if (c.state === "pick" || c.state === "place") { if (--c.left <= 0) c.state === "pick" ? choose(c) : put(c, 1); }
    const you = c === cards[0] && who === "you";
    if (!you) pilot(c);
    else if (c.state === "place") { const v = c.s < 6 ? 0 : 1.5, X = (held("right") ? 1 : 0) - (held("left") ? 1 : 0), Y = (held("up") ? 1 : 0) - (held("down") ? 1 : 0); c.x = clamp(c.x + X * v, -104, 104); c.y = clamp(c.y + Y * v, -24, 110); }
    if (c.state === "place") snap(c);
    movePointer(c);
  }
  if (cards.every(c => c.state === "done" && c.s > 40)) { pieces = pieces.filter(q => !q.gone); mode = "in"; t = 0; says = "Back in, with the new pieces."; }
}
// ---- the players: a stand-in for the game's movement
const KEY = {ArrowLeft: "left", ArrowRight: "right", ArrowUp: "up", ArrowDown: "down", Enter: "a"};
addEventListener("keydown", e => { if (KEY[e.key]) down[KEY[e.key]] = 1; }, true); addEventListener("keyup", e => { if (KEY[e.key]) down[KEY[e.key]] = 0; }, true); addEventListener("blur", () => { down = {}; });
function held(b) {
  if (down[b] || test.held[b]) return true;
  for (const p of navigator.getGamepads ? navigator.getGamepads() : []) { if (!p) continue; const x = p.axes[0] || 0, y = p.axes[1] || 0, o = i => p.buttons[i] && p.buttons[i].pressed; if ({a: o(0), left: o(14) || x < -.4, right: o(15) || x > .4, up: o(12) || y < -.5, down: o(13) || y > .5}[b]) return true; }
  return false;
}
let hands = 0;
function think(p) {
  if (p.i === 0 && who === "you") { const q = {l: held("left"), r: held("right"), j: held("up"), d: held("down"), a: held("a")}; if (q.l || q.r || q.j || q.d || q.a) hands = 300; else if (hands > 0) hands--; if (hands > 0) return q; }
  p.seed = (p.seed * 1103515245 + 12345) & 0x7fffffff; const luck = p.seed >> 8 & 255, beat = (age + p.i * 7) % 18 < 3;
  if (Math.abs(p.x) > 64) return {l: p.x > 0, r: p.x < 0, j: beat && (p.y < 12)};
  const foe = crew.filter(q => q !== p && !q.out).sort((a, b) => Math.hypot(a.x - p.x, a.y - p.y) - Math.hypot(b.x - p.x, b.y - p.y))[0]; if (!foe) return {};
  const dx = foe.x - p.x, dy = foe.y - p.y; if (Math.abs(dx) < 11 && Math.abs(dy) < 12) { if (luck < 30) { p.dir = Math.sign(dx) || 1; return {a: true}; } return luck > 200 ? {l: dx > 0, r: dx < 0} : {}; }
  const back = (age / 70 + p.i * 2 | 0) % 5 === 0; return {l: back ? dx > 0 : dx < -8, r: back ? dx < 0 : dx > 8, j: beat && (dy > 9 && Math.abs(dx) < 40 || luck < 60), d: dy < -12 && beat && Math.abs(dx) < 30};
}
function struck(p, x, y, dmg, how) {
  p.dmg += dmg; const k = (1.1 + dmg * .045 + p.dmg * .014) * (how === "weak" ? .5 : 1), side = Math.sign(p.x - x) || p.dir;
  p.vx = side * k; p.vy = how === "down" ? -k : k * .95; p.on = 0; p.hurt = 14 + k * 9 | 0; p.a = "DamageFlyN"; p.f = 0; p.dir = -side; p.safe = 40; bits.push([(p.x + x) / 2, (p.y + 8 + y) / 2, age, "spark", p.seed % 12]);
}
function walk(p) {
  const M = WHO[p.i], L = floors(), anim = a => { if (p.a !== a) { p.a = a; p.f = 0; } }; if (p.out) return;
  const q = mode === "play" ? think(p) : {}, press = b => q[b] && !p.was[b], way = q.r ? 1 : q.l ? -1 : 0; p.f++;
  if (p.busy > 0) p.busy--; if (p.hurt > 0) p.hurt--; if (p.safe > 0) p.safe--; const free = !p.busy && !p.hurt;
  if (press("a") && free) { p.a = p.on ? "Attack11" : "AttackAirN"; p.f = 0; p.busy = p.on ? 20 : 34; p.hit = 0; }
  if (p.on) {
    const F = L.find(([x0, x1, y]) => p.x >= x0 && p.x <= x1 && Math.abs(y - p.y) < 1.6), oil = pieces.some(o => P[o.k].oil && Math.abs(o.x - p.x) < P.oil.box[0] / 2 && Math.abs(p.y - o.y) < 6);
    if (F) { p.y = F[2]; if (F[4]) { F[4].rider = age; F[4].side = p.x < F[4].x ? 1 : -1; if (F[4].vx) p.x += F[4].vx; } }
    if (free) { if (way) p.dir = way; p.vx += (way * M.run - p.vx) * (oil ? .02 : .3); anim(way ? "Run" : p.a === "Landing" && p.f < 8 ? "Landing" : M.wait); } else p.vx *= oil ? .99 : .8;
    if (press("j") && free) { p.on = 0; p.vy = M.up; p.jumps = 1; anim("JumpF"); } else if (press("d") && free && F && !F[3]) { p.on = 0; p.y -= 2; p.vy = -.5; p.jumps = 1; anim("Fall"); } else if (!F) { p.on = 0; p.jumps = 1; if (free) anim("Fall"); }
  } else {
    if (!p.hurt) { p.vx = clamp(p.vx + way * .09, -M.run * .8, M.run * .8); if (press("j") && p.jumps > 0 && !p.busy) { p.jumps--; p.vy = M.up * .94; anim(M.air); p.f = 0; } } else p.vx *= .985;
    p.vy = Math.max(p.vy - M.g, -2.6); const y = p.y; p.y += p.vy; if (free && (p.f > 34 || p.a === "AttackAirN" || p.a === "DamageFlyN")) anim("Fall");
    if (p.vy < 0) for (const F of L) if (!p.on && y >= F[2] - .1 && p.y <= F[2] && p.x >= F[0] && p.x <= F[1] && !(q.d && !F[3])) { p.on = 1; p.y = F[2]; p.vy = 0; p.busy = p.hurt = 0; p.jumps = 2; anim("Landing"); }
  }
  p.x += p.vx; p.was = q;
  for (const F of L) if (F[4] && F[3]) { const h = P[F[4].k].box[1]; if (p.y < F[2] - 1 && p.y + 14 > F[2] - h && p.x > F[0] - 4 && p.x < F[1] + 4) { if (p.y + 14 < F[2] - h * .4 && p.vy > 0) p.vy = -.2; else { p.x = p.x < (F[0] + F[1]) / 2 ? F[0] - 4 : F[1] + 4; p.vx = 0; } } }
  if (p.busy && p.f >= 4 && p.f < 16 && !p.hit) for (const o of crew) if (o !== p && !o.out && !o.safe && Math.hypot(o.x - p.x - p.dir * 7, o.y - p.y) < 11) { p.hit = 1; struck(o, p.x, p.y + 8, 9 + (p.seed & 7)); }
  if (!p.safe && mode === "play") for (const o of pieces) { const d = P[o.k]; if (!d.hurt && !d.launch || d.shoots || o.spent) continue; const [w, h] = boxOf(d, o.turn), x = o.x + (o.dx || 0), y = o.y + (o.dy || 0);
    if (Math.abs(p.x - x) < w / 2 + 3 && p.y < y + h / 2 && p.y + 13 > y - h / 2) {
      if (d.launch) { p.x = o.x; p.y = o.y - 6; const a = (o.turn || 0) + PI / 2; p.vx = Math.cos(a) * 3.4; p.vy = Math.sin(a) * 3.4; p.on = 0; p.hurt = 16; p.safe = 50; p.a = "JumpF"; p.f = 0; }
      else { struck(p, x, y, d.hurt, d.bounce ? "weak" : o.k === "stomp" ? "down" : ""); if (d.once) { o.spent = age; bits.push([o.x, o.y, age, "break"]); } } } }
  if (p.y < -55 || Math.abs(p.x) > 125 || p.y > 145) knocked(p);
}
function live() {   // what the pieces do
  for (const q of pieces) { const d = P[q.k]; q.vx = 0;
    if (q.k === "bill") { const n = (age - q.born) % 260; q.dy = n < 150 ? 0 : n < 170 ? -((n - 150) ** 2) * .09 : n < 200 ? -36 : -36 * (1 - ease((n - 200) / 60)); const F = FLOORS.filter(F => q.x >= F[0] && q.x <= F[1] && F[2] < q.y - d.box[1] / 2 + 1).sort((a, b) => b[2] - a[2])[0]; if (F) q.dy = Math.max(q.dy, F[2] - q.y + d.box[1] / 2); }
    if (d.moves) { const was = q.dx, on = age - (q.rider || -999) < 90; q.go = (q.go || 0) + (on ? 1 : 0); q.dx = Math.sin(q.go / 90) * 18; q.vx = q.dx - was; }
    if (d.walks) { const F = floors().find(([x0, x1, y]) => q.x >= x0 && q.x <= x1 && Math.abs(y - (q.y - d.box[1] / 2)) < 1.5); if (F) { q.way = q.way || (q.turn || 1); q.dx += q.way * .22; if (q.x + q.dx > Math.min(F[1], q.x + 30) - 6) q.way = -1; if (q.x + q.dx < Math.max(F[0], q.x - 30) + 6) q.way = 1; } }
    if (q.k === "cloud") q.dy += age - (q.rider || -999) < 3 ? -.12 : (0 - q.dy) * .03;
    if (q.k === "pulley") q.dy = clamp(q.dy + (age - (q.rider || -999) < 3 ? -.15 * q.side : -q.dy * .02), -14, 14);
    if (q.k === "tilt") q.tip = (q.tip || 0) + ((age - (q.rider || -999) < 3 ? .25 * q.side : 0) - (q.tip || 0)) * .08;
    if (d.shoots && mode === "play") { const n = age - q.born + 40, a = d.turn === "face" ? (q.turn < 0 ? PI : 0) : q.turn, c = Math.cos(a), s = Math.sin(a), at = [q.x + c * d.box[0] / 2, q.y + s * d.box[0] / 2 + (q.k === "flower" ? 2 : 0)];
      if (d.shoots === "ray" && n % 120 === 0) shots.push([...at, c * 3.2, s * 3.2, "ray", age, 5]); if (d.shoots === "scope" && n % 240 === 0) shots.push([...at, c * 1.6, s * 1.6, "scope", age, 14]); if (d.shoots === "fire" && n % 180 < 70 && n % 5 === 0) shots.push([...at, c * .9, .12 + (n % 3) * .06, "fire", age, 3]); }
  }
  for (const s of shots) { s[0] += s[2]; s[1] += s[3]; if (mode === "play") for (const p of crew) if (!p.out && !p.safe && Math.abs(p.x - s[0]) < 5 && s[1] > p.y && s[1] < p.y + 14) { struck(p, s[0], s[1], s[6], s[4] === "scope" ? "" : "weak"); s[5] = -999; } }
  shots = shots.filter(s => age - s[5] < (s[4] === "fire" ? 34 : 130) && Math.abs(s[0]) < 150); bits = bits.filter(b => age - b[2] < 60);
}

// ---- what is drawn
const world = e => HSD.scene({cam: {eye: [e[0], e[1], e[2] / 2 / Math.tan(15 * PI / 180)], near: 30, far: 6000, p: [30, 4 / 3, 0, 0]}, lights: KIT.fighterLights, fog: null});
const quad = (tex, x0, y0, x1, y1, z, col, o, X) => { const p = X || [[x0, y1], [x1, y1], [x1, y0], [x0, y0]], v = (i, u, w) => [p[i][0], p[i][1], z, u, w]; HSD.quads(tex, [...v(0, 0, 0), ...v(1, 1, 0), ...v(2, 1, 1), ...v(0, 0, 0), ...v(2, 1, 1), ...v(3, 0, 1)], col, o); };
const line = (x0, y0, x1, y1, w, z, col) => { const n = Math.hypot(x1 - x0, y1 - y0) || 1, a = -(y1 - y0) / n * w / 2, b = (x1 - x0) / n * w / 2; quad(-1, 0, 0, 0, 0, z, col, null, [[x0 + a, y0 + b], [x1 + a, y1 + b], [x1 - a, y1 - b], [x0 - a, y0 - b]]); };
const depth = on => { if (on) { gl.enable(gl.DEPTH_TEST); gl.depthFunc(gl.LEQUAL); } else gl.disable(gl.DEPTH_TEST); };
let soft = -1;
function drawPiece(q) {
  const d = P[q.k], n = age - q.born, grow = q.born ? out(Math.min(1, (n + 4) / 12)) : 1; if (q.gone) return; const old = q === marked && age % 24 < 12, k = d.once && q.spent && mode !== "cards" ? 0 : 1; if (!k) return;
  let tint = old ? [1.7, .55, .55, 1] : aimed.has(q) ? [1.9, .6, .6, 1] : null; const x = q.x + (q.dx || 0), y = q.y + (q.k === "pulley" ? 0 : q.dy || 0), extra = {};
  if (d.cat === "Glowing wall" && !tint) { const b = 1 + .22 * Math.sin(age / 9); tint = [b, b, b, 1]; }
  if (q.k === "pulley") { const v = (q.dy || 0) / d.k; extra.jt = {24: [-28, 72, null], 25: [28, 72, null], 26: [28, 50 - v, null], 28: [-28, 50 + v, null]}; }
  if (d.walks) return show(d, x, y, q.way || q.turn, 0, grow, tint, extra);
  if (q.k === "tilt") return HSD.draw(modelOf(d), Object.assign(pose(d, 0), {tint, root: mul(srt([1, 1, 1], [0, 0, q.tip || 0], [x, y, 0]), d.own)}));
  show(d, x, y, q.turn, d.art && d.art.anim ? n % 60 : 0, .6 + .4 * grow, tint, extra);
}
let marked = null, aimed = new Set();
function drawWorld() {
  const e = eye; world(e); HSD.setFog(false); gl.clearDepth(1); gl.clear(gl.DEPTH_BUFFER_BIT); depth(0);
  const S = KIT.scenes.stage.models; for (const k of ["3", "1", "2"]) HSD.draw(S[k], {f: age % 400});
  depth(1); HSD.draw(S["6"], {f: age % 600, root: srt([.8, .8, .8], [0, 0, 0], [0, 0, 0])});
  const full = pieces.filter(q => !q.gone).length >= MOST; marked = mode === "cards" && full && cards.some(c => c.state === "place" && !P[c.piece].eraser) ? oldest() : null;
  aimed = new Set(); if (mode === "cards") for (const c of cards) if (c.state === "place" && P[c.piece].eraser) { const q = pieces.find(q => under(q, c.x, c.y)); if (q) aimed.add(q); }
  for (const q of pieces) if (!P[q.k].still) drawPiece(q);
  for (const p of crew) if (!p.out) { const M = WHO[p.i], B = KIT.fighters[M.n], N = B.anims[p.a], loop = p.a === "Run" || p.a === "Fall" || p.a === M.wait; actorAt(M.n, p.a, loop ? p.f % N.end : Math.min(p.f, N.end), p.x, p.y, p.dir * PI / 2); }
  for (const q of pieces) if (P[q.k].still) drawPiece(q);   // see-through, so after what is behind them
  gl.depthMask(false);
  for (const s of shots) { const a = Math.atan2(s[3], s[2]), n = age - s[5];
    if (s[4] === "ray") { const c = Math.cos(a) * 7, d = Math.sin(a) * 7; line(s[0] - c, s[1] - d, s[0] + c, s[1] + d, 2.2, 1, [.1, 1, .3, .45]); line(s[0] - c, s[1] - d, s[0] + c, s[1] + d, .8, 1.2, [.85, 1, .9, 1]); }
    else if (s[4] === "scope") HSD.draw(KIT.scenes.it.models["38"], {f: 0, show: 1, root: srt([1.5, 1.5, 1.5], [0, 0, 0], [s[0], s[1], 2])});
    else { const u = n / 34, r = 2 + u * 4; quad(soft, s[0] - r, s[1] - r, s[0] + r, s[1] + r, 2, [1, .75 - .5 * u, .15, 1 - u], {add: 1}); } }
  gl.depthMask(true); depth(0);
  for (const [x, y, b, kind, seed] of bits) if (kind === "spark" || kind === "break") effect(kind, x, y, age - b, seed || 0);
}
const actorAt = (n, a, f, x, y, turn) => KIT.actor(n, a, f, 320 + x / KIT.unit, 240 - y / KIT.unit, 1 / KIT.unit, turn);   // the kit's page places back to the stage's units
const effect = (n, x, y, f, seed) => KIT.effect(n, 320 + x / KIT.unit, 240 - y / KIT.unit, 1 / KIT.unit, f, {seed, scale: n === "spark" ? .6 : 1});
function drawPlace(c) {   // the grid round the piece, the box it takes up, and the piece itself
  const d = P[c.piece], u = c.state === "place" ? ease(c.s / 12) : c.state === "done" ? 1 - ease(c.s / 10) : 0; if (u <= 0) return;
  const bad = !!c.why && !(d.eraser), col = bad ? [1, .18, .15] : [1, 1, 1], [w, h] = boxOf(d, c.turn), x = c.sx, y = c.sy, R = 30 + Math.max(w, h) / 2;
  if (!d.eraser) {
    const X0 = Math.ceil((x - R) / 10) * 10, Y0 = Math.ceil((y - R) / 10) * 10, at = r => .34 * u * Math.max(0, 1 - (r / R) ** 2);
    for (let g = X0; g <= x + R; g += 10) for (let k = Y0 - 10; k < y + R; k += 10) line(g, k, g, k + 10, .35, 0, [.85, .75, 1, at(Math.hypot(g - x, k + 5 - y))]);
    for (let g = Y0; g <= y + R; g += 10) for (let k = X0 - 10; k < x + R; k += 10) line(k, g, k + 10, g, .35, 0, [.85, .75, 1, at(Math.hypot(k + 5 - x, g - y))]);
    if (c.state === "place") { gl.clear(gl.DEPTH_BUFFER_BIT); depth(1); show(d, x, y, c.turn, d.art && d.art.anim ? c.s % 60 : 0, .2 + .8 * out(c.s / 12), bad ? [1.5, .5, .5, 1] : null); depth(0); }
    const j = c.no > 0 ? Math.sin(c.no * 1.6) * c.no * .12 : 0, a = x - w / 2 + j, b = x + w / 2 + j, e = y - h / 2, f = y + h / 2, T = .9, z = 0; quad(-1, a, e, b, f, z, [...col, .14 * u]);
    line(a, e, b, e, T, z, [...col, u]); line(a, f, b, f, T, z, [...col, u]); line(a, e, a, f, T, z, [...col, u]); line(b, e, b, f, T, z, [...col, u]);
    if (d.shoots || d.launch) { const g = d.turn === "face" ? (c.turn < 0 ? PI : 0) : c.turn + (d.launch ? PI / 2 : 0), cs = Math.cos(g), sn = Math.sin(g); for (let k = 0; k < 7; k++) { const r = Math.max(w, h) / 2 + 5 + k * 7 + age % 24 / 24 * 7; line(x + cs * r, y + sn * r, x + cs * (r + 3), y + sn * (r + 3), .9, z, [...col, u * (1 - k / 7)]); } }
  } else if (c.state === "place") { gl.clear(gl.DEPTH_BUFFER_BIT); depth(1); show(d, eye[0] + (c.hx - 320) * eye[2] / 480 + 7, eye[1] + (240 - c.hy) * eye[2] / 480 + 7, 0, 0, out(c.s / 12), null); depth(0); }
}

// ---- the cards. One is 64 x 56 stretched to 64 x 70 as the select's are
const FACE = 256, faces = new Map();
const LAY = [0, {w: 68, gap: 75, cols: 8, y: 353}, {w: 58, gap: 63, cols: 4, y: 309}, {w: 45, gap: 48.5, cols: 4, y: 338}, {w: 45, gap: 48.5, cols: 4, y: 338}];
const page640 = {cam: {eye: [0, 0, 106], near: 1, far: 300, p: [25, 4 / 3, 0, 0]}, lights: [], fog: null};
function face(key, f, flash) {   // the picture of a card's front; the flash is the icon's own: its stripes' colour over 12 frames
  const d = P[key], id = "face" + key + (flash ? "f" : ""); if (faces.has(id) && !f && !flash) return faces.get(id);
  const tex = HSD.target(id, FACE, FACE, [0, 0, 0], () => {
    depth(0); HSD.scene(page640); HSD.setFog(false);
    const v = flash ? [.6, .6, .6] : [0, .1, .2], w = flash ? [1, 1, 1] : [.52, .6, .72], m = KIT.scenes.css.models.menu[4].d[0].tex[0].im;
    HSD.quads(m, sheet(0, 0, 640, 480), [...w, 1], {env: [...v, 0]});
    const G = [1, 1, 1, .2]; for (let k = 1; k < 8; k++) { KIT.rect(k * 80 - 1.5, 0, k * 80 + 1.5, 345, G); if (k < 6) KIT.rect(0, k * 60 - 1.2, 640, k * 60 + 1.2, G); }
    const [bw, bh] = d.box, H = Math.max(bh * 1.72, bw * 1.36), z = H / 2 / Math.tan(10 * PI / 180); gl.clear(gl.DEPTH_BUFFER_BIT); depth(1);
    HSD.scene({cam: {eye: [0, -H * .135, z], near: Math.max(1, z - 200), far: z + 400, p: [20, 64 / 70, 0, 0]}, lights: KIT.fighterLights, fog: null}); HSD.setFog(false);
    show(d, 0, 0, d.turn === "face" ? 1 : 0, f || 0, 1, null); depth(0); HSD.scene(page640); HSD.setFog(false);
    KIT.picture("rim", 0, 0, 640, 480); KIT.text(d.n, 40, 407, {w: 560, align: 1, size: [3.1, 2.5]});
  });
  faces.set(id, tex); return tex;
}
const sheet = (x0, y0, x1, y1) => { const X = [KIT.x(x0), KIT.x(x1)], Y = [KIT.y(y0), KIT.y(y1)]; return [X[0], Y[0], 0, 0, 0, X[1], Y[0], 0, 1, 0, X[1], Y[1], 0, 1, 1, X[0], Y[0], 0, 0, 0, X[1], Y[1], 0, 1, 1, X[0], Y[1], 0, 0, 1]; };
function backFace() { if (faces.has("back")) return faces.get("back"); const tex = HSD.target("back", FACE, FACE, [0, 0, 0], () => { depth(0); HSD.scene(page640); HSD.setFog(false); KIT.picture("back", 0, -44, 640, 480); for (const [a, b, c, d] of [[0, 0, 640, 11], [0, 469, 640, 480], [0, 0, 13, 480], [627, 0, 640, 480]]) KIT.rect(a, b, c, d, [.72, .72, .74, 1]); }); faces.set("back", tex); return tex; }
function slab(tex, x, y, w, h, a, col) {   // a card turned by a round its upright middle, seen by the page's own camera
  const c = Math.cos(a) * w / 2, s = Math.sin(a) * w / 2 * KIT.unit, X = [KIT.x(x - c), KIT.x(x + c)], Y = [KIT.y(y - h / 2), KIT.y(y + h / 2)], Z = [s, -s];
  const v = (i, j) => [X[i], Y[j], Z[i], i, 1 - j]; HSD.quads(tex, [...v(0, 0), ...v(1, 0), ...v(1, 1), ...v(0, 0), ...v(1, 1), ...v(0, 1)], col || [1, 1, 1, 1], {rgb: 1});
}
function place(c, i) {
  const n = cards.length, L = LAY[n], mid = n === 1 ? 320 : n === 2 ? [172, 468][c.k] : [118, 320, 522][c.k], row = i / L.cols | 0, inRow = L.cols, col = i % L.cols;
  return [mid + (col - (inRow - 1) / 2) * L.gap, L.y + 35 * L.w / 64 + row * (L.w * 70 / 64 + 4), L.w, L.w * 70 / 64];
}
function drawHand(c) {
  const st = c.state, s = c.s, go = st === "took" ? ease((s - 14) / 12) : st === "place" || st === "done" ? 1 : 0; if (go >= 1) return;
  for (let i = 0; i < 8; i++) {
    const none = i === 7 && c.none, fixed = i === 7; let [x, y, w, h] = place(c, i), a = 0, key = c.hand[i], back = none;
    if (st === "deal" && s < 100) { const q = s - i * 3; y += (1 - out(q / 12)) * 190; const f = (q - 16) / 16; a = none ? 0 : PI * (1 - ease(f)); }
    else if (st === "deal" && !fixed) { const q = s - 100 - i * 3; const f = ease(q / 26) * 2; a = f * PI; if (f < 1) key = c.last[i]; if (f <= .5) a = f * PI; else if (f < 1.5) { a = (f - 1) * PI; back = true; } else a = (f - 2) * PI; }
    if (st === "deal" && s < 100) { if (a > PI / 2) { back = true; a -= PI; } }
    const mineNow = i === c.at && (st === "pick" || st === "took"), lift = mineNow ? out(st === "pick" ? Math.min(1, (age - (c.moved || 0)) / 8) : 1) : 0; if (y > 560) continue;
    if (st === "took" && i !== c.at) y += go * 200;
    w *= 1 + .09 * lift; h *= 1 + .09 * lift; y -= 5 * lift;
    const flash = st === "took" && mineNow && (s >= 1 && s <= 4 || s >= 7 && s <= 10), al = st === "took" && mineNow ? 1 - go : 1;
    if (mineNow && st === "took") { w *= 1 + go * .4; h *= 1 + go * .4; y -= go * 60; }
    slab(back ? backFace() : face(key, mineNow && P[key].art && P[key].art.anim ? 1 + (age - (c.moved || 0)) % 59 : 0, flash), x, y, w, h, a, none ? [.4, .4, .45, 1] : [1, 1, 1, al]);
    if (cards.length === 1 && st === "pick" && !none) { const y0 = y - h / 2 - (mineNow ? 4 : 1); KIT.rect(x - w / 2, y0 - 12.5, x + w / 2, y0, [.02, .02, .06, .72]); KIT.text(POOLS[i].short, x - w / 2 + 2, y0 - 6, {w: w - 4, align: 1, size: [.34, .36], col: mineNow ? [1, .8, .3, 1] : [.85, .87, .95, 1]}); }
    if (mineNow && al === 1) { const b = PORT[c.i], q = 2 + (age % 40 < 20 ? age % 20 : 20 - age % 20) * .03, X0 = x - w / 2 - 1, X1 = x + w / 2 + 1, Y0 = y - h / 2 - 1, Y1 = y + h / 2 + 1; for (const r of [[X0 - q, Y0 - q, X1 + q, Y0], [X0 - q, Y1, X1 + q, Y1 + q], [X0 - q, Y0, X0, Y1], [X1, Y0, X1 + q, Y1]]) KIT.rect(...r, [...b, 1]); }
  }
}
let hand0; const pointer = i => { hand0 = hand0 || {}; return hand0[i] = hand0[i] || KIT.scenes.css.models.hand.map((j, n) => n !== 3 ? j : Object.assign({}, j, {d: j.d.map(d => Object.assign({}, d, {tex: d.tex.map(t => t.an ? Object.assign({}, t, {an: Object.assign({}, t.an, {tr: t.an.tr.map(q => q.t < 12 && q.t !== 1 ? q : Object.assign({}, q, {k: [[0, 1, HSD.ev(q.k, i * 4), 0]]}))})}) : t)}))})); };
function movePointer(c) {   // where its fingertip is: the middle of the card, then the middle of the piece
  if (c.state === "place" || c.state === "done") { const v = c.sx === undefined || c.s < 2 ? 1 : .5; c.sx = v === 1 ? c.gx : c.sx + (c.gx - c.sx) * v; c.sy = v === 1 ? c.gy : c.sy + (c.gy - c.sy) * v; }
  if (c.state === "done" || c.state === "deal" && c.s < 50) return; let X, Y;
  if (c.state === "place") { const k = 480 / eye[2], e = P[c.piece].eraser, on = e && pieces.find(q => under(q, c.x, c.y)); X = 320 + ((on ? on.x : e ? c.x : c.sx) - eye[0]) * k; Y = 240 - ((on ? on.y : e ? c.y : c.sy) - eye[1]) * k; } else { const q = place(c, c.at); X = q[0]; Y = q[1] - 5; }
  if (!c.hx) { c.hx = X; c.hy = Y + 200; } const v = c.state === "place" && c.s > 12 ? (P[c.piece].eraser ? .5 : 1) : .3; c.hx += (X - c.hx) * v; c.hy += (Y - c.hy) * v;
}
function drawPointer(c) {   // the select's pointing hand, with its player's number. Its fingertip is 4.95 right and .6 down in the model, 126 from the camera
  if (c.state === "done" || !c.hx) return; const z = .66;
  HSD.scene(KIT.scenes.css); HSD.setFog(false); HSD.draw(pointer(c.i), {f: 0, t: [(c.hx - 320) / 9.417 - 4.95 * z, (240 - c.hy) / 8.592 + .6 * z, 2], s: [z, z, 1]}); HSD.scene(KIT.camera); HSD.setFog(false);
}
function band(c) {   // what the card does, and the buttons
  const n = cards.length, L = LAY[n], st = c.state, u = st === "deal" ? ease((c.s < 100 ? c.s - 30 : 40) / 10) : st === "done" ? 1 - ease(c.s / 10) : 1; if (u <= 0) return;
  const placing = st === "place" || st === "done", d = P[placing || st === "took" ? c.piece : c.hand[c.at]], mid = place(c, 0)[0] + L.gap * (L.cols - 1) / 2, w = n === 1 ? 524 : n === 2 ? 286 : 176, x0 = mid - w / 2, y0 = n === 1 ? 432 : 446, tall = n === 1 ? 31 : 14, al = u;
  KIT.rect(x0, y0, x0 + w, y0 + tall, [.02, .02, .06, .78 * al]); KIT.rect(x0, y0, x0 + w, y0 + 1.2, [...PORT[c.i], al]);
  const size = [.4, .42], C = [1, 1, 1, al], G = [1, .8, .3, al], left = Math.ceil(c.left / 60), low = left <= 3 && (st === "pick" || st === "place") && c.left % 30 < 15;
  if (n > 1) { KIT.text(placing && c.why && !d.eraser ? c.why : d.n, x0 + 6, y0 + 8, {w: w - 40, size: [.36, .38], col: placing && c.why ? [1, .5, .45, al] : G}); KIT.text(st === "deal" || st === "took" || st === "done" ? "" : String(left), x0 + w - 32, y0 + 8, {w: 26, align: 2, size: [.42, .44], col: low ? [1, .3, .25, al] : C}); return; }
  KIT.text(d.n, x0 + 8, y0 + 8, {size, col: G}); if (!d.eraser) KIT.text(d.cat, x0 + 18 + KIT.width(d.n, size), y0 + 8, {size, col: [.75, .78, .85, al]});
  KIT.text(placing && c.why ? c.why : d.says, x0 + 8, y0 + 22.5, {w: w - 16, size, col: placing && c.why ? [1, .5, .45, al] : C});
  const keys = placing ? (d.eraser ? "A - Take away   B - Back" : "A - Put down   " + (d.turn ? "X Y - Turn   " : "") + "B - Back") : "A - Take" + (c.used ? "" : "   X - New cards"); KIT.text(keys, x0 + 260, y0 + 8, {w: w - 268, align: 2, size, col: [.75, .78, .85, al]});
}
function timer() {   // the match timer's own digits: the seconds left
  const c = cards[0]; if (cards.length !== 1 || !c || c.state !== "pick" && c.state !== "place") return; const s = c.left / 60, v = [s / 10 | 0, s % 10 | 0, s % 1 * 10 | 0, s * 100 % 10 | 0], tm = KIT.scenes.tim.models[0], im = {}, z = 1.05;
  [9, 10, 7, 8].forEach((j, k) => { im[j] = tm[j].d[0].tex[0].tb[v[k] + ",0"] ?? tm[j].d[0].tex[0].im; }); if (!timer.mid) { const X = HSD.pose(tm, {f: 0}).X, q = [9, 10, 7, 8].map(j => [X[j][12], X[j][13]]); timer.mid = [(Math.min(...q.map(v => v[0])) + Math.max(...q.map(v => v[0]))) / 2, q[0][1]]; }
  HSD.scene(KIT.scenes.hud); HSD.setFog(false); const low = s <= 3 && c.left % 30 < 15; HSD.draw(tm, {f: 0, t: [-z * timer.mid[0], 20.5 - z * timer.mid[1], 0], s: [z, z, 1], im, hide: new Set([1, 2, 3, 4, 5, 6, ...(s < 10 ? [9] : [])]), tint: low ? [1, .35, .3, 1] : [1, 1, 1, 1]}); HSD.scene(KIT.camera); HSD.setFog(false);
}
function percents() {
  const HX = [[0], [-10, 10], [-15, 0, 15], [-21, -7, 7, 21]][players - 1]; HSD.scene(KIT.scenes.hud); HSD.setFog(false);
  for (const p of crew) { const m = KIT.scenes.num.models[0], d = Math.min(999, p.dmg | 0), im = {}, hide = new Set(), x = HX[p.i]; [d / 100 % 10 | 0, d / 10 % 10 | 0, d % 10].forEach((v, k) => { im[k + 1] = m[k + 1].d[0].tex[0].tb[v + ",0"] ?? m[k + 1].d[0].tex[0].im; }); im[4] = m[4].d[0].tex[0].tb["0,0"]; if (d < 100) hide.add(1); if (d < 10) hide.add(2);
    HSD.draw(KIT.scenes.mrk.models[0], {f: WHO[p.i].c + .5, t: [x, -21, 0], tint: [...PORT[p.i], .6]}); const h = Math.min(1, d / 300); if (!p.out) HSD.draw(m, {f: 30, t: [x, -21, 0], im, hide, tint: [1 - .69 * h, 1 - h, 1 - h, 1]}); }
  HSD.scene(KIT.camera); HSD.setFog(false);
}
function draw() {
  drawWorld();
  if (mode === "cards") { depth(0); for (const c of cards) if (c.piece && (c.state === "place" || c.state === "done")) drawPlace(c); }
  HSD.scene(KIT.camera); HSD.setFog(false);
  if (mode === "play" || mode === "won" && t < 70) percents();
  if (mode === "cards") { for (const c of cards) drawHand(c); for (const c of cards) band(c); timer(); for (const c of cards.slice().reverse()) drawPointer(c); }
  if (mode === "in" && t > 50) { HSD.scene(KIT.scenes.hud); HSD.setFog(false); HSD.draw(KIT.scenes.cnt.models[4], {f: Math.min(40, t - 50)}); }
}
const test = {held: {}, hand: null};
return {
  ready() {
    KIT.camera = page640; const s = new Uint8Array(64 * 64 * 4); for (let y = 0; y < 64; y++) for (let x = 0; x < 64; x++) { const r = Math.min(1, Math.hypot(x - 31.5, y - 31.5) / 31), k = 4 * (y * 64 + x); s[k] = s[k + 1] = s[k + 2] = 255; s[k + 3] = 255 * (1 - r) ** 1.6; } soft = HSD.addTex(64, 64, s);
    // the slick is hidden by Flat Zone's own animation until it is spilled, and black on a dark floor: its shadow becomes a light rim round it
    KIT.scenes.fz.models[3].forEach((j, i) => { j.an = null; if (i === 18) { j.t = [0, -28.914783, -1.4]; j.s = [1.05, 1.16, 1]; for (const x of j.d) { x.dif = x.amb = [150, 120, 200, 255]; x.al = 1; x.an = null; } } });
    // the Klaptrap's jaws without its path along Jungle Japes
    KIT.scenes.klap.models[3].forEach((j, i) => { if (i < 3 && j.an) j.an = Object.assign({}, j.an, {tr: j.an.tr.filter(q => q.t > 7 || i === 2 && q.t < 5)}); });
    for (const k in P) prepare(P[k]); begin(2); say();
  },
  tick() {
    if (++step % slow) return; age++; t++;
    const want = mode === "cards" || mode === "won" && t > 70 ? WHOLE() : MATCH(), v = mode === "cards" || mode === "won" ? .07 : .06; eye = eye.map((e, i) => e + (want[i] - e) * v);
    live(); crew.forEach(walk);
    if (mode === "won" && t === 120) { if (losers.length) pause(); }
    if (mode === "in" && t === 62) { mode = "play"; pieces.forEach(q => { q.spent = 0; }); }
    pauseStep(); say();
  },
  press(b) {
    const c = mine();
    if (b === "ko") { if (mode === "cards" || mode === "won") return; mode = "play"; crew.filter(p => p.i !== players - 1 || players === 1).forEach(p => { if (!p.out) { p.y = 6; p.x = p.i % 2 ? 70 : -70; struck(p, p.x > 0 ? 0 : 0, p.y, 20); knocked(p); } }); return; }
    if (b === "many") { begin(players % 4 + 1 === 1 ? 2 : players + 1); says = players + " players: " + (players - 1) + (players > 2 ? " of them place" : " places") + " after each point."; return; }
    if (b === "fill") { fill(); return; }
    if (b === "auto") { who = who === "you" ? "auto" : "you"; says = who === "you" ? "You play player 1." : "The page plays by itself."; return; }
    if (b === "slow") { slow = slow === 1 ? 5 : 1; says = slow === 1 ? "Full speed." : "Slow motion."; return; }
    if (!c || who !== "you") return;
    if (c.state === "pick") { const N = live8(c), row = LAY[cards.length].cols < 8, was = c.at; if (b === "left") c.at = (c.at + N - 1) % N; if (b === "right") c.at = (c.at + 1) % N; if (row && b === "down" && c.at < 4) c.at = Math.min(N - 1, c.at + 4); if (row && b === "up" && c.at > 3) c.at -= 4; if (c.at !== was) c.moved = age; if (b === "a") choose(c); if (b === "x" || b === "y") reroll(c); }
    else if (c.state === "place") { const d = P[c.piece]; if (b === "a") put(c); if (b === "b") { const left = c.left; go(c, "deal"); c.s = 49; c.piece = null; c.left = Math.min(PICK, left); says = "Back to the cards."; }
      if (b === "x" || b === "y") { if (d.turn === "face") c.turn = -c.turn || 1; else if (d.turn === "spin") c.turn += (b === "x" ? -1 : 1) * PI / 4; } }
    say();
  },
  draw, test, P, face, state: () => ({mode, t, eye, pieces, cards, crew, shots, says}),
};
function fill() {   // twelve pieces at once, to see a full stage and which goes next
  pieces = []; const c = {turn: 0, x: 0, y: 0}, L = ["ledge", "fire", "klap", "knee", "mine", "ray", "cloud", "rest", "oil", "bumper", "sword", "flower"], AT = [[-85, 45], [85, 20], [-80, 5], [75, 60], [30, 5], [-40, 65], [40, 80], [-10, 85], [-30, 5], [0, 35], [-90, 75], [52, 5]];
  L.forEach((k, i) => { c.piece = k; c.turn = P[k].turn === "face" ? (AT[i][0] > 0 ? -1 : 1) : 0; [c.x, c.y] = AT[i]; snap(c); if (c.why) near(c); if (!c.why) pieces.push({k, x: c.gx, y: c.gy, turn: c.turn, by: i % players, born: age, dx: 0, dy: 0}); }); says = "Twelve pieces, the most there can be. The next one put down takes the oldest away; it blinks.";
}
function say() { const e = document.getElementById("says"); if (e && e.textContent !== says) e.textContent = says; }
})();
