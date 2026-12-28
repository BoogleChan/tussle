// The lobby room's select (examples/lobby-ports, which this is a copy of) in Ironman: the grid gives way to the players' lines
// (lineup.js) and nobody carries a coin: each is on its player's fighter. The mode's settings are in the Game Mode window (modes.js), from the title top left.
// docs/ironman-mode-2026-12-24.md
"use strict";
const MOCKUP = (() => {
const C = KIT.colour, clamp = v => Math.max(0, Math.min(1, v)), ease = u => 1 - (1 - clamp(u)) ** 2, span = (t, a, b) => clamp((t - a) / (b - a)), mix = (a, b, u) => a + (b - a) * u;
const smooth = u => { u = clamp(u); return u * u * (3 - 2 * u); };
const SOFT = [.78, .78, .82, 1], RED = [1, .45, .38, 1];
const ROWS = [["Dr. Mario", 21, "Mario", 8, "Luigi", 7, "Bowser", 5, "Peach", 12, "Yoshi", 17, "DK", 1, "C. Falcon", 0, "Ganondorf", 24],
  ["Falco", 19, "Fox", 2, "Ness", 11, "Ice Climbers", 14, "Kirby", 4, "Samus", 16, "Zelda", 18, "Link", 6, "Young Link", 20],
  ["", -1, "Pichu", 23, "Pikachu", 13, "Jigglypuff", 15, "Mewtwo", 10, "Mr. Game & Watch", 3, "Marth", 9, "Roy", 22, "", -1]]
  .map(r => { const o = []; for (let i = 0; i < r.length; i += 2) o.push({name: r[i], pic: r[i + 1]}); return o; });
// the win on the doors: the game's own for a set (tools/melee_mockup/win_show.js, its numbers in mu_win_show.h)
const show_ = WIN(i => [cx(i) - 63.3, 259.5, cx(i) + 64, 449.5]), boxOf = i => show_.on(i) ? null : LINEUP.box(i);   // OUT waits until it is over
const COLX = [65, 128, 192, 257, 320, 385, 449, 513, 576], ROWY = [102, 161, 221];
const PAL = [2, 0, 8, 1], MID = 354, cx = i => 109 + 140.4 * i;   // MID: the sign's middle, and the door's
const PORTC = [[1, .3, .3], [.36, .5, 1], [1, .8, .16], [.26, .88, .34]], GREY = [.74, .74, .78];

// ---- the timing, in frames (60 a second)
const IN = {turn: 10, stand: 14, unfold: [7, 14], doors: 14, ring: [10, 22], word: [34, 42], end: 46};       // coming in: the door's own 30 frames start at "doors"
const OUT = {turn: [4, 14], fold: [28, 35], ring: [26, 33], lie: [32, 48], end: 56};                         // going out: the door shuts in the first 30
const FLAT = -1.047198, BIG = 1.42, TURN = 10, HOLD = {PRESS: 150, OTHER: 90};

// kind: 0 a player, 1 CPU, 2 asked, 3 free, 4 sitting out. go: "in", "out" or null, t its frames. door: 0-30 opens, 40-70 shuts
const port = (i, kind) => ({i, kind, who: null, pic: -1, level: 9, tag: "", go: null, t: 0, door: kind === 3 ? 0 : 30, word: kind === 3 ? net.on ? "INVITE" : "ADD" : "", next: "", from: "", turn: 0, spin: 0, rate: 1, wait: 0, note: 0, noteText: "", red: 0, glow: 0, cpu: false, was: 0, panel: 0});
const net = {on: true};
let clock = 0, ports, charge = 0, tapT = 0;
const LOBBY = [{name: "Riley", pic: 9}, {name: "Sam", pic: 2}, {name: "Quinn", pic: 12}, {name: "Casey", pic: 16}].map((q, i) => Object.assign(q, {where: i === 2 ? "In a match" : "In the lobby"}));
const hands = [0, 1, 2, 3].map(i => ({i, on: false, c: 1 + i, r: 1, x: 0, y: 0, hold: -1, slide: false}));
const win = {on: false, p: 1, sel: 0, u: 0, list: []};
let sound = () => {};
const GRID = h => LINEUP.picking() && h.r >= 0 && h.r < 3;   // on the fighters, while lines are picked; above them the title
const target = h => GRID(h) ? [COLX[h.c] + 14, ROWY[h.r] + 14] : h.r < 3 ? [88, 62] : h.r === 5 ? [cx(h.c) + 30, 380] : tl.on && tl.p === h.i ? [cx(h.i) + 46, rowY(tl.sel) + 6] : h.r === 4 && ports[h.c].kind !== 1 ? [cx(h.c) + 14, 410] : h.r === 4 ? [cx(h.c) - 42 + 11.4 * (ports[h.c].level - 1), 381] : h.r === 3 && h.hold === h.i && h.c === h.i ? [cx(h.c) + 16, 404] : h.r === 3 ? [cx(h.c) + (vacant(ports[h.c]) ? 12 : -36), vacant(ports[h.c]) ? 443 : 266] : [COLX[h.c], ROWY[h.r]];
const place = h => { const t = target(h); h.x = t[0]; h.y = t[1]; };
const vacant = p => p.kind === 2 || p.kind === 3, open = p => p.kind < 2;
function reset() {
  ports = [0, 1, 2, 3].map(i => port(i, i ? 3 : 0)); clock = 0; win.on = false; win.u = 0; later = []; charge = tapT = 0; show_.stop(); LINEUP.clear(); LINEUP.bind(ports, k => sound(k), (a, b) => tell(-1, a, b), (i, l) => i < 0 ? show_.stop() : show_.start([i], l), i => seat.includes(i) && ports[i].kind === 0); MODES.reset(); wasPick = false;
  hands.forEach((h, i) => { Object.assign(h, {on: i === 0, c: 0, r: 3, hold: -1, slide: false}); place(h); });
  seat.fill(-1, 1); picks.fill(null); line.length = notes.length = 0; PROFILES.reset(); tw.on = tl.on = false; tw.u = tl.u = 0; warn.on = false; ports[0].tag = "You"; pick(0, 2);
}

// ---- the select's models
const kept = new Map(), range = (a, b) => Array.from({length: b - a + 1}, (_, i) => a + i), at = (x, y, z) => [(x - 320) / 9.117, (240 - y) / 8.327, z];
function hand(i) {   // joint 3's picture is the port's number and colour: 5 x port
  if (!kept.has(i)) kept.set(i, KIT.scenes.css.models.hand.map((j, n) => n !== 3 ? j : Object.assign({}, j, {d: j.d.map(d => Object.assign({}, d, {tex: d.tex.map(t => t.an ? Object.assign({}, t, {an: Object.assign({}, t.an, {tr: t.an.tr.map(q => Object.assign({}, q, {k: [[0, 1, HSD.ev(q.k, i * 5), 0]]}))})}) : t)}))})));
  return kept.get(i);
}
const partsOf = i => [0x29 + i, 0x2e + i, 0x33 + i, 0x3d + 6 * i, 0x70 + 5 * i, [0x85, 0x8d, 0x95, 0x9d][i], [0xa5, 0xa7, 0xa9, 0xab][i]];
let alone = null;   // for a door drawn alone: the joints that aren't it
function others(i) {
  if (!alone) alone = [0, 1, 2, 3].map(n => { const m = KIT.scenes.css.models.menu, own = new Set([...partsOf(n), 0x55]), keep = new Set();
    m.forEach((_, j) => { for (let k = j; k >= 0; k = m[k].p) if (own.has(k)) { for (let q = j; q >= 0; q = m[q].p) keep.add(q); break; } });
    return m.map((_, j) => j).filter(j => !keep.has(j)); });
  return alone[i];
}
// how much of port i's door there is: 0 none, 1 all of it, between while it folds
function unfolded(p) {
  if (p.go === "in") return p.t >= IN.unfold[1] ? 1 : p.t < IN.unfold[0] ? 0 : Math.max(.03, ease(span(p.t, ...IN.unfold)));
  if (p.go === "out") return p.t <= OUT.fold[0] ? 1 : p.t >= OUT.fold[1] ? 0 : Math.max(.03, 1 - ease(span(p.t, ...OUT.fold)));
  return vacant(p) ? 0 : 1;
}
let menuNow = null;   // the select's model with the players' colours on their doors
function menu() {
  if (!ports.some(p => p.col)) return KIT.scenes.css.models.menu;
  const key = ports.map(p => p.col ? p.col.map(Math.round).join() : "").join("|"); if (menuNow && menuNow.key === key) return menuNow.m;
  const m = KIT.scenes.css.models.menu.map((j, n) => {
    const p = ports[n - 0x29]; if (!p || !p.col) return j;
    const d = j.d.slice(), t = d[0].tex[0]; d[0] = Object.assign({}, d[0], {tex: [Object.assign({}, t, {an: null, tev: Object.assign({}, t.tev, {k: [...p.col, 0], t0: [...p.col.map(v => Math.max(0, v - 77)), 0]})})]});
    return Object.assign({}, j, {d});
  });
  menuNow = {key, m}; return m;
}
function doorLook(i, o) {
  const p = ports[i], player = p.kind === 0 || p.kind === 4 || vacant(p) && p.was === 0, s = 0x3d + 6 * i, tab = [0xa5, 0xa7, 0xa9, 0xab][i];
  const col = player ? PAL[i] : 7;
  o.jf[[0x85, 0x8d, 0x95, 0x9d][i]] = p.door; o.jf[tab + 1] = player ? 1 : 0;
  o.jf[0x29 + i] = col; o.df[(0x2e + i) + ",0"] = o.df[(0x2e + i) + ",1"] = col;
  // a player's own colour, as the game sets it (mu_door_color): the CPU's frame, then the panel's two colours from theirs
  if (player && p.col) { o.jf[0x29 + i] = o.df[(0x2e + i) + ",0"] = o.df[(0x2e + i) + ",1"] = 7; }
  if (LINEUP.picking()) { const h = hands[i], r = LINEUP.rows[i]; p.pic = r && LINEUP.local(i) && h.on && GRID(h) && !r.set && !LINEUP.full(i) ? ROWS[h.r][h.c].pic : r && r.line.length && LINEUP.local(i) ? r.line[r.line.length - 1] : -1; p.who = p.pic >= 0 ? LINEUP.NAME[p.pic] : null; p.cos = 0; }
  if (p.pic >= 0) { o.jf[0x2e + i] = p.pic; o.jf[0x33 + i] = p.pic + 30 * (p.cos || 0); } else { o.hide.add(0x33 + i); o.hide.add(0x2e + i); }
  if (p.kind === 1 && p.door === 30 && p.panel > 0) {
    o.jf[s] = 40 + p.panel; o.hide.add(s + 3); o.jt[s + 4] = [1.25 * (p.level - 1), null, null];
    KIT.scenes.css.models.menu[s + 4].d.forEach((d, k) => o.df[(s + 4) + "," + k] = 40 + p.panel); o.jf[s + 4] = p.level;
  } else o.hide.add(s);
  o.hide.add(0x71 + 5 * i); o.hide.add(0x72 + 5 * i);   // the list's arrows: only with more than 7 rows
  if (tl.u > 0 && tl.p === i) o.jf[0x70 + 5 * i] = tl.on ? tl.u : 30 - tl.u;   // 0-10 opens, 20-30 shuts
  o.jt[[134, 142, 150, 158][i]] = [null, null, .3];
}
const blank = () => ({f: 0, jf: {2: 20}, df: {}, jt: {}, hide: new Set([0x02, 0x0f, 0x24, 0x38, 0x39, 0x3a, 0x3b, 0x56]), hd: new Set()});
function select() {
  const pickNow = LINEUP.picking();
  const css = KIT.scenes.css; HSD.scene(css); HSD.setFog(false);
  HSD.draw(css.models.back, {f: KIT.t % 201});
  const m = menu(), o = blank(); if (pickNow) [2, 15].forEach(j => o.hide.delete(j));
  if (pickNow) LINEUP.rows.forEach((r, i) => { if (r && LINEUP.local(i) && r.flash < 13 && r.last !== undefined) o.jf[LINEUP.JOINT[r.last]] = 10 + r.flash; });
  ports.forEach((p, i) => { if (unfolded(p) < 1) { partsOf(i).forEach(j => o.hide.add(j)); o.hd.add("85," + i); } else doorLook(i, o); });
  HSD.draw(m, o);
  ports.forEach((p, i) => {   // a door on its way in or out, folding on its middle line, where the ring's middle is
    const u = unfolded(p); if (u <= 0 || u >= 1) return;
    const q = blank(); doorLook(i, q); others(i).forEach(j => q.hide.add(j)); q.hide.add(0x70 + 5 * i); [0, 1, 2, 3].forEach(n => { if (n !== i) q.hd.add("85," + n); });
    q.s = [1, u, 1]; q.t = [null, (240 - MID) / 8.327 * (1 - u), null]; HSD.draw(m, q);
  });
  MODES.title(); if (pickNow) marks();
  LINEUP.draw((p, i, x, y, s) => { const k = p.kind === 1 ? 4 : p.i, o = puck[i]; o.to = [x, y - 6 * s]; if (!o.at) o.at = o.to; o.seen = KIT.t; HSD.scene(css); HSD.setFog(false); HSD.draw(css.models.token, {f: k * 4, df: {"3,0": k * 40, "3,1": k * 40}, t: at(...o.at, 1), s: [s, s, 1]}); });
  HSD.scene(KIT.camera);
  ports.forEach((p, i) => {   // sitting out, as the room's select has it: the door dimmed, the box over it
    if (p.kind !== 4 && !boxOf(i)) return; const X = cx(i);
    KIT.rect(X - 63, 264, X + 63, 446, [0, 0, 0, .45]);
  });
  meter(); boxes(); forfeits(); strips(); lefts(); tagList(); signs(); show_.draw(); boxesOf();
  HSD.scene(css);
  hands.slice().reverse().forEach(h => {
    if (!h.on) return;
    if (h.hold >= 0) coin(ports[h.hold], h.x - 14, h.y - 14, 1.5);
    HSD.draw(hand(h.i), {f: h.hold >= 0 || h.slide ? 1 : h.r > 2 ? 0 : 2, t: at(h.x - 35, h.y - 5, 2 + h.i * .01)});
  });
  HSD.scene(KIT.camera); HSD.setFog(false);
}
const spot = pic => { for (let r = 0; r < 3; r++) for (let c = 0; c < 9; c++) if (ROWS[r][c].pic === pic) return [c, r]; };
function coin(p, x, y, z) { const i = p.kind === 1 ? 4 : p.i; HSD.draw(KIT.scenes.css.models.token, {f: i * 4, df: {"3,0": i * 40, "3,1": i * 40}, t: at(x, y, z || 1)}); }
// the HMN tab's meter while A is held on it: the tab again, brighter, up to where the meter is
function meter() {
  if (charge <= 0) return; const W = gl.canvas.width / 640, x0 = cx(0) - 72, w = 72;
  gl.enable(gl.SCISSOR_TEST); gl.scissor(x0 * W, gl.canvas.height - 281 * W, w * charge * W, 26 * W);
  HSD.scene(KIT.scenes.css); const q = blank(); doorLook(0, q); others(0).forEach(j => q.hide.add(j)); partsOf(0).slice(0, 6).forEach(j => q.hide.add(j)); q.hd = new Set(["85,0", "85,1", "85,2", "85,3"]); q.tint = [1.9, 1.9, 1.9, 1];
  HSD.draw(KIT.scenes.css.models.menu, q); gl.disable(gl.SCISSOR_TEST); HSD.scene(KIT.camera);
}
function boxes() {
  ports.forEach((p, i) => {
    const X = cx(i);
    const q = p.kind === 4 ? ["SITTING", "OUT"] : boxOf(i); if (q) {
      KIT.rect(X - 47, 319, X + 49, 388, [.62, .62, .64, 1]); KIT.rect(X - 45.4, 320.6, X + 47.4, 386.4, [.11, .08, .09, 1]);
      KIT.text(q[0], X - 44, q[1] ? 341 : 352, {w: 90, align: 1, size: [.46, .5]}); if (q[1]) KIT.text(q[1], X - 44, 363, {w: 90, align: 1, size: [.46, .5], col: C.gold});
    }
    const name = p.go === "out" ? p.gone : p.nt || p.tag || p.who, a = p.go === "out" ? 1 - span(p.t, 7, 13) : span(p.door, 14, 20);   // under the shutters, as they pass
    if ((!vacant(p) || p.go === "out") && name && a > 0) KIT.text(name, X - 47, 403, {w: 94, align: 1, size: [.6, .62], col: tl.u > 0 && tl.p === i ? [.5, .5, .5, a] : [1, 1, 1, a]});
  });
  const x = cx(0) + 38, y = 424, v = (a, b) => [KIT.x(x + a), KIT.y(y + b), 0, 0, 0], tri = (...q) => q.flatMap(r => v(...r));   // the owner's crown
  HSD.quads(-1, [...tri([-8, 5], [-8, -4], [-2, 5]), ...tri([-5, 5], [0, -6], [5, 5]), ...tri([2, 5], [8, -4], [8, 5])], [1, .78, .12, 1]);
}

// ---- picking a line. On the grid each fighter in this PC's players' lines has its place in it, in their colour; one that is in
// all of them is dark. On the door the line fills up with the game's stock icons, five in a row; an opponent's hidden ones are "?"
const corner = [[-1, -1], [1, -1], [-1, 1], [1, 1]];
function marks() {
  HSD.scene(KIT.camera); HSD.setFog(false); const us = [0, 1, 2, 3].filter(i => LINEUP.rows[i] && LINEUP.local(i));
  ROWS.forEach((row, r) => row.forEach((q, c) => {
    if (q.pic < 0) return; const at_ = us.map(i => LINEUP.rows[i].line.indexOf(q.pic)), x = COLX[c], y = ROWY[r];
    if (us.length && at_.every(k => k >= 0)) KIT.rect(x - 30, y - 28, x + 30, y + 28, [0, 0, 0, .62], {z: .1});
    us.forEach((i, n) => { if (at_[n] < 0) return; const X = x + corner[i][0] * 19, Y = y + corner[i][1] * 18; KIT.rect(X - 10, Y - 8, X + 10, Y + 8, [.03, .03, .05, .9], {z: .15}); KIT.text(at_[n] + 1, X - 10, Y, {w: 20, align: 1, size: [.46, .5], col: inkOf(i), z: .2}); });
  }));
}
const inkOf = i => ports[i].col ? [...ports[i].col.map(v => v / 255), 1] : [...PORTC[i], 1];
function strips() {
  if (!LINEUP.picking()) return; const n = LINEUP.cfg.n, H = 19, W = 23;
  ports.forEach((p, i) => {
    const r = LINEUP.rows[i]; if (!r || p.kind > 1 || p.go || p.door < 30) return; const X = cx(i);
    if (p.kind === 1) { KIT.rect(X - 47, 330, X + 48, 350, [.04, .04, .06, .8]); KIT.text("Random line", X - 45, 340, {w: 92, align: 1, size: [.46, .5], col: SOFT}); return; }
    const deep = Math.ceil(n / 5), top = 374 - deep * H, see = LINEUP.local(i);   // (in the game a teammate sees it too)
    KIT.rect(X - 60, top - 3, X + 60, 392, [.03, .03, .05, .78]);
    for (let k = 0; k < n; k++) {
      const wide = Math.min(5, n - 5 * (k / 5 | 0)), x = X - wide * W / 2 + k % 5 * W + W / 2, y = top + (k / 5 | 0) * H + H / 2, c = r.line[k];
      KIT.rect(x - 10.5, y - 8.6, x + 10.5, y + 8.6, [1, 1, 1, k === r.line.length && !r.set ? .3 : .1]);
      if (c === undefined) continue;
      if (see) { const t = KIT.character("s", c, 0); if (t >= 0) KIT.picture(t, x - 9, y - 9, x + 9, y + 9, {z: .2}); } else KIT.text("?", x - 10, y, {w: 20, align: 1, size: [.5, .54], col: SOFT});
    }
    const all = r.line.length >= n; KIT.text(r.set ? "Ready" : all ? LINEUP.local(i) ? "START - Ready" : "Choosing" : r.line.length + " of " + n, X - 56, 383, {w: 112, align: 1, size: [.46, .5], col: r.set ? C.green : all ? C.gold : C.white});
  });
}
// what the last match left a player: their fighter's stock icons, as in a match, and the percent. Only when it isn't a fresh start
function lefts() {
  ports.forEach((p, i) => {
    const v = LINEUP.left(i); if (!v || p.go || p.door < 30 || p.pic < 0) return; const X = cx(i), y = p.kind === 1 ? 352 : 351, t = KIT.character("s", p.pic, p.cos || 0);
    KIT.rect(X - 56, y - 10, X + 57, y + 10, [.04, .04, .06, .82]);
    if (v.stocks) { const few = v.stocks <= 4, x = v.percent < 0 ? X - (few ? v.stocks * 8 : 20) : X - 52; for (let k = 0; k < (few ? v.stocks : 1); k++) if (t >= 0) KIT.picture(t, x + k * 16, y - 8, x + k * 16 + 16, y + 8, {z: .2}); if (!few) KIT.text("x " + v.stocks, x + 20, y, {size: [.46, .5]}); }
    if (v.percent >= 0) KIT.text(v.percent + "%", v.stocks ? X + 12 : X - 50, y, {w: v.stocks ? 42 : 102, align: v.stocks ? 2 : 1, size: [.52, .56], col: [1, 1 - Math.min(.75, v.percent / 200), 1 - Math.min(.85, v.percent / 130), 1]});
  });
}

// ---- giving up the run: a button over the name tag of each player of this PC (nobody sees the others'), and the game's own
// warning before it is done: Erase Data's (MnMaAll MenMainWarCmn, mndatadel.c), its panel and mark opening in 9 frames, the words
// after them, NO chosen first, YES on the left as in the US game. The progress bar and the arrow are hidden, as there
const mine = i => seat.includes(i) && ports[i].kind === 0 && !ports[i].go && LINEUP.canForfeit(i) && !(tl.u > 0 && tl.p === i);
function forfeits() {
  ports.forEach((p, i) => {
    if (!mine(i)) return; const X = cx(i), on = hands[i].on && hands[i].r === 5;
    KIT.rect(X - 41, 363, X + 44, 381, [.04, .04, .06, .8]); KIT.plate(X - 47, 372, 96, on, {scale: .66}); KIT.text("Forfeit", X - 34, 372, {w: 62, align: 1, size: [.46, .5], col: on ? C.white : SOFT});
  });
}
const warn = {on: false, p: 0, yes: 0, t: 0};
function warnOpen(i) { if (win.on || tw.on || tl.on || MODES.on() || picks.some(Boolean)) return sound("error"); Object.assign(warn, {on: true, p: i, yes: 0, t: 0}); sound("warn"); }
function warnPress(b) {
  if (warn.t < 10) return;
  if (b === "left" || b === "right") { warn.yes ^= 1; sound("move"); }
  else if (b === "b" || (b === "a" || b === "start") && !warn.yes) { warn.on = false; sound("back"); }
  else if (b === "a" || b === "start") { warn.on = false; if (LINEUP.forfeit(warn.p)) sound("gone"); }
}
function warning() {
  if (!warn.on) return; const s = KIT.scenes.war, m = s.models.MenMainWarCmn_Top, X = m[7].t[0], Y = m[6].t[0], l = LINEUP.live().filter(i => i !== warn.p);
  HSD.scene(s); HSD.setFog(false); HSD.draw(m, {f: Math.min(9, warn.t), jf: {6: warn.yes, 7: 1 - warn.yes}, jt: {6: [X, null, null], 7: [Y, null, null]}, hide: new Set([10, 11, 12, 13])});
  HSD.scene(KIT.camera); HSD.setFog(false); if (warn.t < 9) return;
  KIT.text("Forfeit this run?", 186, 184, {w: 300, align: 1, size: [.78, .82]});
  KIT.text(l.length === 1 ? LINEUP.nameOf(l[0]) + " will win the run." : "You'll be out until the next one.", 186, 208, {w: 300, align: 1, size: [.56, .6]});
}

// ---- the sign: Tournament mode's PRESS START in the port's colour (a CPU's in grey), its words turning over
const made = new Map();
function sign(c, word, deep = .28) {   // deep: how much of the colour the ring has
  const key = c + word + deep; if (made.has(key)) return made.get(key);
  const m = KIT.scenes.tour4.models[8].map((j, n) => n < 3 ? j : Object.assign({}, j, n === 3 ? {an: null} : {}, {d: j.d.map(d => {
    const im = n === 3 ? word === "PRESS" ? null : "ring " + word : word === "PRESS" ? null : word, tex = im ? d.tex.map(t => Object.assign({}, t, {im: KIT.pictures[im]})) : d.tex;
    if (n === 3) return Object.assign({}, d, {tex, dif: [...c.map(v => 255 * (1 - deep + deep * v)), 255]});
    const pulse = d.an.tr.find(q => q.t === 5).k;
    return Object.assign({}, d, {tex, an: Object.assign({}, d.an, {tr: [4, 5, 6].map((t, k) => ({t, k: pulse.map(q => [q[0], q[1], c[k] + (1 - c[k]) * (q[2] - .3) / .7, 0])}))})});
  })}));
  made.set(key, m); return m;
}
const over = i => hands[0].on && !win.on && hands[0].r === 3 && hands[0].c === i;
const offer = () => net.on ? "BOTH" : "ADD", idle = () => net.on ? "INVITE" : "ADD";
const isGrey = w => w === "ADD" || w === "CPU";
// PRESS START only while this PC has a controller nobody plays with. Which socket it is in doesn't matter: a room puts every
// player's controller on the port they hold, so the leader's may be in socket 2 and play port 4.
// seat: the port each of this PC's controllers plays (0 the leader's), -1 none. more: how many are plugged in besides the leader's
const line = [], seat = [0, -1, -1, -1], plug = {more: 0}, pads = () => [...(navigator.getGamepads ? navigator.getGamepads() : [])].filter(Boolean).length;
const others_ = () => Math.max(plug.more, pads() - 1), spare = n => n > 0 && n <= others_() && seat[n] < 0 && !line.includes(n);
const canStart = () => [1, 2, 3].some(spare);
const resting = (i, c) => chosen(i) ? "PRESS" : over(i) ? offer() : canStart() && c < HOLD.PRESS ? "PRESS" : idle();
// what the ring says round the word: the same, and INVITE round the asked player's icon
const ringWord = (p, w) => w === "ICON" ? "INVITE" : w || (p.go === "in" ? p.cpu ? "CPU" : "JOINED" : p.cpu ? "ADD" : "INVITE");
function wants(p, i, c) {   // the word port i's sign should have now
  if (p.go === "in") return p.t >= IN.word[0] ? "" : p.cpu ? "CPU" : "JOINED";
  if (p.go === "out") return p.t < OUT.turn[0] ? "" : p.t < OUT.lie[1] ? p.cpu ? "" : "LEFT" : resting(i, c);
  if (p.kind === 2) return "ICON";
  if (p.kind !== 3) return "";
  return resting(i, c);
}
function turns() {   // the free ports change together
  const c = clock++ % (HOLD.PRESS + HOLD.OTHER);
  ports.forEach((p, i) => {
    const want = wants(p, i, c);
    if (p.turn) { if (++p.turn === TURN / 2 + 1) { p.from = p.word; p.word = p.next; } if (p.turn > TURN) p.turn = 0; }
    else if (want !== p.word) { p.next = want; p.turn = 1; if (p.word === "") p.turn = TURN / 2, p.from = ""; }   // nothing to turn away
  });
}
// the ring: how far it stands (0 flat, 1 facing), its size, how much of it there is
function ringOf(p) {
  if (p.go === "in") { const u = smooth(p.t / IN.stand); return {stand: u, size: mix(1, BIG, u), a: 1 - span(p.t, ...IN.ring)}; }
  if (p.go === "out") { const u = 1 - smooth(span(p.t, ...OUT.lie)); return {stand: u, size: mix(1, BIG, u), a: span(p.t, ...OUT.ring)}; }
  return {stand: 0, size: 1, a: vacant(p) ? 1 : 0};
}
function signs() {
  HSD.scene(KIT.camera); HSD.setFog(false);
  ports.forEach((p, i) => {
    const r = ringOf(p), lit = 1 + p.glow * .3, k = p.turn ? Math.max(.02, Math.abs(Math.cos(Math.PI * p.turn / TURN))) : 1;
    const o = {f: KIT.t % 600, t: [KIT.x(cx(i)), KIT.y(MID) + 11, .2]};
    if (r.a > 0) {
      const was = p.turn > TURN / 2 ? p.from : p.word, to = p.turn && p.turn <= TURN / 2 ? p.next : p.word, u = p.turn / TURN;
      const now = ringWord(p, to), old = p.turn ? ringWord(p, was) : now, q = p.red / 40, quiet = p.kind === 2 ? .8 : 1;
      const tint = a => [lit * quiet * mix(1, 1.25, q), lit * quiet * mix(1, .35, q), lit * quiet * mix(1, .3, q), a * r.a];
      const pose = {jr: {2: [FLAT * (1 - r.stand), null, null], 3: [null, null, p.spin]}, js: {2: [r.size, r.size, r.size]}, hide: new Set([1, 4])}, c = p.go && p.cpu ? GREY : PORTC[i], deep = p.go ? .28 + .06 * Math.round(10 * r.stand) : .28;
      if (old !== now) HSD.draw(sign(c, old, deep), Object.assign({}, o, pose, {tint: tint(1 - u)}));   // one ring's words fade to the next's
      HSD.draw(sign(c, now, deep), Object.assign({}, o, pose, {tint: tint(old !== now ? u : 1)}));
    }
    if (p.word === "ICON") { const t = KIT.character("s", p.pics, 0), X = cx(i); if (t >= 0) KIT.picture(t, X - 18, MID - 18 * k, X + 18, MID + 18 * k, {z: .25}); }
    else if (p.word) { const grey = isGrey(p.word), big = p.go && p.word !== "PRESS" ? 1.18 : 1; HSD.draw(sign(grey ? GREY : PORTC[i], p.word), Object.assign({}, o, {tint: [lit, lit, lit, 1], hide: new Set([1, 3]), js: {4: [big, k * big, null]}})); }
    const X = cx(i) - 55, mid = (s, y, size, col) => KIT.text(s, X, y, {w: 110, align: 1, size, col});
    if (p.kind === 2) {
      const a = clamp((p.wait - 5) / 8);
      mid(p.ask.name, 396, [.62, .66], [1, 1, 1, a]); mid("Invited" + ".".repeat(1 + (KIT.t / 20 | 0) % 3), 416, [.46, .5], [C.gold[0], C.gold[1], C.gold[2], a]);
      if (over(i)) mid("A - Cancel", 436, [.42, .46], C.gold);
    } else if (p.kind === 3 && p.note > 0 && !chosen(i)) mid(p.noteText, 398, [.46, .5], [RED[0], RED[1], RED[2], clamp(p.note / 15)]);
  });
}

// ---- who to invite: Tournament's window, as Training CE's select has it
const options = () => [...(net.on ? LOBBY.filter(q => !ports.some(p => p.ask === q)) : []), {cpu: true, name: "CPU", where: ""}];
function box() { const h = 34 + win.list.length * 25, w = 226, x = Math.max(34, Math.min(606 - w, cx(win.p) - w / 2)); return [x, 352 - h / 2, x + w, 352 + h / 2]; }
// a window over a port: everything but that port goes dark
function portWindow(p, u, b, title, right) {
  const l = cx(p) - 73, r = cx(p) + 69, dim = [0, 0, 0, .6 * clamp(u / 9)];
  [[0, 0, 640, 256], [0, 256, l, 452], [r, 256, 640, 452], [0, 452, 640, 480]].forEach(q => KIT.rect(...q, dim));
  HSD.scene(KIT.camera);
  const h = (b[3] - b[1]) / 2 * Math.min(1, u / 9), m = (b[1] + b[3]) / 2; if (h > 4) KIT.rect(b[0] + 3, m - h + 3, b[2] - 3, m + h - 3, [.04, .04, .05, 1]);
  return KIT.window(...b, title, u, right);
}
// ---- A on a player's own name tag: Tag or Profile, in the CPU TYPE window's size and rows (examples/cpu-picker)
const tw = {on: false, p: 0, sel: 0, u: 0}, tl = {on: false, p: 0, sel: 0, u: 0}, TAGS = PROFILES.tags;
function tagOpen(i) { Object.assign(tw, {on: true, p: i, sel: 0}); sound("forward"); }
function tagPress(b) {
  if (tw.u < 9) return;
  if (b === "up" || b === "down") { tw.sel ^= 1; sound("move"); }
  else if (b === "b") { tw.on = false; sound("back"); }
  else if (b === "a" || b === "start") {
    tw.on = false; sound("forward");
    if (tw.sel) PROFILES.open(seat.indexOf(tw.p) + 1);
    else if (!tl.on) Object.assign(tl, {on: true, p: tw.p, u: 0, sel: 1 + TAGS.indexOf(ports[tw.p].nt)});
  }
}
// vanilla's own list on the door (mncharsel.c fn_802633B0): the fighter's name (no tag), the tags, NAME ENTRY; one another port has is grey
const rowY = k => 299 + 17.3 * k, used = k => k > 0 && k <= TAGS.length && ports.some((p, i) => i !== tl.p && p.nt === TAGS[k - 1]);
function listPress(b) {
  if (tl.u < 10) return; const n = TAGS.length + 2;
  if (b === "up" || b === "down") { const k = Math.max(0, Math.min(n - 1, tl.sel + (b === "down" ? 1 : -1))); if (k !== tl.sel) tl.sel = k; }
  else if (b === "b") { tl.on = false; sound("back"); }
  else if (b === "a") {
    if (used(tl.sel)) return;
    if (tl.sel === n - 1) tell(-1, "Melee's Name Entry opens here", "Not in this mockup"); else ports[tl.p].nt = tl.sel ? TAGS[tl.sel - 1] : "";
    tl.on = false; sound("move");
  }
}
function tags_() {   // each frame
  for (const q of [tw, tl]) if (q.on && (ports[q.p].kind !== 0 || ports[q.p].go === "out")) q.on = false;
  tw.u = Math.max(0, Math.min(15, tw.u + (tw.on ? 1 : -1))); tl.u = Math.max(0, Math.min(10, tl.u + (tl.on ? 1 : -1)));
  PROFILES.tick(); seat.forEach((i, n) => { const q = i >= 0 && ports[i].kind === 0 && !PROFILES.busy() && PROFILES.name(n + 1); if (q) ports[i].tag = q; if (i >= 0 && !PROFILES.busy()) wear(i, n + 1); });
  coins();
}
// a profile put on a port: its colour at once, its fighter and costume when it is another profile or another fighter. A profile
// with No default leaves the pick alone; a costume somebody has goes on to the next one, as when a player picks (vanilla)
function wear(i, ctl) {
  const p = ports[i], q = PROFILES.of(ctl); if (!q || p.kind !== 0 || p.go === "out") return;
  const to = q.col, key = [q.id, q.c, q.k].join();
  if (!to) p.col = null; else if (!p.col) p.col = [...to]; else if (p.col.some((v, k) => v !== to[k])) p.col = p.col.map((v, k) => Math.abs(to[k] - v) < 1 ? to[k] : v + (to[k] - v) * .25);
  // its tag too, unless another port has it: then the door shows the profile's name
  const tk = q.id + "," + q.tag; if (p.ownTag !== tk) { p.ownTag = tk; p.nt = q.tag && !ports.some((o, n) => n !== i && o.nt === q.tag) ? q.tag : ""; }
  if (p.own === key || p.go) return;
  const first = p.own === null && p.pic >= 0; p.own = key; return;   // coming in with a pick already made: it stays
  const has = k => ports.some((o, n) => n !== i && o.pic === q.c && (o.cos || 0) === k), N = PROFILES.costumes(q.c); let k = q.k; for (let n = 0; n < N && has(k); n++) k = (k + 1) % N;
  hands.forEach(h => { if (h.hold === i) h.hold = -1; }); pick(i, q.c, k); sound("put");
}
// the coins on the fighters: one that is put somewhere else glides there
const puck = [{}, {}, {}, {}];
function coins() { puck.forEach(o => { if (!o.at) return; if (KIT.t - o.seen > 2 || KIT.t < o.seen) { o.at = null; return; } o.at = o.at.map((v, k) => v + (o.to[k] - v) * .25); }); }
function tagList() {
  if (!tl.on || tl.u < 10) return; const p = ports[tl.p];
  [p.who || "NO NAME", ...TAGS, "NAME ENTRY"].forEach((q, k) => KIT.text(q, cx(tl.p) - 47 + (k && k <= TAGS.length ? 6 : 0), rowY(k), {w: k && k <= TAGS.length ? 74 : 80, size: [.593, .541], col: used(k) ? [.392, .392, .392, 1] : k && k <= TAGS.length ? C.white : [1, 1, 0, 1]}));
}
function tagWindow() {
  if (tw.u <= 0) return; const b = [cx(tw.p) - 78, 317, cx(tw.p) + 78, 393];
  if (!portWindow(tw.p, tw.u, b, "PORT " + (tw.p + 1), "")) return;
  ["Tag", "Profile"].forEach((q, i) => { const y = b[1] + 36.5 + i * 24.5, on = tw.sel === i; KIT.plate(b[0] + 6, y, 144, on, {scale: .66}); KIT.text(q, b[0] + 21, y, {w: 102, size: [.48, .52], col: on ? C.white : SOFT}); });
}
function window_() {
  if (win.u <= 0) return;
  const b = box();
  if (!portWindow(win.p, win.u, b, "PORT " + (win.p + 1), "Your lobby")) return;
  win.list.forEach((q, i) => {
    const y = b[1] + 39 + i * 25, on = win.sel === i; KIT.plate(b[0] + 6, y, b[2] - b[0] - 14, on, {scale: .66});
    const t = q.cpu ? -1 : KIT.character("s", q.pic, 0); if (t >= 0) KIT.picture(t, b[0] + 18, y - 10, b[0] + 38, y + 10, {z: .2});
    KIT.text(q.name, b[0] + (q.cpu ? 20 : 43), y, {w: 78, size: [.52, .56], col: on ? C.white : SOFT});
    KIT.text(q.where, b[2] - 118, y, {w: 84, align: 2, size: [.38, .42], col: q.where === "In a match" ? C.gold : SOFT});
  });
}

// ---- in and out. A change asked for in the middle of another goes on from where the door is
function enter(i, kind, o) {
  const p = ports[i]; let t = 0;
  if (p.go === "out") t = p.t < OUT.fold[0] ? IN.doors + 30 * (1 - p.t / 30) : IN.doors - Math.min(IN.doors, p.t - OUT.fold[0]);
  else if (!vacant(p)) t = IN.doors;   // a door that is there already (a player takes a CPU's, or the other way) opens again
  Object.assign(p, {kind, go: "in", t: t | 0, cpu: kind === 1, who: null, pic: -1, tag: "", ask: null, note: 0, red: 0, soon: 0, theirs: 0, nt: "", col: null, own: null, ownTag: null}, o);
  p.door = Math.max(0, Math.min(30, p.t - IN.doors)); sound("forward"); if (p.t === IN.doors) sound("open");
}
function leave(i) {
  const p = ports[i], h = hands[i]; if (vacant(p)) return;
  p.t = p.go !== "in" ? 0 : p.t < IN.doors ? OUT.fold[0] + Math.min(7, IN.doors - p.t) : Math.round(28 * (1 - p.door / 30));
  Object.assign(p, {was: p.kind === 1 ? 1 : 0, cpu: p.kind === 1, kind: 3, go: "out", door: 40 + p.t, gone: p.nt || p.tag || p.who, own: null, nt: "", who: null, tag: "", ask: null, soon: 0, theirs: 0}); sound("shut");
  if (i && seat.includes(i)) { PROFILES.quit(seat.indexOf(i) + 1); seat[seat.indexOf(i)] = -1; }
  if (h.on && i) h.on = false; hands.forEach(q => { if (q.hold === i) q.hold = -1; if (q.c === i && q.r === 4) { q.r = 3; q.slide = false; } });
}
const COINS = [9, 2, 19, 12];
function pick() {}   // nobody picks: the line does (lineup.js show)
const near = (l, x) => l.reduce((b, v, i) => Math.abs(v - x) < Math.abs(l[b] - x) ? i : b, 0);
const above = c => Math.max(1, Math.min(7, near(COLX, cx(c)))), under = c => near([0, 1, 2, 3].map(cx), COLX[c]);
function move(h, b) {
  if (h.slide) { const p = ports[h.c]; if (b === "left") p.level = Math.max(1, p.level - 1); if (b === "right") p.level = Math.min(9, p.level + 1); return; }
  const dx = b === "right" ? 1 : b === "left" ? -1 : 0;
  if (h.r > 2) {
    const own = h.c === h.i && mine(h.i);
    if (dx) { h.c = (h.c + dx + 4) % 4; h.r = 3; }
    else if (own && (b === "down" && h.r === 3 || b === "up" && h.r === 4)) h.r = 5;   // the forfeit button, between the two
    else if (b === "down") { if (open(ports[h.c])) h.r = 4; }
    else if (h.r > 3) h.r = 3; else if (LINEUP.picking()) { h.r = 2; h.c = above(h.c); } else if (h.i === 0) h.r = 0;
    return;
  }
  if (!LINEUP.picking()) { if (b === "down") { h.r = 3; h.c = 0; } return; }   // from the title back to the doors
  if (LINEUP.picking() && h.r < 0) { if (b === "down") h.r = 0; return; }
  if (dx) { do h.c = (h.c + dx + 9) % 9; while (ROWS[h.r][h.c].pic < 0); }
  else if (b === "up") h.r = Math.max(h.i ? 0 : -1, h.r - 1);
  else if (h.r < 2) { h.r++; h.c = h.r === 2 ? Math.max(1, Math.min(7, h.c)) : h.c; }
  else { h.r = 3; h.c = under(h.c); }
}
function addCpu(i) { enter(i, 1);  }
function ask(i, q) { Object.assign(ports[i], {kind: 2, go: null, ask: q, pics: q.pic, wait: 0, note: 0, red: 0, door: 0}); sound("forward"); }
function answer(i, yes) {
  const p = ports[i], q = p.ask; if (p.kind !== 2) return;
  if (yes) { enter(i, 0, {tag: q.name}); p.ask = q; p.theirs = 70; }
  else { Object.assign(p, {kind: 3, note: 150, noteText: q.name + " said no", red: 40, ask: null, rate: -6}); sound("error"); }
}
function press(b, who) {
  const n = who - 1;
  if (picks[n] && !picks[n].shut) return choosing(b, n);
  if (seat[n] < 0) { if (line.includes(n) && b === "b") unqueue(n); else if (b === "start" && !picks[n]) choose(n); return; }
  const i = seat[n], h = hands[i]; if (!h) return;
  if (PROFILES.busy()) { if (PROFILES.who() === who) PROFILES.press(b); return; }   // the maker has the whole screen
  if (warn.on) { if (warn.p === i) warnPress(b); return; }   // it covers this PC's screen
  if (MODES.on()) { if (!i) MODES.press(b); return; }
  if (tw.on && tw.p === i) return tagPress(b);
  if (tl.on && tl.p === i) return listPress(b);
  if (win.on) {
    if (i) return; if (win.u < 9) return;
    const n = win.list.length;
    if (b === "down" || b === "up") { win.sel = (win.sel + (b === "down" ? 1 : n - 1)) % n; sound("move"); }
    else if (b === "b") { win.on = false; sound("back"); }
    else if (b === "a" || b === "start") { const q = win.list[win.sel]; win.on = false; if (ports[win.p].kind !== 3) return; if (q.cpu) addCpu(win.p); else ask(win.p, q); }
    return;
  }
  if (!h.on) return;
  if (["up", "down", "left", "right"].includes(b)) return move(h, b);
  if (LINEUP.picking()) {
    if (b === "a" && GRID(h)) return LINEUP.add(i, ROWS[h.r][h.c].pic);
    if (b === "x") return LINEUP.fill(i); if (b === "y") return; if (b === "b" && !h.slide) return LINEUP.undo(i);
    if (b === "start") return LINEUP.confirm(i);
  }
  if (b === "a") {
    if (h.r < 3) {
      MODES.open();
      return;
    }
    const p = ports[h.c];
    if (h.r === 3 && h.c === 0 && i === 0) { if (h.hold < 0 && !charge) { tapT = 1; } return; }   // the HMN button: tap or hold (tick)
    if (h.hold >= 0) return;
    if (h.r === 5) return warnOpen(i);
    if (h.r === 4) { if (p.kind === 1) h.slide = !h.slide; else if (h.c === i && !tw.on && !win.on) tagOpen(i); else sound("error"); return; }
    if (p.kind === 1) leave(h.c);
    else if (p.kind === 0) { if (h.c === i) leave(i); }
    else if (p.kind === 2) { if (i === 0) { p.kind = 3; p.ask = null; sound("back"); } }
    else if (i === 0 && p.kind === 3) { win.list = options(); if (win.list.length === 1) addCpu(h.c); else { Object.assign(win, {on: true, p: h.c, sel: 0}); sound("forward"); } }
  } else if (b === "b") {
    if (h.slide) h.slide = false;
  } else if (b === "x" || b === "y") LINEUP.costume(i, b === "x" ? 1 : -1);
  else if (b === "start") LINEUP.result();
}
// START on a controller nobody plays with asks which port, as the lobby's CHOOSE YOUR PORT does: the port looked at says PRESS
// START, in a box of the port's color with the guest's name. Left and right pass over the ports that are taken. Looking at a port
// keeps nobody else off it: several guests can be on one, and the first A or START takes it. B goes back. With no port free nothing opens.
const picks = [null, null, null, null], EDGE = [[1, .25, .25], [.35, .65, 1], [1, .8, .1], [.27, .86, .4]];   // the lobby's own port colors
const free = i => i > 0 && ports[i].kind === 3;
const chosen = i => picks.some(q => q && !q.shut && q.p === i);
function choose(n) {
  if (line.includes(n)) return say(n);   // START again: their place once more
  if (!spare(n)) return; const i = [1, 2, 3].find(free);
  if (!i || [1, 2, 3].filter(free).length <= line.length) return queue(n);   // every port taken, or promised to the line
  picks[n] = {p: i, x: cx(i), u: 0, shut: false, col: [...EDGE[i]]}; sound("forward");
}
function choosing(b, n) {
  const q = picks[n], d = b === "left" ? 3 : b === "right" ? 1 : 0;
  if (d) { let i = q.p; do i = (i + d) % 4; while (i !== q.p && !free(i)); if (i !== q.p) { q.p = i; sound("move"); } }
  else if (b === "b") { q.shut = true; sound("back"); }
  else if ((b === "a" || b === "start") && q.u >= 6 && free(q.p)) { q.shut = true; sit(n, q.p); }   // taken this very frame: pickers() moves the box on
}
function pickers() {
  picks.forEach((q, n) => {
    if (!q) return;
    if (!q.shut && (!spare(n) || !free(q.p))) {   // somebody else got it, or the controller is out: on to the next free one
      const i = spare(n) ? [1, 2, 3].find(free) : 0; if (i) q.p = i; else { q.shut = true; if (spare(n)) queue(n); }
    }
    q.x += (cx(q.p) - q.x) * .35; q.col.forEach((v, k) => q.col[k] += (EDGE[q.p][k] - v) * .35); q.u += q.shut ? -1 : q.u < 8 ? 1 : 0; if (q.u <= 0) picks[n] = null;
  });
}
function boxesOf() {
  const home = q => q && !q.shut && q.u >= 6 && Math.abs(q.x - cx(q.p)) < 12;   // on its port, not on the way there
  picks.forEach((q, n) => {
    if (!q) return; const u = ease(q.u / 8), h = 84 * u, k = .8 + .2 * Math.cos(KIT.t * Math.PI / 11), mid = 350; if (h < 4) return;
    const with_ = picks.map((o, m) => home(o) && o.p === q.p ? m : 0).filter(Boolean), first = !home(q) || with_[0] === n;
    if (!first) return;   // guests on one port share its box
    KIT.frame9(KIT.scenes.tour2.models[6][0].d[0].tex[0].im, q.x - 65, mid - h, q.x + 65, mid + h, Math.min(12, h), 1, [...q.col.map(v => v * k), 1], .25);
    if (!home(q)) return; const t = (w, y, size, col) => KIT.text(w, q.x - 60, y, {w: 120, align: 1, size, col});
    t("Choose your", 283, [.46, .5]); t("port", 299, [.46, .5]); t("A - Take   B - Back", 422, [.36, .42], C.gold);
    const many = with_.length, gap = many > 2 ? 10.5 : 14;
    with_.forEach((m, a) => t("Guest " + m, many > 1 ? 398 + (a - (many - 1) / 2) * gap : 399, many > 2 ? [.34, .34] : many > 1 ? [.42, .44] : [.56, .6], [...q.col, 1]));
  });
}
// The room's line (lobby-design, "The line"): whoever joins with no port free waits in it, and the first gets the next port that
// comes free. The notice says so at the top middle, over the rules' name for 2.5 seconds; one after another when several come.
const notes = [], NOTE = {in: 10, stay: 150, out: 10}, nth = k => ["1st", "2nd", "3rd"][k];
const tell = (n, a, b) => { const k = notes.findIndex((q, i) => i && q.n === n); if (k > 0) notes.splice(k, 1); notes.push({n, a, b, t: 0}); };
const say = n => tell(n, "Guest " + n + " added to the queue", nth(line.indexOf(n)) + " in line");
function queue(n) { line.push(n); say(n); sound("forward"); }
function unqueue(n) { line.splice(line.indexOf(n), 1); tell(n, "Guest " + n + " left the queue", ""); sound("back"); }
function lineUp() {
  for (const n of [...line]) if (n > others_()) line.splice(line.indexOf(n), 1);   // their controller is out
  const i = line.length ? [1, 2, 3].find(q => free(q) && !ports[q].go) : 0;   // once whoever left is all the way out
  if (i) { const n = line.shift(); sit(n, i); tell(n, "Guest " + n + " is in", "Port " + (i + 1)); }
  const q = notes[0]; if (!q) return;
  if (++q.t < NOTE.in + NOTE.stay && notes.length > 1 && q.t > 60) q.t = NOTE.in + NOTE.stay;   // the next one waits: a second is enough
  if (q.t >= NOTE.in + NOTE.stay + NOTE.out) notes.shift();
}
function notice() {   // the tray's window, small, as the called-back notice's: it opens, holds the words, and shuts
  const q = notes[0]; if (!q) return;
  const u = Math.max(0, Math.min(NOTE.in, q.t, NOTE.in + NOTE.stay + NOTE.out - q.t)), x0 = 196, x1 = 514, mid = 58, h = 23 * Math.max(.4, u / NOTE.in);
  KIT.rect(x0 + 5, mid - h + 4, x1 - 5, mid + h - 4, [.02, .04, .1, 1]);
  if (!KIT.window(x0, mid - 23, x1, mid + 23, "", u)) return;
  KIT.text(q.a, x0 + 14, mid - (q.b ? 8 : 0), {w: x1 - x0 - 28, align: 1, size: [.56, .58]});
  if (q.b) KIT.text(q.b, x0 + 14, mid + 10, {w: x1 - x0 - 28, align: 1, size: [.46, .48], col: C.gold});
}
function sit(n, i) {
  if (!spare(n) || !free(i)) return; seat[n] = i;
  if (win.p === i) win.on = false;
  PROFILES.join(n + 1); enter(i, 0, {tag: PROFILES.name(n + 1) || "Guest " + n}); Object.assign(hands[i], {on: true, hold: -1, r: wasPick ? 1 : 3, c: wasPick ? above(i) : i, slide: false}); place(hands[i]);
}
// the page's buttons: people coming and going by themselves
let later = [];
const NAMES = ["", "Riley", "Quinn", "Casey"];
function remote(i) { if (ports[i].kind !== 3 && ports[i].kind !== 1) return; if (win.p === i) win.on = false; enter(i, 0, {tag: NAMES[i]}); ports[i].theirs = 70; }
const cpuIn = i => { if (ports[i].kind === 3) { enter(i, 1); ports[i].soon = 45; } };
const wait = (n, f) => later.push([n, f]);
const own = () => { const p = ports[0]; hands[0].slide = false; if (p.kind === 1) { enter(0, 0, {tag: PROFILES.name(1) || "You"}); pick(0, 2); } else { p.kind = p.kind === 4 ? 0 : 4; sound("forward"); } };
const show = {
  tag() { reset(); hands[0].r = 4; hands[0].c = 0; wait(30, () => tagOpen(0)); },
  join() { const i = [1, 2, 3].find(n => ports[n].kind === 3); if (i) remote(i); },
  leave() { const i = [3, 2, 1].find(n => ports[n].kind === 0); if (i) leave(i); },
  cpu() { const i = [1, 2, 3].find(n => ports[n].kind === 3); if (i) cpuIn(i); },
  quit() { const i = [3, 2, 1].find(n => !seat.includes(n) && LINEUP.canForfeit(n)); if (i && LINEUP.forfeit(i)) sound("back"); },
  uncpu() { const i = [3, 2, 1].find(n => ports[n].kind === 1); if (i) leave(i); },
  all() { [1, 2, 3].forEach((n, k) => { if (ports[n].kind === 3) wait(1 + 6 * k, () => remote(n)); }); },
  none() { [1, 2, 3].forEach((n, k) => wait(1 + 6 * k, () => leave(n))); },
  yes() { const i = [1, 2, 3].find(n => ports[n].kind === 2) || [1, 2, 3].find(n => ports[n].kind === 3); if (!i) return; if (ports[i].kind === 3) { ask(i, LOBBY[0]); ports[i].will = 1; } else answer(i, true); },
  no() { const i = [1, 2, 3].find(n => ports[n].kind === 2) || [1, 2, 3].find(n => ports[n].kind === 3); if (!i) return; if (ports[i].kind === 3) { ask(i, LOBBY[1]); ports[i].will = 0; } else answer(i, false); },
  demo() { reset(); hands[0].r = 2; hands[0].c = 4; wait(40, () => remote(1)); wait(130, () => cpuIn(2)); wait(230, () => { ask(3, LOBBY[3]); }); wait(400, () => answer(3, true)); wait(540, () => leave(1)); wait(640, () => leave(2)); wait(740, () => { ask(1, LOBBY[1]); }); wait(860, () => answer(1, false)); wait(1000, () => leave(3)); },
};
let aDown = false, wasPick = false;
const padA = () => aDown || [...(navigator.getGamepads ? navigator.getGamepads() : [])].some(p => p && p.buttons[0] && p.buttons[0].pressed);
function button() {   // as built (docs/lobby-design-2026-12-18.md): a tap within 10 frames sits out, a hold of 30 fills the meter and opens the CPU
  if (!tapT) { if (charge > 0) charge = Math.max(0, charge - 1 / 30); return; }
  const on = hands[0].r === 3 && hands[0].c === 0;
  if (padA() && on) { tapT++; if (ports[0].kind === 1) { tapT = 0; own(); return; } charge += 1 / 30; if (charge >= 1) { charge = 0; tapT = 0; enter(0, 1); ports[0].soon = 34; } }
  else { if (on && tapT <= 10) { own(); charge = 0; } tapT = 0; }
}
return {
  reset, plug, spare, seat, picks, line, notes, ports: () => ports, hands, net, win, press, show, IN, OUT,
  sound(f) { sound = f; }, held(v) { aDown = v; }, setNet(v) { net.on = v; reset(); },
  tick() {
    win.u = Math.max(0, Math.min(15, win.u + (win.on ? 1 : -1)));
    later.forEach(q => q[0]--); const due = later.filter(q => q[0] <= 0); later = later.filter(q => q[0] > 0); due.forEach(q => q[1]());
    button(); pickers(); lineUp(); tags_(); LINEUP.step(); MODES.tick();
    ports.forEach((p, i) => { if (p.kind > 1 || p.go) show_.drop(i); }); if (show_.step(k => sound(k))) LINEUP.fresh();
    if (warn.on) { warn.t++; if (!mine(warn.p)) warn.on = false; }
    hands.forEach(h => { if (h.r === 5 && !mine(h.i)) h.r = 3; });
    if (LINEUP.picking() !== wasPick && !MODES.on()) {   // the lines are to be picked: every hand to the fighters; picked: back to the doors
      wasPick = LINEUP.picking(); hands.forEach(h => { if (h.on) { h.r = wasPick ? 1 : 3; h.c = wasPick ? above(h.i) : h.i; } }); if (!wasPick) ports.forEach(p => p.pic = -1);
    }
    hands.forEach(h => { const r = LINEUP.rows[h.i]; h.hold = GRID(h) && r && LINEUP.canPick(h.i) && !LINEUP.full(h.i) ? h.i : -1; });
    hands.forEach(h => { const t = target(h); h.x += (t[0] - h.x) * .3; h.y += (t[1] - h.y) * .3; });
    ports.forEach((p, i) => {
      if (p.note > 0) p.note--; if (p.red > 0) p.red--;
      if (p.go === "in") { p.t++; p.door = Math.max(0, Math.min(30, p.t - IN.doors)); if (p.t === IN.doors) sound("open"); if (p.t >= IN.end) p.go = null; }
      else if (p.go === "out") { p.t++; p.door = Math.min(70, 40 + p.t); if (p.t >= 30) p.pic = -1; if (p.t >= OUT.end) { p.go = null; p.door = 0; p.cpu = false; } }
      p.panel = p.kind === 1 && p.door === 30 ? Math.min(10, p.panel + 1) : 0;
      const fast = p.go === "in" ? 14 : p.go === "out" ? mix(14, 1, smooth(span(p.t, OUT.ring[0], OUT.end))) : p.kind === 2 ? 3 : 1;
      p.rate += (fast - p.rate) * .2; p.spin += p.rate * Math.PI / 300;
      p.glow += ((p.kind === 3 && !p.go && (over(i) || chosen(i)) ? .5 + .5 * Math.sin(KIT.t / 8) : 0) - p.glow) * .25;
      if (p.soon && --p.soon === 0 && !hands.some(h => h.hold === i)) pick(i, COINS[i]);
      if (p.theirs && --p.theirs === 0) pick(i, p.ask ? p.ask.pic : COINS[i]);
      if (p.kind === 2 && ++p.wait > 170) { const yes = p.will !== undefined ? p.will : p.ask.name !== "Sam"; delete p.will; answer(i, yes); }
    });
    turns();
  },
  draw() {
    select();
    KIT.text("UCF 0.84", 300, 28, {w: 110, align: 1, size: [.46, .5]});
    KIT.text(LINEUP.picking() ? "Pick " + LINEUP.cfg.n + (LINEUP.cfg.n > 1 ? " fighters!" : " fighter!") : (LINEUP.cfg.loser ? "Loser" : "Winner") + " advances!", 238, 54, {w: 226, align: 1, size: [.8, .8]});
    window_(); tagWindow(); MODES.draw(); LINEUP.fade(); notice(); PROFILES.draw(); warning();
  },
  match: i => LINEUP.result(i), set(k, v) { LINEUP.cfg[k] = v; if (k !== "stocks" && k !== "percent") LINEUP.fresh(); }, init() { reset(); wait(20, () => remote(1)); }, ready() { PROFILES.ready(); }, tw, tl, warn, mine, win_: show_,
};
})();
MOCKUP.init();
