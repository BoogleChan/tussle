// SPDX-License-Identifier: GPL-2.0-or-later
// King of the Hill (docs/king-of-the-hill-mockup-2026-12-26.md): a stretch of the stage's floor is the hill. Alone on it, or with
// team-mates, a player's clock runs down; the first at zero wins. The hill is lit in its king's colour, and the king's stock
// icon wears the results screen's crown. The display is vanilla's (IfAll.usd): one stock icon each, and the match timer's own digits
// beside it. Only the light is drawn by hand. The movement is a stand-in for the game's.
"use strict";
const MOCKUP = (() => {
const part = (s, i) => { const m = KIT.scenes[s].models; return Array.isArray(m) ? m[i || 0] : Object.values(m)[i || 0]; };
const HU = 2 * 64 * Math.tan(41.539 * Math.PI / 360), hx = x => (x - 320) * HU * 1.216667 / 640, hy = y => (240 - y) * HU / 480;   // the display's camera (IfAll): 640x480 to its units
const AT = [-21, -7, 7, 21], Y = -21;                      // ifAll_GetPlayerHUDPosition
const WHO = [{n: "Fox", c: 2, k: 0, h: 42, run: 3.3, g: .46, up: 8.6, wait: "Wait1", air: "JumpAerialF"}, {n: "Marth", c: 9, k: 0, h: 46, run: 2.8, g: .34, up: 7.9, wait: "Wait1", air: "JumpAerialF"},
  {n: "Puff", c: 15, k: 0, h: 34, run: 2.2, g: .24, up: 6.6, wait: "Wait", air: "JumpAerialF1"}, {n: "Falcon", c: 0, k: 0, h: 50, run: 3.5, g: .4, up: 8.6, wait: "Wait1", air: "JumpAerialF"}];
const PORT = [[.93, .24, .24], [.30, .35, 1], [1, .72, .1], [.1, .62, .25]], LIGHT = [[1, .25, .2], [.3, .45, 1], [1, .75, .1], [.2, .9, .35]];
const SETS = [["Four players", [0, 1, 2, 3], [0, 1, 2, 3]], ["Two players", [0, 1], [0, 1]], ["Three players", [0, 1, 2], [0, 1, 2]], ["Teams: red and blue", [0, 1, 2, 3], [0, 0, 1, 1]]];
// floors as the game gives them, on the pictures: [left, right, height], and how far the drawn surface reaches behind and in front.
// A long floor is cut into stretches no wider than a platform and a bit, else everyone would always be on the hill
const STAGES = [
  {n: "Battlefield", size: 2.98, floors: [[116, 523, 357, 1], [147, 259, 284], [380, 492, 284], [263, 376, 209]], hills: [[263, 376, 209, 4, 3, 5], [147, 259, 284, 2, 5, 3], [260, 380, 357, 9, 5, 0], [380, 492, 284, 2, 5, 3], [122, 240, 357, 4, 5, 0], [400, 518, 357, 4, 5, 0]]},
  {n: "Final Destination", size: 2.98, floors: [[63, 576, 305, 1]], hills: [[256, 384, 305, 14, 12, 4], [92, 220, 305, 10, 12, 0], [420, 548, 305, 10, 12, 0]]},
];
const GOAL = 30 * 60, FIRST = 120, STAY = 12 * 60, WARN = 180, BUFFER = 30, FLIGHT = 10, GROW = 20;
let set = 0, stage = 0, age, crew, left, hill, from, at, king, calm, worn, over, says = "", slow = 1, step = 0, sparks, was, shown, tint, lead;
const side = i => SETS[set][2][i], people = () => SETS[set][1], clocks = () => left;
function begin(low) {
  age = 0; king = -1; calm = 0; over = 0; sparks = []; hill = null; from = null; at = 0; was = null; lead = low;
  left = [0, 1, 2, 3].map(s => low ? [6, 9, 14, 11][s] * 60 : GOAL); worn = [0, 0, 0, 0]; tint = [1, 1, 1]; shown = 0;
  const [x0, x1, y] = STAGES[stage].floors[0], n = people().length;
  crew = people().map((i, k) => ({i, x: x0 + (x1 - x0) * (k + 1) / (n + 1), y, vx: 0, vy: 0, on: 0, dir: k < n / 2 ? 1 : -1, a: WHO[i].wait, f: 0, jumps: 2, busy: 0, hurt: 0, out: 0, dmg: 0, was: {}, seed: 7 + i * 31}));
  says = SETS[set][0] + ", " + STAGES[stage].n + ". The first hill comes after two seconds.";
}
function move() {   // to another stretch, never the same one twice
  const H = STAGES[stage].hills; let n; do n = Math.random() * H.length | 0; while (H[n] === hill);
  from = hill; hill = H[n]; at = age; king = -1; worn = worn.map(v => v > 0 ? -age : v); calm = 0; says = from ? "The hill moves." : "The first hill.";
}
const on = p => hill && !p.out && p.on !== null && p.y === hill[2] && p.x >= hill[0] && p.x <= hill[1];
function rule() {
  if (age === FIRST || hill && age - at === STAY) move(); if (!hill) return;
  const there = crew.filter(on), sides = new Set(there.map(p => side(p.i))), old = king;
  if (age - at >= GROW) {
    if (sides.size > 1) { king = -2; calm = BUFFER; } else if (calm > 0 && (king === -2 || king === -1)) { calm--; king = sides.size ? -2 : -1; } else king = sides.size ? [...sides][0] : -1;
  }
  for (const p of crew) { const w = king === side(p.i); if (w !== (worn[p.i] > 0)) worn[p.i] = w ? age : -age; }   // when each crown came on, or went (less than 0)
  if (king !== old) says = king === -2 ? "Contested: nobody's clock runs." : king === -1 ? "Nobody is on the hill." : (set === 3 ? ["Red", "Blue"][king] + " team" : "Player " + (king + 1)) + " is king.";
  if (king >= 0 && --left[king] <= 0) { left[king] = 0; over = age; says = (set === 3 ? ["Red", "Blue"][king] + " team" : "Player " + (king + 1)) + " wins."; }
}
// ---- the players: a stand-in for the game's movement
let down = {};
const KEY = {ArrowLeft: "left", ArrowRight: "right", ArrowUp: "up", ArrowDown: "down", Enter: "a"};
addEventListener("keydown", e => { if (KEY[e.key]) down[KEY[e.key]] = 1; }, true); addEventListener("keyup", e => { if (KEY[e.key]) down[KEY[e.key]] = 0; }, true); addEventListener("blur", () => { down = {}; });
function held(b) {
  if (down[b]) return true;
  for (const p of navigator.getGamepads ? navigator.getGamepads() : []) { if (!p) continue; const x = p.axes[0] || 0, y = p.axes[1] || 0, o = i => p.buttons[i] && p.buttons[i].pressed; if ({a: o(0), left: o(14) || x < -.4, right: o(15) || x > .4, up: o(12) || o(2) || o(3) || y < -.6, down: o(13) || y > .6}[b]) return true; }
  return false;
}
let hands = 0;   // player 1 plays on its own until someone touches the controls, and again after ten seconds without
function think(p) {
  if (p.i === 0) { const q = {l: held("left"), r: held("right"), j: held("up"), d: held("down"), a: held("a")}; if (q.l || q.r || q.j || q.d || q.a) hands = 600; else if (hands > 0) hands--; if (hands > 0) return q; }
  p.seed = (p.seed * 1103515245 + 12345) & 0x7fffffff; const luck = p.seed >> 8 & 255, beat = (age + p.i * 7) % 18 < 3, F = STAGES[stage].floors[0];
  if (!hill || age - at < 12 + p.i * 14) return {};
  const mid = (hill[0] + hill[1]) / 2 + [-22, 18, 0, 30][p.i], foe = crew.find(q => q !== p && !q.out && side(q.i) !== side(p.i) && Math.abs(q.x - p.x) < 38 && Math.abs(q.y - p.y) < 30);
  if (foe && luck < 14) { p.dir = foe.x > p.x ? 1 : -1; return {a: true}; }
  if (p.y > F[2] + 4 || p.x < F[0] + 4 || p.x > F[1] - 4) return {l: p.x > 320, r: p.x < 320, j: beat};   // back to the stage
  const n = crew.length, turn = (age / 260 | 0) % n, me = crew.indexOf(p), keen = me === turn || me === (turn + 1) % n && age % 260 > 170;   // they take turns going for it, or nobody would ever hold it
  if (!keen && !on(p)) { const x = F[0] + 40 + (F[1] - F[0] - 80) * ((me * 2 + (age / 200 | 0)) % (n + 1)) / n; return p.y < F[2] ? {d: beat} : {l: p.x - x > 9, r: x - p.x > 9}; }
  if (!keen && age % 260 > 60 && crew[turn] !== p && on(crew[turn])) return {l: p.x < 320, r: p.x >= 320};
  const dx = mid - p.x, dy = hill[2] - p.y;
  return {l: dx < -9, r: dx > 9, j: beat && dy < -10 && Math.abs(dx) < 110, d: dy > 20 && Math.abs(dx) < 70 && beat};
}
function walk(p) {
  const M = WHO[p.i], L = STAGES[stage].floors, anim = a => { if (p.a !== a) { p.a = a; p.f = 0; } };
  if (p.out) { if (--p.out === 0) Object.assign(p, {x: 320 + (p.i - 1.5) * 50, y: 90, vx: 0, vy: 0, on: null, jumps: 2, dmg: 0, hurt: 0}), anim("Fall"); return; }
  const q = think(p), press = b => q[b] && !p.was[b], way = q.r ? 1 : q.l ? -1 : 0; p.f++;
  if (p.busy > 0) p.busy--; if (p.hurt > 0) p.hurt--;
  const free = !p.busy && !p.hurt;
  if (press("a") && free) { p.a = p.on !== null ? "Attack11" : "AttackAirN"; p.f = 0; p.busy = p.on !== null ? 20 : 34; p.hit = 0; }
  if (p.on !== null) {
    if (free) { if (way) p.dir = way; p.vx += (way * M.run - p.vx) * .35; anim(way ? "Run" : p.a === "Landing" && p.f < 8 ? "Landing" : M.wait); } else p.vx *= .8;
    if (press("j") && free) { p.on = null; p.vy = -M.up; p.jumps = 1; anim("JumpF"); } else if (press("d") && free && !L[p.on][3]) { p.on = null; p.y += 2; p.jumps = 1; anim("Fall"); }
    else if (p.x < L[p.on][0] || p.x > L[p.on][1]) { p.on = null; p.jumps = 1; if (free) anim("Fall"); }
  } else {
    if (!p.hurt) { p.vx = Math.max(-M.run * .85, Math.min(M.run * .85, p.vx + way * .22)); if (press("j") && p.jumps > 0 && !p.busy) { p.jumps--; p.vy = -M.up * .94; anim(M.air); p.f = 0; } }
    p.vy = Math.min(p.vy + M.g, 7.5); const y = p.y; p.y += p.vy;
    if (free && (p.f > 34 || p.a === "AttackAirN" || p.a === "DamageFlyN")) anim("Fall");
    if (p.vy > 0) L.forEach(([x0, x1, top, solid], n) => { if (p.on === null && y <= top && p.y >= top && p.x >= x0 && p.x <= x1 && !(q.d && !solid)) { p.on = n; p.y = top; p.vy = 0; p.busy = 0; p.hurt = 0; p.jumps = 2; anim("Landing"); } });
  }
  p.x += p.vx; p.was = q;
  if (p.busy && p.f >= 4 && p.f < 18 && !p.hit) for (const o of crew) if (o !== p && !o.out && side(o.i) !== side(p.i) && Math.hypot(o.x - p.x - p.dir * 18, o.y - p.y) < 26) {
    p.hit = 1; o.dmg += 6 + (p.seed & 7); const k = 2.6 + o.dmg * .035; o.vx = p.dir * k; o.vy = -k * 1.1; o.on = null; o.hurt = 22 + k * 3 | 0; o.a = "DamageFlyN"; o.f = 0; o.dir = -p.dir; sparks.push([o.x, o.y - 24, age, p.seed % 12]);
  }
  if (p.y > 560 || p.x < -60 || p.x > 700) { p.out = 120; }
}
// ---- what is drawn
let glow = -1, lane = -1;
function lights() {   // one soft picture for the light: up from the edge, its ends fading out; and one for the surface
  const w = 128, h = 64, a = new Uint8Array(w * h * 4), b = new Uint8Array(w * h * 4), s = u => u * u * (3 - 2 * u);
  for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) { const e = s(Math.min(1, Math.min(x, w - 1 - x) / 12)), k = 4 * (y * w + x); for (const t of [a, b]) t[k] = t[k + 1] = t[k + 2] = 255; a[k + 3] = 255 * e * Math.pow(y / (h - 1), 2.2); b[k + 3] = 255 * e; }
  glow = HSD.addTex(w, h, a); lane = HSD.addTex(w, h, b);
}
function shine(H, u, back) {   // the hill lit: u from 0 to 1
  if (!H || u <= 0) return; const [x0, x1, y, behind, front, slant] = H, live = king !== -2 ? 1 : .55, Q = [KIT.x(x0), KIT.x(x1), KIT.x(x0 + slant), KIT.x(x1 - slant)], up = 46 * u * (king >= 0 ? 1 : king === -2 ? .35 : .7);
  const quad = (tex, x, X, top, x2, X2, low, al) => HSD.quads(tex, [x, KIT.y(top), 0, 0, 0, X, KIT.y(top), 0, 1, 0, X2, KIT.y(low), 0, 1, 1, x, KIT.y(top), 0, 0, 0, X2, KIT.y(low), 0, 1, 1, x2, KIT.y(low), 0, 0, 1], [...tint, al * live * u], {add: 1});
  if (back) { quad(lane, Q[2], Q[3], y - behind, Q[0], Q[1], y + front, .55); quad(glow, Q[2], Q[3], y - up, Q[2], Q[3], y, .75); }
  else { quad(glow, Q[0], Q[1], y + front - up * .55, Q[0], Q[1], y + front, .4); quad(lane, Q[0], Q[1], y + front - 1, Q[0], Q[1], y + front + 1.5, 1); }
}
const lit = () => { if (!hill) return 0; const t = age - at, go = STAY - t; let u = Math.min(1, t / GROW); if (go < WARN && !over) u *= (go >> 3) & 1 ? 1 : .45; return u; };
const J1 = () => part("stc")[1].t, ICON = i => [AT[i] - 4.7, Y + 5];
let CROWN;
function icon(i) {   // the player's stock icon, and on the king's the crown: down from three times its size in 10 frames, as Tournament marks a win (fn_801985D4); gone in 6
  const [x, y] = ICON(i), m = part("stc"), q = J1(), w = worn[i], z = .5; HSD.draw(m, {f: 0, t: [x - q[0], y - q[1], 0], im: {1: KIT.character("s", WHO[i].c, WHO[i].k)}, hide: new Set(m.map((_, j) => j).filter(j => j > 1))});
  if (!w) return; const t = age - Math.abs(w), u = w > 0 ? Math.min(1, t / 10) : 1, a = w > 0 ? u : 1 - t / 6, k = z * (3 - 2 * u); if (a <= 0) return;
  CROWN = CROWN || part("pnl", 0).map((j, n) => Object.assign({}, j, {d: n === 71 ? [j.d[0]] : []}));
  HSD.draw(CROWN, {f: 24, t: [x + k * 22.92, y + 1.9 + k * 6.78, 0], s: [k, k, 1], df: {"71,0": 24}, tint: [1.7, 1.7, 1.7, a]});
}
function clock(i) {   // the match timer's own digits, small, where the stocks were: seconds and hundredths still to hold the hill
  const v = left[side(i)], s = v / 60, c = [s / 10 | 0, s % 10 | 0, s % 1 * 10 | 0, s * 100 % 10 | 0], tm = part("tim"), im = {}, z = .62, mine = king === side(i);
  [9, 10, 7, 8].forEach((j, k) => { im[j] = tm[j].d[0].tex[0].tb[c[k] + ",0"] ?? tm[j].d[0].tex[0].im; });
  const J = MID(), k = mine || king < 0 || !hill ? 1 : .72;
  HSD.draw(tm, {f: 0, t: [AT[i] + .9 - z * J[0], Y + 5.1 - z * J[1], 0], s: [z, z, 1], im, hide: new Set([1, 2, 3, 4, 5, 6, ...(s < 10 ? [9] : [])]), tint: [k, k, k, 1]});
}
let mid; const MID = () => { if (!mid) { const X = HSD.pose(part("tim"), {f: 0}).X, q = [9, 10, 7, 8].map(j => [X[j][12], X[j][13]]); mid = [(Math.min(...q.map(v => v[0])) + Math.max(...q.map(v => v[0]))) / 2, q[0][1]]; } return mid; };
function percent(p) {
  const m = part("num"), d = Math.min(999, p.dmg | 0), im = {}, hide = new Set();
  [d / 100 % 10 | 0, d / 10 % 10 | 0, d % 10].forEach((v, k) => { im[k + 1] = m[k + 1].d[0].tex[0].tb[v + ",0"] ?? m[k + 1].d[0].tex[0].im; }); im[4] = m[4].d[0].tex[0].tb["0,0"]; if (d < 100) hide.add(1); if (d < 10) hide.add(2);
  const h = Math.min(1, d / 300); if (!p.out) HSD.draw(m, {f: 30, t: [AT[p.i], Y, 0], im, hide, tint: [1 - .69 * h, 1 - h, 1 - h, 1]});
}
let bg = [];
function draw() {
  HSD.scene(KIT.camera); HSD.setFog(false); if (glow < 0) lights();
  if (bg[stage] === undefined && PIX[stage]) bg[stage] = HSD.addTex(1280, 960, PIX[stage]); if (bg[stage] !== undefined) KIT.picture(bg[stage], 0, 0, 640, 480);
  const want = king >= 0 ? LIGHT[set === 3 ? king : king] : king === -2 ? [.6, .6, .65] : [1, 1, 1]; tint = tint.map((v, q) => v + (want[q] - v) * .25);
  const u = lit(), gone = from ? 1 - (age - at) / 10 : 0;
  shine(from, gone, 1); shine(hill, u, 1);
  KIT.stage(() => {
    for (const p of crew) if (!p.out) { const M = WHO[p.i], A = KIT.fighters[M.n].anims[p.a], loop = p.a === "Run" || p.a === "Fall" || p.a === M.wait; KIT.actor(M.n, p.a, loop ? p.f % A.end : Math.min(p.f, A.end), p.x, p.y, STAGES[stage].size, p.dir * Math.PI / 2); }
    for (const [x, y, t, seed] of sparks) KIT.effect("spark", x, y, STAGES[stage].size, age - t, {seed, scale: .6});
  });
  shine(from, gone, 0); shine(hill, u, 0);
  HSD.scene(KIT.scenes.hud); HSD.setFog(false); 
  for (const p of crew) { const i = p.i, mine = king === side(i); HSD.draw(part("mrk"), {f: WHO[i].c + .5, t: [AT[i], Y, 0], tint: [...PORT[set === 3 ? side(i) : i], mine ? 1 : .55]}); percent(p); icon(i); clock(i); }
  const low = king >= 0 ? left[king] : 9e9;   // the match's own last five seconds (iftime.c), while the king has five or fewer left
  if (low <= 300 && low > 0 && !over) HSD.draw(part("td" + (5 - Math.ceil(low / 60))), {f: (300 - low) % 60});
  if (over) HSD.draw(part("cnt", 5), {f: Math.min(45, age - over)});
  HSD.scene(KIT.camera); HSD.setFog(false);
}
const PIX = [];
return {
  ready() { KIT.camera = {cam: {proj: 1, eye: [0, 0, 106], at: [0, 0, 0], near: 1, far: 3500, p: [25, 4 / 3, 0, 0], vp: [0, 640, 0, 480]}, lights: [], fog: null};   // 640x480 exactly over the pictures
    BG.forEach((src, n) => { const p = new Image(); p.onload = () => { const c = document.createElement("canvas"); c.width = 1280; c.height = 960; const x = c.getContext("2d"); x.drawImage(p, 0, 0); PIX[n] = new Uint8Array(x.getImageData(0, 0, 1280, 960).data.buffer); KIT.redraw(); }; p.src = src; }); begin(0); say(); },
  tick() {
    if (++step % slow) return; age++;
    if (!over) { crew.forEach(walk); rule(); } sparks = sparks.filter(q => age - q[2] < 40); say();
  },
  press(b) {
    if (b === "b" && hill && !over) move(); else if (b === "y") { set = (set + 1) % 4; begin(0); } else if (b === "l") { stage = 1 - stage; begin(0); } else if (b === "r") begin(1);
    else if (b === "z") { slow = slow === 1 ? 6 : 1; says = slow === 1 ? "Full speed." : "Slow motion."; } else if (b === "start") begin(0);
    say();
  },
  draw, test: {put(i, x, y, n) { hands = 1e9; Object.assign(crew.find(p => p.i === i), {x, y, on: n, vx: 0, vy: 0}); }, state: () => ({age, king, left, hill, worn, crew: crew.map(p => [p.i, p.x | 0, p.y | 0, p.on, p.a, p.out])}), part},
};
function say() { const e = document.getElementById("says"); if (e && e.textContent !== says) e.textContent = says; }
})();
