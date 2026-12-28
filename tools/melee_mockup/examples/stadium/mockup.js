// SPDX-License-Identifier: GPL-2.0-or-later
// Stadium mode (working name): the single-player modes as a contest in turns. The host's menu, the vote or draw for an event,
// whose turn it is, the standings after each event, and the champion; and the small stage the others warm up on while the host sets
// it up (L, or the button under the page, shows it). All in Tournament mode's parts. Design:
// docs/stadium-mode-2026-12-22.md. The events themselves aren't in the mockup: A stands in for playing one.
"use strict";
const MOCKUP = (() => {
const C = KIT.colour, PORT = [[1, .35, .33, 1], [.45, .56, 1, 1], [1, .8, .25, 1], [.35, .85, .42, 1]];
const WHO = [{n: "Ann", c: 2, k: 0}, {n: "Bob", c: 9, k: 1}, {n: "Eve", c: 15, k: 0}, {n: "Max", c: 0, k: 2}];   // as they came from the character select; the host first
// name, what the score is, lower is better, what it says, four example scores, the only fighters who can play it (it comes up only when everyone is one of them)
const time = f => Math.floor(f / 3600) + ":" + String(Math.floor(f / 60) % 60).padStart(2, "0") + "." + String(Math.floor(f % 60 * 100 / 60)).padStart(2, "0");
const feet = v => v.toFixed(1) + " ft", num = u => { const [one, more] = u.split("|"); return v => v + " " + one + (v === 1 ? "" : more || "s"); }, secs = f => (f / 60).toFixed(2) + " s";
const MODES = [
  ["Home-Run Contest", [["Home-Run Contest", "Send Sandbag as far as you can.", 0, feet, [1187.4, 903.1, 412.7, 1322.9]]]],
  ["Break the Targets", [["Break the Targets", "Break all ten as fast as you can.", 1, time, [1021, 948, 1630, 1204]]]],
  ["Multi-Man Melee", [["10-Man Melee", "Knock out ten as fast as you can.", 1, time, [702, 655, 1190, 655]], ["100-Man Melee", "Knock out a hundred as fast as you can.", 1, time, [9120, 10020, 11800, 8840]],
    ["3-Minute Melee", "The most KOs in three minutes.", 0, num("KO"), [71, 64, 38, 77]], ["15-Minute Melee", "The most KOs in fifteen minutes.", 0, num("KO"), [240, 201, 133, 262]],
    ["Endless Melee", "The most KOs before you are knocked out.", 0, num("KO"), [118, 94, 41, 130]], ["Cruel Melee", "The most KOs before you are knocked out.", 0, num("KO"), [5, 9, 2, 7]]]],
  ["Training CE", [["Eggs-ercise", "Break the most eggs in a minute.", 0, num("egg"), [31, 27, 34, 22]], ["Slalom", "Round the most poles in a minute.", 0, num("pole"), [44, 47, 29, 51]],
    ["Shined Blind", "The most shines in ten seconds.", 0, num("shine"), [38, 21, 11, 33], [2, 19]], ["Reaction Test", "The quickest average of five shines.", 1, v => v.toFixed(1) + " frames", [14.2, 15.8, 13.6, 15.8]],
    ["Under Fire", "Stall on the ledge while the lava rises.", 0, secs, [1310, 1544, 402, 988]],
    ["L-Cancel", "The most L-cancels in a minute.", 0, num("L-cancel"), [36, 41, 22, 39]], ["Ledgedash", "The most clean ledgedashes in a minute.", 0, num("ledgedash|es"), [9, 7, 2, 11]],
    ["Wavedash", "The most clean wavedashes in a minute.", 0, num("wavedash|es"), [24, 28, 15, 19]], ["Combo Training", "The longest combo in a minute.", 0, num("hit"), [11, 14, 6, 9]],
    ["SDI Training", "The most escapes in a row in a minute.", 0, num("escape"), [4, 2, 7, 3]], ["Ledgetech", "The most ledgetechs in a row in a minute.", 0, num("ledgetech"), [6, 5, 1, 8]],
    ["Ledgetech Counter", "The most ledgetechs of Marth's counter in a minute.", 0, num("ledgetech"), [3, 5, 1, 4], [2, 19]], ["Laser Land", "The most laser landings in a minute.", 0, num("landing"), [17, 8, 3, 12], [2, 19]]]],
];
const ON = MODES.map(m => m[1].map(e => !/100-Man|15-Minute|Endless/.test(e[0])));
// Break the Targets' stages in the character select's order: whose, and its portrait's number (Sheik has none, so 19 is Falco). The disc's 25 with ten targets; Sheik's (GrTSk.dat) was left unfinished, with three
const STAGES = [["Dr. Mario", 21], ["Mario", 8], ["Luigi", 7], ["Bowser", 5], ["Peach", 12], ["Yoshi", 17], ["Donkey Kong", 1], ["Captain Falcon", 0], ["Ganondorf", 24],
  ["Falco", 19], ["Fox", 2], ["Ness", 11], ["Ice Climbers", 14], ["Kirby", 4], ["Samus", 16], ["Zelda", 18], ["Link", 6], ["Young Link", 20],
  ["Pichu", 23], ["Pikachu", 13], ["Jigglypuff", 15], ["Mewtwo", 10], ["Mr. Game & Watch", 3], ["Marth", 9], ["Roy", 22]].map(([n, c]) => ({n, c, on: true, in: true}));   // on: the stage can come up; in: the fighter can be drawn by "Same fighter: Random"
const whose = q => q.n + (/s$/.test(q.n) ? "'" : "'s") + " stage", stagesOn = () => STAGES.filter(q => q.on).length, fightersIn = () => STAGES.filter(q => q.in).length, inPool = (w, q) => w === "fighters" ? q.in : q.on, poolSize = w => STAGES.filter(q => inPool(w, q)).length, targets = e => e[0] === "Break the Targets";
const ROWS = [["Events picked by", ["Vote", "Random"], 0], ["Length", ["3 events", "5 events", "7 events", "10 events", "Every event"], 1], ["Tries each", ["1", "2", "3"], 0], ["Turn order", ["Leader last", "By port"], 0], ["Same fighter", ["Off", "Vote", "Random"], 0], ["Events", null, 0]];
let s = "setup", t = 0, cur = 0, win = null, age = 0, col = 0, row = 0, spot = 0, where = null;
let round = 0, played = new Set(), wish = [], same = -1, ready = [], ev = null, list = [], votes = [], cast = [], pick = -1, order = [], at = 0, got = [], total = [0, 0, 0, 0], wins = [0, 0, 0, 0], before = [0, 0, 0, 0], tries = 0, wheel = null;
const go = n => { s = n; t = 0; }, rounds = () => Math.min([3, 5, 7, 10, 99][ROWS[1][2]], lit());   // never more than are on: none is played twice
const flat = c => c === 0 ? [[0, 0], [1, 0], ...MODES[2][1].map((_, i) => [2, i])] : MODES[3][1].map((_, i) => [3, i]).slice(c === 1 ? 0 : 7, c === 1 ? 7 : 13), COUNT = MODES.flatMap(m => m[1]).length, fits = (m, i) => { const only = MODES[m][1][i][5]; return !only || s === "setup" && ROWS[4][2] > 0 || WHO.every(p => only.includes(p.c)); }, open = (m, i) => ON[m][i] && fits(m, i), lit = () => MODES.reduce((n, m, k) => n + m[1].filter((_, i) => open(k, i)).length, 0);

// ---- the contest
const pool = () => MODES.flatMap((m, k) => m[1].map((e, i) => ({e, m: k, i})).filter(q => open(k, q.i)));
function next() {   // the next event, out of every one that is on and not played yet, whatever mode it is from
  before = total.slice(); got = []; at = 0; votes = []; cast = []; pick = -1;
  if (ROWS[0][2]) return spin(pool().map(q => Object.assign(q, {can: !played.has(q.e[0])})));
  list = pool().map(q => q.e).filter(e => !played.has(e[0])); while (list.length > 4) list.splice(Math.floor(Math.random() * list.length), 1);   // a vote is between four of them at random
  if (list.length === 1) { ev = list[0]; line(); go("turn"); } else { cur = 0; go("vote"); }
}
// "Same fighter": once the game starts the room agrees on one (a vote, over at once when all four are on the same, else the most votes after
// 20 seconds) or a wheel picks it; then everyone picks a costume, never one another player has
const could = c => MODES.some((m, k) => m[1].some((e, i) => ON[k][i] && (!e[5] || e[5].includes(c))));   // a fighter nothing that is on can be played with is out
const costumes = c => { let n = 0; while (n < 6 && KIT.character("s", c, n) !== -1) n++; return n; };
const drawable = () => ROWS[4][2] !== 2 || STAGES.some(q => q.in && could(q.c));   // the pool may hold no one that the events that are on allow
function begin() {
  WHO.forEach(p => { p.own = [p.c, p.k]; }); wish = []; same = -1; ready = []; spot = 0;
  if (!ROWS[4][2]) next(); else if (ROWS[4][2] === 1) go("fighter"); else spin(STAGES.filter(q => q.in).map(q => ({e: [q.n, "Everyone plays " + q.n + "."], c: q.c, can: could(q.c)})), 1);
}
function dress(c) { WHO.forEach((p, i) => { p.c = c; p.k = i; }); go("costume"); }
function change(i, d) {   // on to the next costume no one is ready in; a player still choosing who has it gets yours, so with four costumes and four players you still can
  const p = WHO[i], n = costumes(p.c), old = p.k; let k = old; do k = (k + d + n) % n; while (k !== old && WHO.some((q, j) => ready[j] && q.k === k));
  const other = WHO.find(q => q !== p && q.k === k); p.k = k; if (other) other.k = old;
}
// drawn at random: everyone is put on the stage below, and a wheel of every event that is on, in a new order each time, runs down and
// stops on one. Those already played go by grey, and it never stops on them
function spin(all, fighter) {
  for (let i = all.length - 1; i > 0; i--) { const j = Math.floor(Math.random() * (i + 1)); [all[i], all[j]] = [all[j], all[i]]; }
  const win_ = all.filter(q => q.can), to = all.indexOf(win_[Math.floor(Math.random() * win_.length)]); let rows = to; while (rows < 34) rows += all.length;
  pick = -1; wheel = {all, to, rows, fighter}; marks = []; bursts = []; soon = 0; pulse = {};
  crew.forEach((p, k) => Object.assign(p, {x: 125 + k * 130, y: 356, vx: 0, vy: 0, on: 0, dir: k < 2 ? 1 : -1, a: MOVE[p.i].wait, f: 0, jumps: 2, busy: 0, lag: 0, goal: null, was: {}, think: 0}));
  go("draw");
}
const OPEN = 16, STOP = 270, AFTER = 110;   // the box opens, the wheel stops, and what it says is left up
const turned = () => { const u = Math.max(0, Math.min(1, (t - OPEN) / (STOP - OPEN))); return wheel.rows * (1 - (1 - u) ** 3); };
function line() { order = [0, 1, 2, 3]; if (!ROWS[3][2] && round) order.sort((a, b) => total[a] - total[b] || a - b); tries = ROWS[2][2] + 1; played.add(ev[0]); const on = STAGES.filter(q => q.on); where = targets(ev) ? on[Math.floor(Math.random() * on.length)] : null; }   // one stage from the pool, the same for everyone
const better = (a, b) => ev[2] ? a < b : a > b;
const beaten = i => got.filter((v, j) => v !== undefined && j !== i && better(got[i], v)).length;   // a point for every player beaten
function score() { const i = order[at]; got[i] = ev[4][i]; if (++at < 4) return go("turn"); for (let j = 0; j < 4; j++) { total[j] += beaten(j); if (!got.some((v, q) => q !== j && better(v, got[j]))) wins[j]++; } go("result"); }
const rank = v => WHO.map((_, i) => i).sort((a, b) => v[b] - v[a] || wins[b] - wins[a] || a - b);

// ---- the stage to warm up on while the host sets the contest up: one fixed view, targets that keep coming, no damage and no
// winner. Its page is this one's own. The movement is a stand-in for the game's: only the look and the idea are to be agreed
const LAND = [[104, 536, 356], [122, 242, 288], [398, 518, 288], [260, 380, 220], [47, 592, 436]], SPOTS = [[150, 150], [230, 180], [320, 140], [410, 180], [490, 150], [182, 250], [458, 250], [320, 186], [320, 300], [210, 320], [430, 320], [76, 220], [564, 220], [76, 330], [564, 330]];
// the frame round the page is solid: its inside, and the title's plate hanging into it (all measured on the page). The last LAND is its floor
// while an event is drawn: the wheel's box, solid all round, in the top ledge's place. It is stood on till nothing of you is over it
const WHEEL = {l: 205, r: 435, t: 172, b: 266}, HALF = 13;
const drawing = () => s === "draw", land = () => drawing() ? LAND.map((q, n) => n === 3 ? [WHEEL.l - HALF, WHEEL.r + HALF, WHEEL.t] : q) : LAND, here = () => drawing() ? crew : crew.slice(1);   // the host is at the menu
const BOX = {l: 47, r: 592, t: 36, floor: 4, plate: [104, 536, 82]}, UNIT = 3.1;
const MOVE = {0: {h: 42, run: 3.5, g: .48, up: 8.8, wait: "Wait1", air: "JumpAerialF"}, 1: {h: 46, run: 3, g: .36, up: 8.1, wait: "Wait1", air: "JumpAerialF"}, 2: {h: 36, run: 2.3, g: .25, up: 6.7, wait: "Wait", air: "JumpAerialF1"}, 3: {h: 52, run: 3.7, g: .42, up: 8.8, wait: "Wait1", air: "JumpAerialF"}};
const crew = [0, 1, 2, 3].map(i => ({i, x: 80 + i * 120, y: 356, vx: 0, vy: 0, on: 0, dir: i === 3 ? -1 : 1, a: MOVE[i].wait, f: 0, jumps: 2, busy: 0, broke: 0, goal: null, was: {}, think: 0}));
let marks = [], bursts = [], view = "host", soon = 0, down = {}, pulse = {};
addEventListener("keydown", e => { const b = {ArrowLeft: "left", ArrowRight: "right", ArrowUp: "up", ArrowDown: "down", Enter: "a", x: "x"}[e.key]; if (b) down[b] = 1; }, true);
addEventListener("keyup", e => { const b = {ArrowLeft: "left", ArrowRight: "right", ArrowUp: "up", ArrowDown: "down", Enter: "a", x: "x"}[e.key]; if (b) down[b] = 0; }, true);
addEventListener("blur", () => { down = {}; });
function held(b) {
  if (down[b]) return true;
  for (const p of navigator.getGamepads ? navigator.getGamepads() : []) { if (!p) continue; const x = p.axes[0] || 0, y = p.axes[1] || 0, on = i => p.buttons[i] && p.buttons[i].pressed; if ({a: on(0), x: on(2) || on(3), left: on(14) || x < -.4, right: on(15) || x > .4, up: on(12) || y < -.6, down: on(13) || y > .6}[b]) return true; }
  return false;
}
function play1(p) {   // what the player, or a stand-in for one, holds this frame
  if (p.i === (drawing() ? 0 : view === "wait" ? 1 : -1)) { const q = {}; for (const b of ["a", "x", "left", "right", "up", "down"]) { q[b] = held(b) || pulse[b] > 0; if (pulse[b] > 0) pulse[b]--; } return {l: q.left, r: q.right, j: q.up || q.x, a: q.a, d: q.down}; }
  if (--p.think <= 0 || !marks.includes(p.goal) || p.goal.hit) { const open = marks.filter(m => !m.hit && !crew.some(q => q !== p && q.goal === m)); p.goal = open[(KIT.t + p.i) % (open.length || 1)] || null; p.think = 200; }
  const top = drawing() && p.i > 1, m = top ? {x: 320 + (p.i === 2 ? -50 : 50), y: WHEEL.t - 24} : p.goal; if (!m) return {};   // two of the stand-ins make for the box's top
  if (drawing() && m.y < WHEEL.t && Math.abs(m.x - 320) < 128 && p.y > WHEEL.t) {   // up there by way of a ledge at the side, then over the edge
    const side = p.x < 320 ? -1 : 1, up = p.on === 1 || p.on === 2 || p.on === null && p.y < 290, x = 320 + side * (up ? 100 : 160), hop = (KIT.t + p.i * 7) % 22 < 3;
    return {l: p.x - x > 8, r: x - p.x > 8, j: hop && (up || Math.abs(p.x - x) < 40)};
  }
  const dx = m.x - p.x, dy = m.y - (p.y - 24), near = Math.abs(dx) < 34 && Math.abs(dy) < 30, beat = (KIT.t + p.i * 7) % 16 < 3;
  const shut = drawing() && p.y > WHEEL.t && p.y - 60 < WHEEL.b && (dx > 14 && Math.abs(p.x - WHEEL.l + HALF) < 3 || dx < -14 && Math.abs(p.x - WHEEL.r - HALF) < 3);   // the box is in the way: over it
  return {l: dx < -14, r: dx > 14, j: beat && shut || beat && dy < -24 && Math.abs(dx) < 130, a: near && beat, d: dy > 50 && Math.abs(dx) < 60 && beat};
}
function warm() {
  if (soon-- <= 0 && marks.filter(m => !m.hit).length < 5) { const free = SPOTS.filter(([x, y]) => !(drawing() && x > WHEEL.l - 25 && x < WHEEL.r + 25 && y > WHEEL.t - 25 && y < WHEEL.b + 25) && !marks.some(m => m.x === x && m.y === y)), q = free[Math.floor(Math.random() * free.length)]; if (q) marks.push({x: q[0], y: q[1], t: 0, hit: 0}); soon = 45; }
  for (const m of marks) m.t++; marks = marks.filter(m => !m.hit); for (const b of bursts) b.t++; bursts = bursts.filter(b => b.t < 40);
  const L = land();
  for (const p of here()) {
    const M = MOVE[p.i], q = play1(p), press = b => q[b] && !p.was[b], anim = a => { if (p.a !== a) { p.a = a; p.f = 0; } };
    if (p.lag > 0) { p.lag--; p.was = q; continue; }   // both stop for the hit, as in a match
    p.f++;
    const ground = p.on !== null, way = q.r ? 1 : q.l ? -1 : 0;
    if (p.busy > 0) p.busy--;
    if (press("a") && !p.busy) { anim(ground ? "Attack11" : "AttackAirN"); p.f = 0; p.busy = ground ? 20 : 34; p.hit = 1; }
    if (ground) {
      if (!p.busy) { if (way) p.dir = way; p.vx += (way * M.run - p.vx) * .35; anim(way ? "Run" : p.a === "Landing" && p.f < 8 ? "Landing" : M.wait); } else p.vx *= .8;
      if (press("j") && !p.busy) { p.on = null; p.vy = -M.up; p.jumps = 1; anim("JumpF"); } else if (press("d") && p.on > 0 && p.on < BOX.floor && !(drawing() && p.on === 3)) { p.on = null; p.y += 2; p.jumps = 1; anim("Fall"); }
      else if (p.x < L[p.on][0] || p.x > L[p.on][1]) { p.on = null; p.jumps = 1; if (!p.busy) anim("Fall"); }
    } else {
      p.vx += way * .22; p.vx = Math.max(-M.run * .85, Math.min(M.run * .85, p.vx)); if (!way) p.vx *= .985;
      if (press("j") && p.jumps > 0 && !p.busy) { p.jumps--; p.vy = -M.up * .94; anim(M.air); p.f = 0; }
      p.vy = Math.min(p.vy + M.g, 8); const y = p.y; p.y += p.vy;
      if (!p.busy && p.f > 34 || p.a === "AttackAirN" && !p.busy) anim("Fall");
      if (p.vy > 0) L.forEach(([x0, x1, top], n) => { if (p.on === null && y <= top && p.y >= top && p.x >= x0 && p.x <= x1 && !(n && n < BOX.floor && !(drawing() && n === 3) && q.d)) { p.on = n; p.y = top; p.vy = 0; p.busy = 0; p.jumps = 2; anim("Landing"); } });
    }
    p.x += p.vx; solid(p, M.h);
    if (p.busy && p.f >= 4 && p.f < 22) for (const m of marks) {
      const x = p.x + p.dir * (p.a === "Attack11" ? 22 : 6), y = p.y - 26; if (m.hit || Math.hypot(m.x - x, m.y - y) >= 36) continue;
      // the game's break: the target is gone at once, its own effect (0x442) where it was, the hit's spark (0x3E8, by the damage) where it was touched
      const hurt = p.a === "Attack11" ? 4 : 12, u = Math.min(1, 12 / (Math.hypot(m.x - x, m.y - y) || 1));
      m.hit = 1; p.broke++; p.lag = Math.floor(hurt / 3 + 3); bursts.push({x: m.x, y: m.y, hx: m.x + (x - m.x) * u, hy: m.y + (y - m.y) * u, t: 0, seed: Math.random() * 12 | 0, spark: "spark" + hurt, scale: Math.min(1.5, .04 * hurt + .3)});
    }
    p.was = q;
  }
}
function solid(p, h) {   // against the frame: its sides, its top, and the title's plate from below and from the side; and against the wheel's box
  const w = HALF, [a, b, low] = BOX.plate;
  if (p.x < BOX.l + w || p.x > BOX.r - w) { p.x = Math.max(BOX.l + w, Math.min(BOX.r - w, p.x)); p.vx = 0; }
  if (p.y - h < low && p.x + w > a && p.x - w < b) {
    const in_ = Math.min(p.x + w - a, b - p.x + w), up = low - p.y + h;
    if (up <= in_) { p.y = low + h; p.vy = Math.max(0, p.vy); } else { p.x = p.x < 320 ? a - w : b + w; p.vx = 0; }
  }
  if (drawing() && t >= OPEN && p.y > WHEEL.t && p.y - h < WHEEL.b && p.x + w > WHEEL.l && p.x - w < WHEEL.r) {
    const in_ = Math.min(p.x + w - WHEEL.l, WHEEL.r - p.x + w), up = WHEEL.b - p.y + h;
    if (up < in_ && p.vy <= 0) { p.y = WHEEL.b + h; p.vy = 0; } else { p.x = p.x < 320 ? WHEEL.l - w : WHEEL.r + w; p.vx = 0; }
  }
  if (p.y - h < BOX.t) { p.y = BOX.t + h; p.vy = Math.max(0, p.vy); }
}
function waiting() {
  const box = KIT.scenes.tour2.models[6][0].d[0].tex[0].im, line = [.64, .62, .72, 1], k = canvas_();
  if (drawing()) KIT.text(pick >= 0 ? wheel.all[pick].e[1] : wheel.fighter ? "One fighter for everyone" : "Event " + (round + 1) + " of " + rounds(), 60, 97, {w: 520, align: 1, size: [.5, .54], col: pick >= 0 ? C.white : C.grey});
  else KIT.text(ROWS.slice(0, 4).map(r => r[0] === "Tries each" ? r[1][r[2]] + (r[2] ? " tries" : " try") : r[1][r[2]]).join("  /  ") + "  /  " + lit() + " can come up" + (ROWS[4][2] ? "  /  Same fighter" : ""), 60, 97, {w: 520, align: 1, size: [.46, .5], col: C.grey});
  for (const [x0, x1, y] of LAND.slice(0, drawing() ? 3 : BOX.floor)) { const h = y === 356 ? 16 : 11; KIT.rect(x0 + 2, y + 1, x1 - 2, y + h - 1, [.05, .05, .1, .92]); KIT.frame9(box, x0 - 3, y - 2, x1 + 3, y + h + 2, h / 2 + 1, 1, line); }
  if (drawing()) wheelBox(box, line);
  here().forEach((p, n) => { const x = drawing() ? 140 + n * 104 : 170 + n * 124; face(p.i, x, 392, 24); KIT.text(WHO[p.i].n, x + 16, 392, {w: 50, size: [.48, .52], col: PORT[p.i]}); if (!drawing()) KIT.text(String(p.broke), x + 66, 392, {w: 30, size: [.6, .64]}); });
  const all = () => {
    for (const m of marks) if (!m.hit) KIT.item("target", m.x, m.y, UNIT * Math.min(1, m.t / 8), 0);
    for (const p of here()) { const A = KIT.fighters[WHO[p.i].n].anims[p.a], loop = p.a === "Run" || p.a === "Fall" || p.a === MOVE[p.i].wait; KIT.actor(WHO[p.i].n, p.a, loop ? p.f % A.end : Math.min(p.f, A.end), p.x, p.y, UNIT, p.dir * Math.PI / 2); }
    for (const b of bursts) { KIT.effect("break", b.x, b.y, UNIT, b.t, {seed: b.seed}); KIT.effect(b.spark, b.hx, b.hy, UNIT, b.t, {seed: b.seed, scale: b.scale}); }
  };
  // inside the frame only: under the title's plate, and the corners beside it when something is up there
  const [a, b, low] = BOX.plate, high = here().some(p => p.y < low + 70) || bursts.some(q => q.y < low + 150);
  gl.enable(gl.SCISSOR_TEST);
  for (const [x0, y0, x1, y1] of [[BOX.l, low, BOX.r, 436], ...(high ? [[BOX.l, BOX.t, a, low], [b, BOX.t, BOX.r, low]] : [])]) { gl.scissor(x0 * k, (480 - y1) * k, (x1 - x0) * k, (y1 - y0) * k); KIT.stage(all); }
  gl.disable(gl.SCISSOR_TEST);
}
function wheelBox(box, line) {   // the ledges' own outline round a drum of names that turns: a row's height and light go by how far round it is
  const u = Math.min(1, t / OPEN), mid = (WHEEL.t + WHEEL.b) / 2, half = (WHEEL.b - WHEEL.t) / 2 * u, R = 41, n = 20, x0 = WHEEL.l, x1 = WHEEL.r;
  for (let i = 0; i < n; i++) { const a = -half + 2 * half * i / n, k = Math.sqrt(Math.max(0, 1 - ((a + half / n) / (half || 1)) ** 2)); KIT.rect(x0 + 2, mid + a, x1 - 2, mid + a + 2 * half / n + .3, [.03 + .1 * k, .03 + .1 * k, .06 + .17 * k, .95]); }
  if (u === 1) {
    const at_ = turned(), N = wheel.all.length, near_ = Math.round(at_), won = pick >= 0;
    for (let k = near_ - 3; k <= near_ + 3; k++) {
      const a = (k - at_) * .56, c = Math.cos(a); if (Math.abs(a) > 1.42) continue;
      const q = wheel.all[((k % N) + N) % N], here_ = k === near_, col = won && here_ ? C.gold : q.can ? C.white : C.dim;
      KIT.text(q.e[0], x0 + 14, mid + R * Math.sin(a), {w: x1 - x0 - 28, align: 1, size: [.58, .64 * c], col: [col[0], col[1], col[2], (col[3] === undefined ? 1 : col[3]) * (won && !here_ ? .3 : 1) * c]});
    }
    const g = won && t < STOP + 40 && t % 10 < 5 ? [1, 1, .8, 1] : [.95, .7, .15, 1]; KIT.frame9(box, x0 + 5, mid - 14, x1 - 5, mid + 14, 7, 1, g);   // the row that counts
  }
  KIT.frame9(box, x0 - 1, mid - half - 1, x1 + 1, mid + half + 1, 8, 1, line);
}
const canvas_ = () => document.getElementById("c").width / 640;

// ---- parts
const face = (i, x, y, w) => { const p = KIT.character("s", WHO[i].c, WHO[i].k); if (p !== -1) KIT.picture(p, x - w / 2, y - w / 2, x + w / 2, y + w / 2); };
const portrait = (i, x, y, h) => { const w = h * 136 / 188, p = KIT.character("p", WHO[i].c, WHO[i].k), q = PORT[i]; KIT.rect(x - w / 2, y - h / 2, x + w / 2, y + h / 2, [q[0] * .42, q[1] * .42, q[2] * .42, .92]); if (p !== -1) KIT.picture(p, x - w / 2, y - h / 2, x + w / 2, y + h / 2); };
const ease = (a, b, n) => { const u = Math.max(0, Math.min(1, (t - a) / (b - a))); return n ? 1 - (1 - u) ** 2 : u; };
function people(now) {   // Tournament's line of players along the top: who plays now in the inner frame, then who comes after
  HSD.draw(KIT.scenes.tour4.models[1], {f: 0, jf: {3: now.length, 6: 1}});
  now.forEach((i, k) => { const x = 6 * k - 21.5; HSD.draw(KIT.scenes.tour4.models[3], {f: WHO[i].c + WHO[i].k * 30, t: [x, 17, .01]}); });
}
const header = () => s === "setup" ? (view === "wait" ? "Ann is setting up the contest." : "Set up the contest.") : s === "vote" ? "Vote for the next event." : s === "draw" ? (wheel.fighter ? "The fighter is..." : "The next event is...") : s === "fighter" ? "Agree on one fighter." : s === "costume" ? "Choose your costume." : s === "result" ? ev[0] : "";

function setup() {
  ROWS.forEach((r, i) => {
    if (t < i * 4) return; const y = 118 + i * 34.6, f = i === cur && !win;
    KIT.plate(108, y, 424, f, {value: [230, 380]}); KIT.text(r[0], 124, y);
    KIT.text(r[1] ? r[1][r[2]] : lit() + " of " + COUNT, 340, y, {w: 146, align: 1});
  });
  if (t < 20) return;
  WHO.forEach((p, i) => { const x = 158 + i * 108; face(i, x - 18, 338, 26); KIT.text(p.n, x, 338, {w: 60, size: [.5, .54], col: PORT[i]}); });
  const tip = [["Everyone votes on each event.", "A wheel of all the events picks each one."][ROWS[0][2]], rounds() < [3, 5, 7, 10, 0][ROWS[1][2]] ? "Only " + rounds() + " can come up, so the contest has " + rounds() + "." : ROWS[1][2] === 4 ? "Every event that is on, once each." : "How many events the contest has.", ["One try at each event.", "Your best of two tries counts.", "Your best of three tries counts."][ROWS[2][2]], ["Whoever has the most points plays last.", "Player 1 first, then 2, 3 and 4."][ROWS[3][2]], ["Everyone plays the fighter they came with.", "You all agree on one fighter, then pick costumes.", "A wheel picks one of " + fightersIn() + (fightersIn() > 1 ? " fighters" : " fighter") + ", then you pick costumes."][ROWS[4][2]], "Choose which events can come up."][cur];
  KIT.text(!lit() ? "No event can come up: turn one on." : !drawable() ? "These events need Fox or Falco in the fighter pool." : tip, 60, 376, {w: 520, align: 1, size: [.56, .6], col: C.grey});
}
function events() {   // which events can come up: vanilla's in the first column, Training CE's in the other two
  KIT.rect(0, 0, 640, 480, [0, 0, 0, .72]);
  if (!KIT.window(48, 88, 592, 404, "EVENTS", age, lit() + " of " + COUNT)) return;
  const [cm, ci] = flat(col)[row]; KIT.text(targets(MODES[cm][1][ci]) ? "Stages that can come up: " + stagesOn() + " of " + STAGES.length : fits(cm, ci) ? (MODES[cm][1][ci][5] ? "Comes up only if the fighter is Fox or Falco." : MODES[cm][1][ci][1]) : "Only when everyone is Fox or Falco.", 248, 385, {w: 330, align: 1, size: [.46, .5], col: C.grey});
  for (const c of [0, 1, 2]) {
    const x = 58 + c * 177; if (c < 2) KIT.text(c ? "Training CE" : "Melee", x + 4, 125, {size: [.46, .5], col: C.gold});
    flat(c).forEach(([m, i], k) => { const y = 152 + k * 31, on = open(m, i), f = col === c && row === k; KIT.plate(x, y, 170, f, {scale: .66}); KIT.text(MODES[m][1][i][0], x + 11, y, {w: 106, size: [.42, .5], col: on ? C.white : C.dim}); KIT.text(on ? "On" : fits(m, i) ? "Off" : "-", x + 119, y, {w: 28, align: 1, size: [.42, .5], col: on ? C.green : C.dim}); });
  }
}
function grid(top, on, over) {   // the 25 as the character select has them; a dark one is out
  const edge = KIT.scenes.tour2.models[6][0].d[0].tex[0].im, W = 48, H = 66;
  STAGES.forEach((q, i) => {
    const line = Math.floor(i / 9), x = 320 + (i % 9 - (line === 2 ? 3 : 4)) * 57, y = top + line * 76, p = KIT.character("p", q.c, 0), lit_ = on(q, i), v = lit_ ? 1 : .22;
    KIT.rect(x - W / 2, y - H / 2, x + W / 2, y + H / 2, lit_ ? [.2, .22, .36, 1] : [.05, .05, .08, 1]); if (p !== -1) KIT.picture(p, x - W / 2, y - H / 2, x + W / 2, y + H / 2, {col: [v, v, v, 1]});
    KIT.frame9(edge, x - W / 2 - 3, y - H / 2 - 3, x + W / 2 + 3, y + H / 2 + 3, 7, 1, i === spot ? [1, .75, .15, 1] : lit_ ? [.55, .55, .66, 1] : [.25, .25, .3, 1]);
    if (over) over(i, x, y);
  });
}
function walk(h, d) {   // the cursor over it
  const line = Math.floor(spot / 9), n = [9, 9, 7], c = spot % 9;
  if (h) spot = line * 9 + (c + h + n[line]) % n[line];
  else if (d) { const to = (line + d + 3) % 3, at_ = c + (line === 2 ? 1 : 0) - (to === 2 ? 1 : 0); spot = to * 9 + Math.max(0, Math.min(n[to] - 1, at_)); }
}
function fighter() {   // the vote for one fighter: each player's own stock icon on the one they want, in their colour
  grid(136, (q, i) => could(q.c) && (same < 0 || same === i), (i, x, y) => WHO.map((_, p) => p).filter(p => wish[p] === i).forEach((p, k) => {
    const X = x - 12 + (k % 2) * 24, Y = y + 21 - (k >> 1) * 23; KIT.rect(X - 11, Y - 11, X + 11, Y + 11, PORT[p]); KIT.rect(X - 9.5, Y - 9.5, X + 9.5, Y + 9.5, [.06, .06, .1, 1]); face(p, X, Y, 18);
  }));
  const q = STAGES[same >= 0 ? same : spot]; KIT.text(q.n, 60, 344, {w: 520, align: 1, size: [.7, .74], col: same >= 0 ? C.gold : C.white});
  if (same >= 0) KIT.text("Everyone plays " + q.n + ".", 60, 376, {w: 520, align: 1, size: [.56, .6], col: C.grey});
  else { KIT.text("It ends when everyone is on the same one.", 60, 368, {w: 520, align: 1, size: [.5, .54], col: C.grey}); KIT.text(String(Math.max(0, 20 - Math.floor(t / 60))), 290, 391, {w: 60, align: 1, size: [.7, .76]}); }
}
function costume() {
  WHO.forEach((p, i) => {
    const x = 128 + i * 128, e = 1 - ease(i * 4, i * 4 + 12, 1); if (t < i * 4) return;
    portrait(i, x, 222 + 14 * e, 150); KIT.text(p.n, x - 55, 118, {w: 110, align: 1, size: [.6, .64], col: PORT[i]}); face(i, x, 318, 28);
    if (ready[i]) KIT.text("Ready", x - 55, 348, {w: 110, align: 1, size: [.56, .6], col: C.gold});
    else { KIT.text(p.k + 1 + " of " + costumes(p.c), x - 55, 348, {w: 110, align: 1, size: [.5, .54], col: C.grey}); if (!i) for (const d of [-1, 1]) KIT.text(d < 0 ? "<" : ">", x + d * 34 - 10, 318, {w: 20, align: 1, size: [.6, .64], col: C.gold}); }
  });
  KIT.text(String(Math.max(0, 15 - Math.floor(t / 60))), 290, 386, {w: 60, align: 1, size: [.7, .76]});
}
function pools() {   // Break the Targets' stages, or the fighters Random draws from: a dark one never comes up
  KIT.rect(0, 0, 640, 480, [0, 0, 0, .72]);
  if (!KIT.window(48, 88, 592, 404, win === "fighters" ? "RANDOM: FIGHTERS" : "BREAK THE TARGETS: STAGES", age, poolSize(win) + " of " + STAGES.length)) return;
  grid(153, q => inPool(win, q));
  const q = STAGES[spot], in_ = inPool(win, q); KIT.text(win === "fighters" ? q.n : whose(q), 60, 366, {w: 400, align: 1, size: [.6, .64]}); KIT.text(in_ ? "On" : "Off", 470, 366, {w: 60, align: 1, size: [.6, .64], col: in_ ? C.green : C.dim});
}
function choose() {   // the vote
  KIT.text("Event " + (round + 1) + " of " + rounds(), 60, 100, {w: 520, align: 1, size: [.5, .54], col: C.grey});
  list.forEach((e, i) => {
    const y = 142 + i * 50, chosen = pick === i, lit = pick < 0 ? cur === i : chosen, off = pick >= 0 && !chosen;
    KIT.plate(108, y, 424, lit, {scale: 1.15, tint: off ? [.45, .45, .45, 1] : undefined});
    KIT.text(e[0], 128, y, {w: 240, col: off ? C.dim : chosen ? C.gold : C.white});
    const x = 128 + Math.min(240, KIT.width(e[0])) + 24; cast.filter(p => votes[p] === i).forEach((p, k) => face(p, x + k * 27, y, 24));   // right after the name, in the order they voted
  });
  const e = list[pick >= 0 ? pick : cur]; KIT.text(e[1], 60, 350, {w: 520, align: 1, size: [.56, .6], col: C.grey});
  if (pick < 0) KIT.text(String(Math.max(0, 10 - Math.floor(t / 60))), 290, 386, {w: 60, align: 1, size: [.8, .86]});
}
function turn() {
  const i = order[at];
  people(order.slice(at).concat(order.slice(0, at)).slice(0, 4 - at));
  KIT.text(ev[0], 60, 126, {w: 520, align: 1, size: [.8, .86], col: C.gold}); KIT.text(where ? "Break all ten as fast as you can on " + whose(where) + "." : ev[1], 60, 156, {w: 520, align: 1, size: [.56, .6], col: C.grey});
  if (t < 6) return;
  const x = 220 - 60 * (1 - ease(6, 18, 1)); portrait(i, x, 272, 176);
  if (t > 14) KIT.sharp(WHO[i].n, 410, 226, 34, {plain: 1, enter: t - 14, w: 220, col: PORT[i].slice(0, 3)});
  if (t > 30) {
    KIT.text(at ? "Score to beat" : "First to play", 300, 276, {w: 220, align: 1, size: [.56, .6], col: C.grey});
    if (at) { const b = got.reduce((q, v, j) => v !== undefined && (q < 0 || better(v, got[q])) ? j : q, -1); face(b, 340, 306, 24); KIT.text(ev[3](got[b]), 358, 306, {w: 160, size: [.7, .74]}); }
    if (tries > 1) KIT.text("Best of " + tries + " tries", 300, 338, {w: 220, align: 1, size: [.5, .54]});
  }
}
function play() {
  KIT.rect(0, 0, 640, 480, [0, 0, 0, 1]); face(order[at], 320, 190, 48);
  KIT.text(WHO[order[at]].n + " plays " + ev[0] + ".", 40, 236, {w: 560, align: 1, size: [.7, .74]});
  KIT.text("The event itself runs here. The others watch it live.", 40, 270, {w: 560, align: 1, size: [.5, .54], col: C.grey});
}
function result() {   // the event's scores best first, then the points go to the totals and the rows change places
  const byScore = [0, 1, 2, 3].sort((a, b) => better(got[a], got[b]) ? -1 : better(got[b], got[a]) ? 1 : a - b), byTotal = rank(total), move = ease(120, 144, 1);
  const count = Math.min(1, Math.max(0, (t - 70) / 30));
  if (t > 20) { KIT.text("Score", 300, 103, {w: 120, align: 1, size: [.46, .5], col: C.grey}); KIT.text("Points", 400, 103, {w: 90, align: 1, size: [.46, .5], col: C.grey}); }
  byScore.forEach((i, k) => {
    if (t < 6 + (3 - k) * 10) return;   // last place first
    const y = 134 + (k + (byTotal.indexOf(i) - k) * move) * 54, pts = beaten(i), place = 1 + got.filter((v, j) => j !== i && better(v, got[i])).length, led = move === 1 && total[i] === Math.max(...total);
    KIT.plate(96, y, 448, led, {scale: 1.25}); KIT.text(String(move < 1 ? place : 1 + total.filter(v => v > total[i]).length), 108, y, {w: 30, align: 1, size: [.8, .86]});
    face(i, 160, y, 32); KIT.text(WHO[i].n, 186, y, {w: 110, col: PORT[i]});
    KIT.text(ev[3](got[i]), 300, y, {w: 120, align: 1, size: [.56, .6], col: place === 1 ? C.gold : C.white});
    KIT.text(String(before[i] + Math.round(pts * count)), 414, y, {w: 60, align: 1, size: [.8, .86]});
    if (t > 50 && t < 118 && pts) KIT.text("+" + pts, 462, y, {w: 40, align: 1, size: [.56, .6], col: C.green});
  });
  if (t > 144) KIT.text("Event " + (round + 1) + " of " + rounds(), 60, 356, {w: 520, align: 1, size: [.56, .6], col: C.grey});
}
function champion() {   // Tournament's own Champion with its wreath and stand (GmTou3p model 0, its third animation, 110 frames), 5 units higher
  const all = rank(total), w = all[0];
  if (t > 84) portrait(w, 320, 222, 104 * ease(84, 98, 1)); HSD.draw(KIT.scenes.champ.models[0], {f: Math.min(t, 110), t: [0, 5, 0]});
  if (t > 112) KIT.sharp(WHO[w].n, 320, 372, 28, {plain: 1, enter: t - 112, w: 200, col: PORT[w].slice(0, 3)});
  if (t > 130) all.forEach((i, k) => { const x = k % 2 ? 470 : 60, y = 300 + (k >> 1) * 38; KIT.text(String(k + 1), x, y, {w: 16, size: [.56, .6], col: C.grey}); face(i, x + 32, y, 26); KIT.text(WHO[i].n, x + 50, y, {w: 48, size: [.5, .54], col: PORT[i]}); KIT.text(String(total[i]), x + 96, y, {w: 26, align: 2, size: [.6, .64]}); });
}
return {
  tick() {
    t++; age++;
    if (s === "setup") warm();
    if (s === "vote" && pick < 0) {
      [[1, 100, 1], [2, 170, 0], [3, 230, 1]].forEach(([p, f, v]) => { if (t === f) { votes[p] = v % list.length; cast.push(p); } });
      if (t >= 600 || [0, 1, 2, 3].every(p => votes[p] !== undefined)) { const n = list.map((_, i) => votes.filter(v => v === i).length); pick = n.indexOf(Math.max(...n)); t = 1000; }
    }
    if (s === "fighter" && same < 0) {   // the stand-ins have their say, then come round to yours
      [[1, 90, 23], [2, 150, 20], [3, 210, 7]].forEach(([p, f, v]) => { if (t === f) wish[p] = could(STAGES[v].c) ? v : STAGES.findIndex(q => could(q.c)); if (t > 300 + p * 40 && wish[0] !== undefined) wish[p] = wish[0]; });
      if ([0, 1, 2, 3].every(p => wish[p] !== undefined && wish[p] === wish[0])) same = wish[0];
      else if (t >= 1200) { const n = STAGES.map((_, i) => could(STAGES[i].c) ? wish.filter(v => v === i).length : -1), most = n.map((v, i) => i).filter(i => n[i] === Math.max(...n)); same = most[Math.floor(Math.random() * most.length)]; }
      if (same >= 0) t = 2000;
    }
    if (s === "fighter" && t === 2080) dress(STAGES[same].c);
    if (s === "costume") {
      [[1, 70, 130], [2, 100, 190], [3, 40, 100]].forEach(([p, f, g]) => { if (t === f && !ready[p]) change(p, 1); if (t === g) ready[p] = 1; });
      if (t < 1000 && (t >= 900 || [0, 1, 2, 3].every(p => ready[p]))) { ready = [1, 1, 1, 1]; t = 1000; } if (t === 1050) next();
    }
    if (s === "draw") {
      warm(); if (t === STOP) { const q = wheel.all[wheel.to]; pick = wheel.to; if (!wheel.fighter) ev = q.e; }
      if (t === STOP + AFTER) { if (wheel.fighter) dress(wheel.all[pick].c); else { line(); go("turn"); } }
    }
    if (s === "vote" && pick >= 0 && t === 1080) { ev = list[pick]; line(); go("turn"); }
  },
  press(b) {
    const d = b === "down" ? 1 : b === "up" ? -1 : 0, h = b === "right" ? 1 : b === "left" ? -1 : 0;
    if (s === "setup" && b === "l" && !win) { view = view === "wait" ? "host" : "wait"; return; }
    if (s === "draw" || s === "setup" && view === "wait") { if (!held(b)) pulse[b] = b === "left" || b === "right" ? 14 : 2; return; }
    if (win === "stages" || win === "fighters") {
      const k = win === "fighters" ? "in" : "on", n = poolSize(win);
      if (h || d) walk(h, d);
      else if (b === "a") { if (!STAGES[spot][k] || n > 1) STAGES[spot][k] = !STAGES[spot][k]; }
      else if (b === "x") { const all = n === STAGES.length; STAGES.forEach((q, i) => { q[k] = !all || i === spot; }); }   // every one, or only this one: there is always one left
      else if (b === "b" || b === "start") { if (win === "stages") { win = "events"; age = 9; } else { win = null; t = 30; } }
      return;
    }
    if (win) {
      const L = flat(col);
      if (d) row = (row + d + L.length) % L.length; else if (h) { col = (col + h + 3) % 3; row = Math.min(row, flat(col).length - 1); }
      else if (b === "x" && targets(MODES[L[row][0]][1][L[row][1]])) { win = "stages"; age = 0; }
      else if (b === "a") { const [m, i] = L[row]; if (fits(m, i) && (!ON[m][i] || lit() > 1)) ON[m][i] = !ON[m][i]; }
      else if (b === "b" || b === "start") { win = null; t = 30; }
      return;
    }
    if (s === "setup") {
      const r = ROWS[cur]; if (d) cur = (cur + d + ROWS.length) % ROWS.length; else if (h && r[1]) r[2] = (r[2] + h + r[1].length) % r[1].length;
      else if (b === "x" && cur === 4 && r[2] === 2) { win = "fighters"; age = 0; } else if (b === "a" && !r[1]) { win = "events"; age = 0; } else if (b === "start" && lit() && drawable()) { round = 0; played.clear(); total = [0, 0, 0, 0]; wins = [0, 0, 0, 0]; begin(); }
    } else if (s === "fighter") { if (same >= 0) return; if (h || d) walk(h, d); else if (b === "a" && could(STAGES[spot].c)) wish[0] = spot; else if (b === "b") delete wish[0];
    } else if (s === "costume") { if (h && !ready[0]) change(0, h); else if (b === "a" || b === "start") ready[0] = 1; else if (b === "b" && t < 900) ready[0] = 0;
    } else if (s === "vote") { if (d && votes[0] === undefined) cur = (cur + d + list.length) % list.length; else if (b === "a" && pick < 0 && votes[0] === undefined) { votes[0] = cur; cast.push(0); } else if (b === "b" && pick < 0) { delete votes[0]; cast = cast.filter(p => p); } }
    else if (s === "turn") { if ((b === "a" || b === "start") && t > 30) go("play"); }
    else if (s === "play") { if (b === "a" || b === "start") score(); }
    else if (s === "result") { if (b === "a" || b === "start") { if (t < 144) { t = 144; return; } if (++round < rounds()) next(); else go("champion"); } }
    else if (s === "champion" && t > 130 && (b === "a" || b === "start")) { cur = 0; WHO.forEach(p => { [p.c, p.k] = p.own; }); go("setup"); }
  },
  draw() {
    KIT.background(); if (s === "play") return play();
    if (s !== "turn" && s !== "champion") KIT.screen(header());
    if (KIT.t < 12) return;
    if (!win) ({setup: view === "wait" ? waiting : setup, vote: choose, draw: waiting, fighter, costume, turn, result, champion})[s]();
    if (win) (win === "events" ? events : pools)();
    KIT.hints(win && win !== "events" ? [["A", "On / Off"], ["X", poolSize(win) === STAGES.length ? "Only this one" : "All on"], ["B", "Done"]] : win ? [["A", "On / Off"], ...(targets(MODES[flat(col)[row][0]][1][flat(col)[row][1]]) ? [["X", "Stages"]] : []), ["B", "Done"]] : s === "setup" && view === "wait" ? [] : s === "setup" ? [["START", "Begin"], ...(cur === 4 && ROWS[4][2] === 2 ? [["X", "Fighters"]] : []), ["B", "Back"]] : s === "vote" || s === "fighter" && same < 0 ? [["A", "Vote"], ["B", "Take back"]] : s === "fighter" ? [] : s === "costume" ? [ready[0] ? ["B", "Change"] : ["A", "Ready"]] : s === "turn" ? [["START", WHO[order[at]].n + " is ready"]] : s === "draw" ? [] : s === "champion" ? (t > 130 ? [["A", "Finish"]] : []) : [["A", "Next"]], s === "champion" ? t - 130 : t);
  },
};
})();
