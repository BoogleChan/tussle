// Ironman (working name): every player has a line of fighters in a random order, played from left to right. Nobody picks: after a
// match the winner goes on to their next fighter, or the loser does. The character grid becomes the lines, one row a player,
// with the player's coin on the fighter whose turn it is. The icons are the select's own (MnSlChr menu joints 0x03-0x22) with their
// own flash (frames 10-22); a row slides as an unlocked fighter's icon does (20 even frames). Hidden ones are the stage select's
// tile for a stage not found yet. docs/ironman-mode-2026-12-24.md
"use strict";
const LINEUP = (() => {
const C = KIT.colour, clamp = v => Math.max(0, Math.min(1, v)), mix = (a, b, u) => a + (b - a) * u;
const JOINT = {21: 0x04, 8: 0x10, 7: 0x11, 5: 0x12, 12: 0x13, 17: 0x14, 1: 0x15, 0: 0x16, 24: 0x06, 19: 0x08, 2: 0x17, 11: 0x18, 14: 0x19, 4: 0x1a, 16: 0x1b, 18: 0x1c, 6: 0x1d, 20: 0x0a, 23: 0x0c, 13: 0x1e, 15: 0x1f, 10: 0x20, 3: 0x21, 9: 0x22, 22: 0x0e};   // ICONJOINT_*
const NAME = {21: "Dr. Mario", 8: "Mario", 7: "Luigi", 5: "Bowser", 12: "Peach", 17: "Yoshi", 1: "DK", 0: "C. Falcon", 24: "Ganondorf", 19: "Falco", 2: "Fox", 11: "Ness", 14: "Ice Climbers", 4: "Kirby", 16: "Samus", 18: "Zelda", 6: "Link", 20: "Young Link", 23: "Pichu", 13: "Pikachu", 15: "Jigglypuff", 10: "Mewtwo", 3: "Mr. Game & Watch", 9: "Marth", 22: "Roy"};
const ALL = Object.keys(NAME).map(Number), STOCKS = 4;
const PORT = [[255, 64, 64], [84, 118, 255], [255, 204, 36], [60, 220, 80]], GREY = [190, 190, 198];
const cfg = {loser: 0, hide: 0, pick: 1, n: 10, stocks: 1, percent: 1};   // (the page opens on the new settings; the game starts with them off)
// the frames of a return from a match
const T = {fade: 15, black: 35, back: 50, flash: 66, next: 80, slide: 20, turn: 10, rest: 24};
const rows = [null, null, null, null];
let P = null, sound = () => {}, tell = () => {}, won = () => {}, run = null, started = false, over = null, geo = {n: 0, k: 20, from: {}, to: {}};
// picking (cfg.pick): nobody has a line until everybody in the run has filled theirs and pressed START
let picking = false, local = () => false;
const deck = () => { const d = ALL.slice(); for (let i = d.length - 1; i > 0; i--) { const j = Math.random() * (i + 1) | 0; [d[i], d[j]] = [d[j], d[i]]; } return d.slice(0, cfg.n); };
const playing = i => P[i].kind < 2 && P[i].go !== "out", live = () => rows.map((r, i) => r && !r.out ? i : -1).filter(i => i >= 0);

// ---- where the rows are, in the middle of the grid's space. Up to three players' icons are vanilla's size
const W = 62, H = 58.3, X0 = 35, X1 = 607, LAY = {1: [66, 1], 2: [66, 1], 3: [61.5, 1], 4: [46.4, .747]};   // from row to row, icon scale
function lay(list) {   // port -> [top, icon scale]
  const [h, s] = LAY[list.length] || LAY[4], top = 70 + (184 - (list.length - 1) * h - H * s) / 2, o = {};
  list.forEach((i, k) => o[i] = [top + k * h, s]); return o;
}
function place() {
  const list = rows.map((r, i) => r ? i : -1).filter(i => i >= 0), key = list.join();
  if (geo.key !== key) { const now = {}; list.forEach(i => { const q = at(i); if (q) now[i] = q; }); geo = {key, from: now, to: lay(list), k: 0}; }
  else if (geo.k < 20) geo.k++;
}
function at(i) { const b = geo.to[i], a = geo.from[i]; return !b ? null : !a ? b : b.map((v, k) => mix(a[k], v, Math.min(1, geo.k / 20))); }
const pitch = s => 63.7 * s + .8 * (1 - s), seen = s => Math.floor((X1 - X0 + 2) / pitch(s) + .02);
const wants = (r, s) => Math.max(0, Math.min(r.at - (seen(s) > 9 ? 2 : 1), r.line.length - seen(s)));   // the fighters gone by that stay in sight

// ---- an icon: the select's own joint by itself, with the picture and the panel's two colours it is given
const kept = new Map();
function model(pic, hidden, col) {
  const key = pic + "," + hidden + "," + col; if (kept.has(key)) return kept.get(key);
  const m = KIT.scenes.css.models.menu, src = m[hidden ? 0x10 : JOINT[pic]], t = [];
  src.d.forEach((d, k) => t.push(Object.assign({}, d, {tex: d.tex.map(x => k === 0 && col ? Object.assign({}, x, {tev: Object.assign({}, x.tev, {k: [...col, 0], t0: [...col.map(v => v * .28 | 0), 0]})}) : k === 1 && hidden ? Object.assign({}, x, {im: KIT.pictures.hidden}) : x)})));
  const o = [Object.assign({}, src, {p: -1, t: [0, 0, 0], s: [1, 1, 1], r: [0, 0, 0], an: null, d: t})]; kept.set(key, o); return o;
}
const spot = (x, y, z) => [(x - 320) / 9.117, (240 - y) / 8.327, z || 0];
// the name on it again, in the player's colour: its letters alone (extra.py), on the plain icon's joint
function letters(pic) {
  const key = "name" + pic; if (kept.has(key)) return kept.get(key);
  const src = KIT.scenes.css.models.menu[0x10], tex = src.d[1].tex.map(x => Object.assign({}, x, {im: KIT.pictures[key]}));
  const o = [Object.assign({}, src, {p: -1, t: [0, 0, 0], s: [1, 1, 1], r: [0, 0, 0], an: null, d: [Object.assign({}, src.d[1], {tex})]})]; kept.set(key, o); return o;
}
function icon(pic, x, y, s, o) {   // o: wide 0-1 (turning over or opening on its middle line), hidden, col, ink (the name's colour), f (its flash), lit
  const w = o.wide === undefined ? 1 : Math.max(.02, o.wide);
  const q = {f: o.f || 0, t: spot(x + W * s * (1 - w) / 2, y), s: [s * w, 1.25 * s, 1], tint: [o.lit, o.lit, o.lit, 1]};
  HSD.draw(model(pic, o.hidden ? 1 : 0, o.col), q); if (!o.hidden) HSD.draw(letters(pic), Object.assign(q, {tint: [...o.ink.map(v => v / 204 * o.lit), 1]}));
}

// ---- the run
function deal(i, late) { rows[i] = {line: cfg.pick ? [] : deck(), set: false, left: null, wait: 40 + 9 * i, at: 0, out: false, won: false, age: late ? -20 : -8 * i, off: 0, was: 0, k: 20, turn: 0, open: 0, flash: 99, face: -1}; }
function fresh() { won(-1, []); started = false; picking = !!cfg.pick; over = null; run = null; rows.forEach((r, i) => { if (r) deal(i); if (P[i]) P[i].wait_ = false; }); geo.key = null; place(); }
function show(i, quiet) {   // the fighter whose turn it is goes on the door
  const r = rows[i], p = P[i], c = r.line[r.at]; r.face = c; p.pic = c; p.who = NAME[c]; p.cos = 0;
  for (let k = 0; k < PROFILES.costumes(c) && P.some((q, n) => n !== i && rows[n] && q.pic === c && (q.cos || 0) === p.cos); k++) p.cos = (p.cos + 1) % PROFILES.costumes(c);
  if (!quiet) { sound("put"); sound("name" + c); }
}
function costume(i, d) {
  const p = P[i]; if (!rows[i] || p.pic < 0) return; const n = PROFILES.costumes(p.pic); let k = p.cos || 0;
  do k = (k + d + n) % n; while (k !== p.cos && P.some((q, m) => m !== i && q.pic === p.pic && (q.cos || 0) === k)); p.cos = k; sound("move");
}
// ---- picking: a fighter goes on the end of the line, none twice; B takes the last one back, X fills the rest at random
const full = i => rows[i].line.length >= cfg.n, canPick = i => picking && !!rows[i] && !rows[i].set;
function add(i, c) {
  const r = rows[i]; if (!canPick(i) || full(i) || r.line.includes(c)) return sound("error");
  r.line.push(c); r.flash = 0; r.last = c; if (local(i)) { sound("put"); sound("name" + c); }
}
function undo(i) { const r = rows[i]; if (!r) return; if (r.set) r.set = false; else if (!r.line.length) return; else r.line.pop(); sound("back"); }
function fill(i) { const r = rows[i]; if (!canPick(i) || full(i)) return sound("error"); r.line.push(...deck().concat(ALL).filter((c, k, l) => l.indexOf(c) === k && !r.line.includes(c)).slice(0, cfg.n - r.line.length)); sound("put"); }
function confirm_(i) { if (!canPick(i) || !full(i)) return sound("error"); rows[i].set = true; sound("forward"); }
function finishAll() { rows.forEach((r, i) => { if (r && !local(i) && !r.set) { fill(i); r.set = true; } }); }
function picks() {   // everybody else picks by themselves; a CPU's line is drawn when the lines come up
  rows.forEach((r, i) => {
    if (!r || P[i].go || P[i].door !== 30) return; r.flash++; if (local(i)) return;
    if (P[i].kind === 1) { r.set = true; return; }
    if (r.set || --r.wait > 0) return; r.wait = 24 + Math.random() * 40;
    if (full(i)) r.set = true; else { const l = ALL.filter(c => !r.line.includes(c)); add(i, l[Math.random() * l.length | 0]); }
  });
  const l = live(); if (l.length < 2 || !l.every(i => rows[i].set && P[i].door === 30)) return;
  picking = false; l.forEach(i => { const line = P[i].kind === 1 ? deck() : rows[i].line; deal(i); rows[i].line = line; }); geo.key = null; sound("forward");
}
const ready = () => !picking && !run && live().length > 1 && live().every(i => rows[i].age > 40 && P[i].door === 30);
// a match is played and port i goes on to their next fighter
function result(i) {
  if (over !== null) return fresh(); if (!ready()) return sound("error"); if (i === undefined) { const l = live(); i = l[Math.random() * l.length | 0]; }
  if (!rows[i] || rows[i].out) return sound("error"); started = true; run = {t: 0, i};
  // who is alive at the end: the winner, with what the match left them
  const l = live().filter(k => k !== i), top = cfg.loser ? l[Math.random() * l.length | 0] : i;
  run.left = live().map(k => { const o = rows[k].left || {}; return k !== top ? [k, null] : [k, {stocks: cfg.stocks ? 1 + (Math.random() * (o.stocks || STOCKS) | 0) : 0, percent: cfg.percent ? 12 + Math.random() * 130 | 0 : 0}]; }); sound("forward");
}
function step() {
  P.forEach((p, i) => {
    if (playing(i)) { if (!rows[i]) { if (!started) deal(i, rows.some(Boolean)); p.wait_ = started; } }
    else if (rows[i]) { rows[i] = null; p.wait_ = false; if (started && live().length < 2) fresh(); }
    else p.wait_ = false;
  });
  if (picking) return picks();
  place();
  rows.forEach((r, i) => {
    if (!r) return; r.age++; r.flash++;
    if (r.age === 24 && r.face < 0) { r.turn = cfg.hide ? 1 : 0; if (!cfg.hide) { show(i, true); r.flash = 0; } }
    if (r.turn) { if (r.turn === 6) { r.open = r.at + 1; show(i, !run); } if (++r.turn > T.turn) { r.turn = 0; r.flash = 0; } }
    const s = (geo.to[i] || LAY[4])[1], to = wants(r, s);
    if (to !== r.to) { r.was = r.off; r.to = to; r.k = run ? 0 : 20; } if (r.k < T.slide) r.k++; r.off = mix(r.was, r.to, r.k / T.slide);
  });
  if (!run) return; run.t++; const r = rows[run.i], t = run.t; if (!r) { run = null; return; }
  if (t === T.black) run.left.forEach(([k, v]) => { if (rows[k]) rows[k].left = v; });
  if (t === T.flash) { r.flash = 0; sound("move"); }
  if (t === T.next) {
    r.at++;
    if (r.at === r.line.length) { finish(run.i); run = null; return; }
    run.wait = T.next + (wants(r, geo.to[run.i][1]) !== r.to ? T.slide : 4);
  }
  if (t === run.wait) { if (cfg.hide) r.turn = 1; else { show(run.i); r.flash = 0; } }
  if (run.wait && t > run.wait + T.rest) run = null;
}
const nameOf = i => { const p = P[i]; return p.nt || p.tag || (p.kind === 1 ? "CPU " + (i + 1) : "Player " + (i + 1)); };
// the run is won: the set's win on the doors (win_show.js), Success! on the winner's and Failure on everybody else's; new lines after it
function win(i) { over = i; rows[i].won = true; won(i, rows.map((r, k) => r && k !== i ? k : -1).filter(k => k >= 0)); }
// a player gives up the run: out, as if their fighters had run out. The last one left wins, whoever advances
const canForfeit = i => !picking && over === null && !run && !!rows[i] && !rows[i].out && rows[i].age > 40 && P[i].door === 30 && live().length > 1;
function forfeit(i) {
  if (!canForfeit(i)) return false; const r = rows[i], l = live().filter(k => k !== i); started = true; r.out = r.quit = true; r.turn = 0;
  if (l.length === 1) { win(l[0]); }
  else tell(nameOf(i) + " forfeited", l.length + " players left");
  return true;
}
function finish(i) {
  if (cfg.loser) { rows[i].out = true; const l = live(); if (l.length > 1) { tell(nameOf(i) + (nameOf(i) === "You" ? " are out" : " is out"), l.length + " players left"); sound("back"); return; } i = l[0]; }
  win(i);
}

// ---- drawing: after the select's own model, before the hands
const coins = new Map();
function draw(coin) {
  if (picking) return;
  const css = KIT.scenes.css, cw = gl.canvas.width / 640, ch = gl.canvas.height;
  rows.forEach((r, i) => {
    const q = at(i); if (!r || !q) return; const [y, s] = q, step_ = pitch(s), col = P[i].kind === 1 ? GREY : P[i].col ? P[i].col.map(v => v | 0) : PORT[i];
    HSD.scene(css); HSD.setFog(false);
    gl.enable(gl.SCISSOR_TEST); gl.scissor((X0 - 1) * cw, 0, (X1 - X0 + 3) * cw, ch);
    r.line.forEach((c, k) => {
      const x = X0 + (k - r.off) * step_; if (x < X0 - step_ || x > X1) return;
      const n = k - Math.ceil(r.off - .01), born = r.age - Math.max(0, n) - 1; if (born <= 0) return;   // one after another, open in 5
      const now = k === r.at && !r.out, gone = k < r.at || r.out, turn = now && r.turn, hidden = cfg.hide && k >= r.open && !(cfg.pick && local(i));
      icon(c, x, y, s, {wide: turn ? Math.abs(Math.cos(Math.PI * r.turn / T.turn)) : Math.min(1, born / 5), hidden, ink: col, col: now ? col : null, lit: gone ? .32 : 1, f: now && r.flash < 13 || k === r.at && r.flash < 13 ? 10 + r.flash : 0});
    });
    gl.disable(gl.SCISSOR_TEST);
    HSD.scene(KIT.camera); HSD.setFog(false);
    const now = X0 + (r.at - r.off) * step_;
    if (!r.out && r.at < r.line.length && r.age > 24) {
      const p = KIT.t % 11 <= 5 ? KIT.t % 11 / 5 : 1; KIT.frame9(KIT.scenes.tour2.models[6][0].d[0].tex[0].im, now - 2.5, y - 2.5, now + W * s + 2.5, y + H * s + 2, Math.min(12, 14 * s + 3), 1, [...col.map(v => v / 255 * (1.15 - .4 * p)), 1], .25);
    }
  });
  // the coins, over every row: on the fighter whose turn it is, on the last one of a line played through; none for who is out.
  // One goes on to the next fighter as the select's coins glide
  rows.forEach((r, i) => {
    const q = at(i); if (!r || !q || r.out || r.age <= 24) return; const [y, s] = q, k = Math.min(r.at, r.line.length - 1);
    const x = X0 + (k - r.off) * pitch(s) + W * s / 2; coin(P[i], i, x, y + H * s / 2, s);
  });
}
// a door's box, as SITTING OUT's: out of the run, or here since it began
const box = i => { const r = rows[i], p = P[i]; return p.go ? null : r && r.out ? ["OUT", r.quit ? "Forfeit" : ""] : p.wait_ && p.kind < 2 ? ["NEXT", "RUN"] : null; };
function fade() { if (!run || run.t >= T.back) return; const t = run.t, a = t < T.fade ? t / T.fade : t < T.black ? 1 : 1 - (t - T.black) / (T.back - T.black); KIT.rect(0, 0, 640, 480, [0, 0, 0, a]); if (t >= T.fade && t < T.black) KIT.text("(the match)", 220, 240, {w: 200, align: 1, size: [.6, .64], col: [.6, .6, .6, 1]}); }
return {cfg, rows, JOINT, step, draw, box, fade, result, fresh, forfeit, canForfeit, costume, ready, live, nameOf, at, run: () => run, over: () => over, started: () => started,
  STOCKS, NAME, picking: () => picking, full, canPick, add, undo, fill, confirm: confirm_, finishAll, local: i => local(i),
  // what a player starts the next match with, when it isn't a fresh start
  left: i => { const r = rows[i], v = r && !r.out && !picking && over === null && r.left; return v && (cfg.stocks && v.stocks && v.stocks < STOCKS || cfg.percent && v.percent) ? {stocks: cfg.stocks ? v.stocks : 0, percent: cfg.percent ? v.percent : -1} : null; },
  bind(ports, f, g, h, l) { P = ports; sound = f; tell = g; won = h; local = l; }, clear() { rows.fill(null); started = false; picking = !!cfg.pick; run = over = null; geo = {n: 0, k: 20, from: {}, to: {}}; }};
})();
