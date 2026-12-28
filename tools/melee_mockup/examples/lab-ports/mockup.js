// The Training Lab's character select with Import and Hazards back in the middle, as TM-CE has them, and four narrower ports
// at their sides (2026-12-23). A port is narrowed by moving its right half in, so no line, corner or letter is squeezed, and a
// portrait shows a narrower part of its picture. From examples/training-select. docs/training-ce-multiplayer-2026-12-22.md
"use strict";
const MOCKUP = (() => {
const C = KIT.colour, clamp = v => Math.max(0, Math.min(1, v)), ease = u => 1 - (1 - clamp(u)) ** 2;
const SOFT = [.78, .78, .82, 1], RED = [1, .45, .38, 1];
// the grid, as on the disc: a fighter's name, its picture number
const ROWS = [["Dr. Mario", 21, "Mario", 8, "Luigi", 7, "Bowser", 5, "Peach", 12, "Yoshi", 17, "DK", 1, "C. Falcon", 0, "Ganondorf", 24],
  ["Falco", 19, "Fox", 2, "Ness", 11, "Ice Climbers", 14, "Kirby", 4, "Samus", 16, "Zelda", 18, "Link", 6, "Young Link", 20],
  ["", -1, "Pichu", 23, "Pikachu", 13, "Jigglypuff", 15, "Mewtwo", 10, "Mr. Game & Watch", 3, "Marth", 9, "Roy", 22, "", -1]]
  .map(r => { const o = []; for (let i = 0; i < r.length; i += 2) o.push({name: r[i], pic: r[i + 1]}); return o; });
const COLX = [65, 128, 192, 257, 320, 385, 449, 513, 576], ROWY = [102, 161, 221];
// the events: how many ports, and whether the CPU can take one
const EVENTS = [{name: "Training Lab", max: 4, cpu: true}];
const PAL = [2, 0, 8, 1], SIGN = 354;   // PRESS START's middle
// the ports' left edges in the select's units (9.117 pixels each) and how much narrower each is than the game's 14.2
const LAYOUTS = {new: {left: [-30.2, -17.7, 6.3, 18.8], cut: 2.8, buttons: [[0, -7, 5.3], [0, -13, 5.3]]},
  old: {left: [-30.2, -14.8, .6, 16], cut: 0, buttons: [[-29.05, 2.05, 3.7], [29.05, 2.05, 3.7]]}};
const OLD = LAYOUTS.old.left, X0 = 320, U = 9.117, UY = 8.327;
let L = LAYOUTS.new, hazards = false, importing = 0;
const width = () => 14.2 - L.cut, slot = i => i, cx = i => X0 + U * (L.left[i] + width() / 2 + .1);
const button = n => { const b = L.buttons[n]; return [X0 + U * b[0], 240 - UY * b[1], U * b[2], UY * 2.5]; };
// which part of the portrait shows, for a fighter who doesn't stand in the middle: -1 its left edge, 0 the middle, 1 its right
const LOOK = {1: 1, 5: 1, 9: 1, 11: 1, 13: 1, 14: 1, 15: 1, 16: 1, 19: 1, 21: 1, 22: 1, 23: 1, 24: -1};   // DK, Bowser, Marth, Ness, Pikachu, Ice Climbers, Jigglypuff, Samus, Falco, Dr. Mario, Roy, Pichu; Ganondorf
const narrowed = new Map();
function narrow(m) {   // the select's model with its ports cut by L.cut
  if (!L.cut) return m;
  if (narrowed.has(m)) return narrowed.get(m);
  const cut = L.cut, out = m.slice();
  const remesh = (j, n, f, keep) => { const d = out[j].d.slice(); d[n] = Object.assign({}, d[n], {mesh: d[n].mesh.map(g => {
    const pos = Array.from(g.pos), uv = g.uv0 && !keep ? Array.from(g.uv0) : g.uv0;
    let a = 0, b = 0, ua, ub; if (uv) { for (let k = 0; k < pos.length; k += 3) { if (pos[k] < pos[a]) a = k; if (pos[k] > pos[b]) b = k; } ua = uv[a / 3 * 2]; ub = uv[b / 3 * 2]; }
    const xa = pos[a], xb = pos[b];
    for (let k = 0; k < pos.length; k += 3) { pos[k] = f(pos[k], xa, xb); if (uv && !keep) uv[k / 3 * 2] = ua + (ub - ua) * (pos[k] - xa) / (xb - xa); }
    return Object.assign({}, g, {pos, uv0: uv, id: 0});
  })}); out[j] = Object.assign({}, out[j], {d}); };
  const right = x => x > 7.1 ? x - cut : x, half = x => x > .5 ? x - cut / 2 : x < -.5 ? x + cut / 2 : x;
  const k = (11.58 - cut) / 11.58;
  for (let i = 0; i < 4; i++) {
    remesh(0x29 + i, 0, right); remesh(0x29 + i, 1, right); remesh(0x33 + i, 0, right);
    [0x87, 0x88, 0x8a, 0x8b].forEach(j => remesh(j + 8 * i, 0, right));
    const s = 0x3d + 6 * i; remesh(s, 0, half);   // the CPU's level: its box, its two words, its track
    out[s + 1].d.forEach((d, n) => remesh(s + 1, n, n < 2 ? x => x + cut / 2 : x => x * k, true));
    const mid = -23.1 + 15.4 * i; remesh(0x55, i, x => x > mid ? x - cut : x);
  }
  narrowed.set(m, out); return out;
}
const PORTC = [[1, .3, .3], [.36, .5, 1], [1, .8, .16], [.26, .88, .34]];   // PRESS START's: vanilla's red, and the ports' own
// kind: 0 a player, 1 CPU, 2 invited (waiting), 3 free. door: the door's own frame (0-30 opens, 40-70 closes). sign: 1 while PRESS START shows
const port = (i, kind) => ({i, kind, who: null, pic: -1, level: 3, tag: "", door: kind === 3 ? 0 : 30, sign: kind === 3 ? 1 : 0 , word: "PRESS", next: "PRESS", from: "PRESS", turn: 0, wait: 0, note: 0, noteText: "", glow: 0});
let clock = 0, ports, ev = 0, ready = 0, start = 0;
const net = {on: false};
const LOBBY = [{name: "Riley", pic: 9, where: "In the lobby"}, {name: "Sam", pic: 2, where: "In the lobby"}, {name: "Quinn", pic: 12, where: "In a match"}, {name: "Casey", pic: 16, where: "In the lobby"}];
// a hand for every player on this PC. c, r: over the grid (r 0-2); r 3: over the ports (c is the port); r -1: BACK
// who is on this PC: c, r: over the grid (r 0-2) or the ports (r 3 the tab, r 4 a CPU's level; c the port). hold: the port whose coin it carries
const hands = [0, 1, 2, 3].map(i => ({i, on: false, c: 1 + i, r: 1, b: 0, x: 0, y: 0, hold: -1, slide: false}));
const win = {on: false, by: 0, p: 1, sel: 0, u: 0, list: []};
const LV0 = () => -5 * (11.58 - L.cut) / 11.58, LVS = () => 1.25 * (11.58 - L.cut) / 11.58;
const target = h => h.r === 5 ? [button(h.b)[0] + 8, button(h.b)[1] + 6] : h.r === 4 ? [cx(h.c) + 3.6 + U * (LV0() + LVS() * (ports[h.c].level - 1)), 381] : h.r === 3 && h.hold === h.i && h.c === h.i ? [cx(h.c) + 16, 372] : h.r === 3 ? [cx(h.c) + (ports[h.c].kind > 1 ? 12 : -36), ports[h.c].kind > 1 ? 443 : 266] : [COLX[h.c], ROWY[h.r]];
const place = h => { const t = target(h); h.x = t[0]; h.y = t[1]; };
function reset() {
  ports = [0, 1, 2, 3].map(i => port(i, i ? 3 : 0)); ready = 0; start = 0; clock = 0; win.on = false; win.u = 0;
  hands.forEach((h, i) => { Object.assign(h, {on: i === 0, c: 1 + i, r: 1, hold: i ? -1 : 0, slide: false}); place(h); });
  ports[0].tag = net.on ? "You" : "";
}
const E = () => EVENTS[ev], usable = i => i < E().max, open = p => p.kind < 2;

// ---- models: hands and coins keep their port's colour whichever way the hand is held
const kept = new Map();
function hand(i) {
  // joint 3's picture is the port's number (every 4 frames) in the port's colour (every frame): 5 x port
  if (!kept.has(i)) kept.set(i, KIT.scenes.css.models.hand.map((j, n) => n !== 3 ? j : Object.assign({}, j, {d: j.d.map(d => Object.assign({}, d, {tex: d.tex.map(t => t.an ? Object.assign({}, t, {an: Object.assign({}, t.an, {tr: t.an.tr.map(q => Object.assign({}, q, {k: [[0, 1, HSD.ev(q.k, i * 5), 0]]}))})}) : t)}))})));
  return kept.get(i);
}
const range = (a, b) => Array.from({length: b - a + 1}, (_, i) => a + i);
const ONLY_TOP = new Set(range(40, 78)), DOORS = new Set([...range(1, 39), 56, 57, 58, 59, 86]);
const at = (x, y, z) => [(x - 320) / 9.117, (240 - y) / 8.327, z];
function select() {
  const css = KIT.scenes.css; HSD.scene(css); HSD.setFog(false);
  HSD.draw(css.models.back, {f: KIT.t % 201});
  // the event's one-player screen, its door taken out
  HSD.draw(css.models.one, {f: 0, jf: {3: 20, 5: 20, 7: 20, 9: 20, 11: 20, 13: 20, 36: 3}, hide: ONLY_TOP});
  // the doors of the ports that are open (or closing); a free port shows nothing of one
  const jf = {}, df = {}, hide = new Set(DOORS), hd = new Set(), jt = {}, plate = [];
  range(0, 3).forEach(i => {
    const p = ports[i], col = p.kind === 0 || p.kind === 3 && p.was === 0 ? PAL[i] : 7, s = 0x3d + 6 * i, there = usable(i) && (p.kind < 2 || p.door >= 40);
    if (!there) { [0x29 + i, 0x2e + i, 0x33 + i, s, 0x75 - 5 + 5 * i, [0x85, 0x8d, 0x95, 0x9d][i], [0xa5, 0xa7, 0xa9, 0xab][i]].forEach(j => hide.add(j)); return; }
    { const w = L.left[i] - OLD[i], c = w - L.cut / 2, M = css.models.menu;
      [[0x29 + i, w], [0x2e + i, w], [0x33 + i, w], [s, c], [[0x85, 0x8d, 0x95, 0x9d][i], w], [[0xa5, 0xa7, 0xa9, 0xab][i], w]].forEach(([J, w]) => { jt[J] = [M[J].t[0] + w, null, null]; });
      plate[i] = w; }
    jf[[0x85, 0x8d, 0x95, 0x9d][i]] = p.door; jf[[0xa6, 0xa8, 0xaa, 0xac][i]] = p.kind === 0 ? 1 : 0;
    if (p.kind > 1 || p.door < 30) hide.add([0xa5, 0xa7, 0xa9, 0xab][i]);
    jf[0x29 + i] = col; df[(0x2e + i) + ",0"] = df[(0x2e + i) + ",1"] = col;
    if (p.pic >= 0) jf[0x33 + i] = jf[0x2e + i] = p.pic; else { hide.add(0x33 + i); hide.add(0x2e + i); }
    if (p.kind === 1 && p.door >= 30) { jf[s] = 50; jf[s + 4] = 50; hide.add(s + 3); } else hide.add(s);
  });
  range(0, 3).forEach(n => { if (!ports.some((p, i) => slot(i) === n && usable(i) && (p.kind < 2 || p.door >= 40))) hd.add("85," + n); });   // the name plates are one joint's four parts
  const m = narrow(css.models.menu);
  [134, 142, 150, 158].forEach(j => jt[j] = [null, null, .3]);   // the shutter's back half, in front of the door's glass as in the game
  ports.forEach((p, i) => { if (p.kind === 1) { const j = 0x41 + 6 * i; jt[j] = [LVS() * (p.level - 1), null, null]; jt[j - 2] = [LV0(), null, null]; m[j].d.forEach((d, k) => df[j + "," + k] = 50); jf[j] = p.level; } });
  ports.forEach((p, i) => { const t = m[0x33 + i].d[0].tex[0]; t.tra = [-(L.cut / 28.4) * (1 + (LOOK[p.pic] || 0)) * t.scl[0], t.tra[1], t.tra[2]]; });
  HSD.draw(m, {f: 0, jf, df, jt, hide: new Set([...hide, 0x55]), hd});
  // the name plates: one joint's four parts, each drawn at its own port
  const others = new Set(range(1, m.length - 1).filter(j => j !== 0x3c && j !== 0x55));
  range(0, 3).forEach(i => { if (hd.has("85," + i)) return; HSD.draw(m, {f: 0, df, hide: others, hd: new Set(range(0, 3).filter(n => n !== i).map(n => "85," + n)), jt: {0x55: [plate[i] || 0, null, null]}}); });
  buttons();
  ports.forEach((p, i) => {   // the coins that are down
    if (!open(p) || p.pic < 0 || hands.some(h => h.on && h.hold === i)) return;
    const q = spot(p.pic); if (!q) return; coin(p, COLX[q[0]] - 14 + 9 * i, ROWY[q[1]] - 12 + 5 * (i & 1));
  });
  signs();
  HSD.scene(css);
  hands.slice().reverse().forEach(h => {
    if (!h.on) return;
    if (h.hold >= 0) coin(ports[h.hold], h.x - 14, h.y - 14, 1.5);
    HSD.draw(hand(h.i), {f: h.hold >= 0 || h.slide ? 1 : h.r > 2 ? 0 : 2, t: at(h.x - 35, h.y - 5, 2 + h.i * .01)});
  });
  HSD.scene(KIT.camera); HSD.setFog(false);
}
// Import and Hazards, TM-CE's own: a flat dark panel (30, 40, 50; 95%), lighter under a hand
function buttons() {
  HSD.scene(KIT.camera); HSD.setFog(false);
  ["Import", hazards ? "Hazards: On" : "Hazards: Off"].forEach((s, n) => {
    const [x, y, w, h] = button(n), on = hands.some(q => q.on && q.r === 5 && q.b === n && Math.abs(q.x - x - 8) < w), c = on ? [70/255, 90/255, 110/255, .95] : [30/255, 40/255, 50/255, .95];
    KIT.rect(x - w, y - h, x + w, y + h, c);
    KIT.text(s, x - w + 4, y, {w: 2 * w - 8, align: 1, size: [n ? .56 : .66, .72]});
  });
  if (importing > 0) KIT.text("(opens its menu)", button(0)[0] - 60, button(0)[1] - 30, {w: 120, align: 1, size: [.42, .46], col: C.gold});
  HSD.scene(KIT.scenes.css);
}
const spot = pic => { for (let r = 0; r < 3; r++) for (let c = 0; c < 9; c++) if (ROWS[r][c].pic === pic) return [c, r]; };
function coin(p, x, y, z) { const i = p.kind === 1 ? 4 : p.i; HSD.draw(KIT.scenes.css.models.token, {f: i * 4, df: {"3,0": i * 40, "3,1": i * 40}, t: at(x, y, z || 1)}); }

// ---- Tournament mode's PRESS START where a port is free, in the port's colour: the word's red and its pulse (its material's
// colour, to 43% white and back every 10 frames) made with another colour, and a little of it in the turning burst
// The words change by turning over (10 frames, the new ones from the middle); the ring's own PRESS START fades for the others.
const GREY = [.74, .74, .78], signsOf = new Map(), TURN = 10, HOLD = {PRESS: 150, OTHER: 90};
function sign(i, word) {
  const key = i + word;
  if (!signsOf.has(key)) signsOf.set(key, KIT.scenes.tour4.models[8].map((j, n) => n < 3 ? j : Object.assign({}, j, {d: j.d.map(d => {
    const im = n === 3 ? word === "PRESS" ? null : "ring" : word === "PRESS" ? null : word, tex = im ? d.tex.map(t => Object.assign({}, t, {im: KIT.pictures[im]})) : d.tex;
    const c = word === "ADD" && n === 4 ? GREY : PORTC[i]; if (n === 3) return Object.assign({}, d, {tex, dif: [...c.map(v => 255 * (.72 + .28 * v)), 255]});
    const pulse = d.an.tr.find(q => q.t === 5).k;
    return Object.assign({}, d, {tex, an: Object.assign({}, d.an, {tr: [4, 5, 6].map((t, k) => ({t, k: pulse.map(q => [q[0], q[1], c[k] + (1 - c[k]) * (q[2] - .3) / .7, 0])}))})});
  })})));
  return signsOf.get(key);
}
const over = i => hands[0].on && !win.on && hands[0].r === 3 && hands[0].c === i;
// what a free port's sign offers besides PRESS START: pointed at, and in its idle turn
const offer = () => net.on ? E().cpu ? "BOTH" : "INVITE" : E().cpu ? "ADD" : null, idle = () => net.on ? "INVITE" : E().cpu ? "ADD" : null;
function turns() {   // every free port together, so the signs change as one
  const c = clock++ % (HOLD.PRESS + HOLD.OTHER);
  ports.forEach((p, i) => {
    if (p.kind !== 3 || !p.sign) { p.word = p.next = "PRESS"; p.turn = 0; return; }
    const want = over(i) && offer() || (c >= HOLD.PRESS && idle()) || "PRESS";
    if (p.turn) { if (++p.turn === TURN / 2 + 1) { p.from = p.word; p.word = p.next; } if (p.turn > TURN) p.turn = 0; }
    else if (want !== p.word) { p.next = want; p.turn = 1; }
  });
}
function signs() {
  HSD.scene(KIT.camera); HSD.setFog(false);
  ports.forEach((p, i) => {
    if (!usable(i) || p.sign <= 0) return;
    const lit = 1 + p.glow * .3, k = p.turn ? Math.max(.02, Math.abs(Math.cos(Math.PI * p.turn / TURN))) : 1, o = {f: KIT.t % 600, t: [KIT.x(cx(i)), KIT.y(SIGN) + 11, .2], tint: [lit, lit, lit, 1]};
    const was = p.turn > TURN / 2 ? p.from : p.word, to = p.turn && p.turn <= TURN / 2 ? p.next : p.word, u = p.turn / TURN, press = p.turn ? (was === "PRESS" ? 1 - u : 0) + (to === "PRESS" ? u : 0) : p.word === "PRESS" ? 1 : 0;
    // the ring without its words, and the ring's words fading over it
    HSD.draw(sign(i, "ADD"), Object.assign({}, o, {hide: new Set([1, 4]), tint: [lit, lit, lit, 1 - press]}));
    HSD.draw(sign(i, "PRESS"), Object.assign({}, o, {hide: new Set([1, 4]), tint: [lit, lit, lit, press]}));
    HSD.draw(sign(i, p.word), Object.assign({}, o, {hide: new Set([1, 3]), js: {4: [null, k, null]}}));
  });
}
function doorsText() {
  ports.forEach((p, i) => {
    const W = U * (width() - 3.9), X = cx(i) - W / 2, mid = (s, y, size, col) => KIT.text(s, cx(i) - U * width() / 2 + 4, y, {w: U * width() - 8, align: 1, size, col});
    if (open(p) && p.door >= 24 && p.door <= 30 && (p.tag || p.who)) KIT.text(p.tag || p.who, X, 403, {w: W, align: 1, size: [.6, .62]});
    if (p.kind === 2) {   // asked: who, and that they haven't answered yet
      const a = clamp(p.wait / 10), t = KIT.character("s", p.ask.pic, 0);
      if (t >= 0) KIT.picture(t, cx(i) - 18, 288, cx(i) + 18, 324, {col: [1, 1, 1, a]});
      mid(p.ask.name, 340, [.62, .66], [1, 1, 1, a]); mid("Invited" + ".".repeat(1 + (KIT.t / 20 | 0) % 3), 362, [.46, .5], [C.gold[0], C.gold[1], C.gold[2], a]);
      if (hands[0].r === 3 && hands[0].c === i && !win.on) mid("A - Cancel", 421, [.42, .46], C.gold);
    } else if (p.kind === 3 && p.note > 0) mid(p.noteText, 421, [.42, .46], RED);
  });
}

// ---- who to add: the lobby's players, and the CPU where the event takes one
const options = () => [...(net.on ? LOBBY.filter(q => !ports.some(p => p.ask === q)) : []), ...(E().cpu ? [{cpu: true, name: "CPU", where: ""}] : [])];
function box() { const h = 34 + win.list.length * 25, w = 226, x = Math.max(34, Math.min(606 - w, cx(win.p) - w / 2)); return [x, 352 - h / 2, x + w, 352 + h / 2]; }
function window_() {
  if (win.u <= 0) return;
  const l = cx(win.p) - U * width() / 2 - 8, r = cx(win.p) + U * width() / 2 + 4, dim = [0, 0, 0, .6 * clamp(win.u / 9)], b = box();
  [[0, 0, 640, 256], [0, 256, l, 452], [r, 256, 640, 452], [0, 452, 640, 480]].forEach(q => KIT.rect(...q, dim));
  HSD.scene(KIT.camera);
  const h = (b[3] - b[1]) / 2 * Math.min(1, win.u / 9), m = (b[1] + b[3]) / 2; if (h > 4) KIT.rect(b[0] + 3, m - h + 3, b[2] - 3, m + h - 3, [.04, .04, .05, 1]);
  if (!KIT.window(...b, "PORT " + (win.p + 1), win.u, net.on ? "Your lobby" : "")) return;
  win.list.forEach((q, i) => {
    const y = b[1] + 39 + i * 25, on = win.sel === i; KIT.plate(b[0] + 6, y, b[2] - b[0] - 14, on, {scale: .66});
    const t = q.cpu ? -1 : KIT.character("s", q.pic, 0); if (t >= 0) KIT.picture(t, b[0] + 18, y - 10, b[0] + 38, y + 10, {z: .2});
    KIT.text(q.name, b[0] + (q.cpu ? 20 : 43), y, {w: 78, size: [.52, .56], col: on ? C.white : SOFT});
    KIT.text(q.where, b[2] - 118, y, {w: 84, align: 2, size: [.38, .42], col: q.where === "In a match" ? C.gold : SOFT});
  });
}

// ---- START: the prompt is gone and the door there on the same frame, opening (30 frames, sound 0xB9), the hand and coin on it, as
// in Akaneia's All-Star (CSS_PlayerManager, CSS_PlayerCreate, CSS_DoorUpdate). Leaving shuts it (sound 0xBA), and it is gone
function join(i, kind, o) { Object.assign(ports[i], {kind, sign: 0, door: 0, who: null, pic: -1, tag: "", was: null}, o); }
function leave(i) { const p = ports[i], h = hands[i]; p.was = p.kind; p.kind = 3; p.door = 40; p.who = null; p.ask = null; if (h.on && i) h.on = false; hands.forEach(q => { if (q.hold === i) q.hold = -1; }); }
function pick(i, pic) { ports[i].pic = pic; const q = spot(pic); ports[i].who = ROWS[q[1]][q[0]].name; }
const isReady = () => ports.every((p, i) => !open(p) || p.pic >= 0 && p.door === 30 && !hands.some(h => h.on && h.hold === i)) && !win.on && win.u === 0;
const near = (l, x) => l.reduce((b, v, i) => Math.abs(v - x) < Math.abs(l[b] - x) ? i : b, 0);
const above = c => Math.max(1, Math.min(7, near(COLX, cx(c)))), under = c => near(range(0, E().max - 1).map(cx), COLX[c]);
function move(h, b) {
  if (h.slide) { const p = ports[h.c]; if (b === "left") p.level = Math.max(1, p.level - 1); if (b === "right") p.level = Math.min(9, p.level + 1); return; }
  const dx = b === "right" ? 1 : b === "left" ? -1 : 0, mid = L.cut > 0;
  if (h.r === 5) {   // on Import or Hazards
    if (mid) { if (dx) { h.r = 3; h.c = dx > 0 ? 2 : 1; } else if (b === "down") h.b = 1; else if (h.b) h.b = 0; else { h.r = 2; h.c = 4; } }
    else if (b === "up") { h.r = 1; h.c = h.b ? 8 : 0; } else if (b === "down") { h.r = 3; h.c = h.b ? 3 : 0; } else if (dx === (h.b ? -1 : 1)) { h.r = 2; h.c = h.b ? 7 : 1; }
    return;
  }
  if (mid && dx && h.r > 2 && (h.c === 1 && dx > 0 || h.c === 2 && dx < 0)) { h.b = h.r === 4 ? 1 : 0; h.r = 5; return; }
  if (mid && b === "down" && h.r === 2 && h.c === 4) { h.r = 5; h.b = 0; return; }
  if (!mid && h.r === 2 && (h.c === 1 && dx < 0 || h.c === 7 && dx > 0)) { h.b = dx > 0 ? 1 : 0; h.r = 5; return; }
  if (h.r > 2) {
    if (dx) { h.c = (h.c + dx + E().max) % E().max; h.r = 3; }
    else if (b === "down") { if (ports[h.c].kind === 1) h.r = 4; }
    else if (h.r === 4) h.r = 3; else { h.r = 2; h.c = above(h.c); }
    return;
  }
  if (dx) { do h.c = (h.c + dx + 9) % 9; while (ROWS[h.r][h.c].pic < 0); }
  else if (b === "up") h.r = Math.max(0, h.r - 1);
  else if (h.r < 2) { h.r++; h.c = h.r === 2 ? Math.max(1, Math.min(7, h.c)) : h.c; }
  else { h.r = 3; h.c = under(h.c); }
}
function addCpu(i) { join(i, 1); const h = hands[0]; if (h.hold < 0) { h.hold = i; h.r = 2; h.c = above(i); } else ports[i].soon = 34; }
function press(b, who) {
  const i = who - 1, h = hands[i]; if (!h || start) return;
  if (win.on) {
    if (i) { if (b === "start") sit(i); return; } if (win.u < 9) return;
    const n = win.list.length;
    if (b === "down" || b === "up") win.sel = (win.sel + (b === "down" ? 1 : n - 1)) % n;
    else if (b === "b") win.on = false;
    else if (b === "a" || b === "start") { const q = win.list[win.sel]; win.on = false; if (q.cpu) addCpu(win.p); else Object.assign(ports[win.p], {kind: 2, ask: q, wait: 0, sign: 0, note: 0}); }
    return;
  }
  if (!h.on) { if (b === "start") sit(i); return; }
  if (["up", "down", "left", "right"].includes(b)) return move(h, b);
  if (b === "start") { if (isReady()) start = 1; return; }
  if (b === "a") {
    if (h.r === 5) { if (h.b) hazards = !hazards; else importing = 90; return; }
    if (h.r < 3) {
      const pic = ROWS[h.r][h.c].pic;
      if (h.hold >= 0) { pick(h.hold, pic); h.hold = -1; }
      else { const q = ports.findIndex((p, n) => p.pic === pic && (n === i || p.kind === 1 && i === 0)); if (q >= 0) h.hold = q; }
      return;
    }
    const p = ports[h.c];
    if (h.hold >= 0) return;   // the coin first
    if (h.r === 4) { h.slide = !h.slide; return; }
    if (p.kind === 1) leave(h.c);
    else if (p.kind === 0) { if (h.c === i && i > 0) leave(i); }
    else if (p.kind === 2) { if (i === 0) { p.kind = 3; p.ask = null; } }
    else if (i === 0 && p.sign >= 1) { win.list = options(); if (win.list.length === 1 && win.list[0].cpu) addCpu(h.c); else if (win.list.length) Object.assign(win, {on: true, p: h.c, sel: 0}); }
  } else if (b === "b") {
    if (h.slide) h.slide = false;
    else if (h.hold < 0) { h.hold = i; ports[i].pic = -1; ports[i].who = null; }
    else if (i > 0) leave(i);
  }
}
// START on a free port, or on one a CPU has: the player takes it, and the door opens again in their colour
function sit(i) { const p = ports[i]; if (!usable(i) || !(p.kind === 3 && p.sign || p.kind === 1 && p.door === 30)) return;
  if (p.kind === 1) { win.on = false; hands.forEach(h => { if (h.hold === i) h.hold = -1; if (h.c === i && h.r === 4) { h.r = 3; h.slide = false; } }); p.soon = 0; }
  join(i, 0, {tag: net.on ? "Guest " + i : ""}); Object.assign(hands[i], {on: true, hold: i, r: 3, c: i, slide: false}); place(hands[i]); }
return {
  reset, LOOK, layout(v) { L = LAYOUTS[v]; reset(); }, show(v) { v.forEach(([kind, pic, level], i) => { join(i, kind); ports[i].door = 30; if (pic >= 0) pick(i, pic); ports[i].level = level || 3; Object.assign(hands[i], {on: i === 0, hold: -1}); }); }, ports: () => ports, hands, net, EVENTS, win, press, event: () => ev,
  setEvent(i) { ev = i; reset(); }, setNet(v) { net.on = v; reset(); },
  tick() {
    win.u = Math.max(0, Math.min(15, win.u + (win.on ? 1 : -1)));
    hands.forEach(h => {
      const t = target(h); h.x += (t[0] - h.x) * .3; h.y += (t[1] - h.y) * .3;
    });
    ports.forEach((p, i) => {
      if (p.note > 0) p.note--;
      if (p.kind < 2) { if (p.door < 30) p.door++; }
      else if (p.door >= 40) { if (++p.door >= 70) { p.door = 0; p.pic = -1; p.was = null; } }
      p.sign = p.kind === 3 && p.door === 0 ? 1 : 0;
      p.glow += ((p.kind === 3 && over(i) && offer() ? .5 + .5 * Math.sin(KIT.t / 8) : 0) - p.glow) * .25;
      if (p.soon && --p.soon === 0) pick(i, [9, 2, 19, 12][i]);
      if (p.theirs && --p.theirs === 0) pick(i, p.ask.pic);
      if (p.kind === 2 && ++p.wait > 170) {
        if (p.ask.name === "Sam") { Object.assign(p, {kind: 3, note: 150, noteText: "Sam said no", ask: null}); }
        else { const ask = p.ask; join(i, 0, {tag: ask.name}); p.ask = ask; p.theirs = 70; }
      }
    });
    turns(); if (importing > 0) importing--;
    ready = isReady() ? ready + 1 : 0;
    if (start && ++start > 170) { start = 0; reset(); }
  },
  draw() {
    select();
    KIT.text(E().name, 238, 54, {w: 226, align: 1, size: [.8, .8]});
    KIT.text("TM-CE v1.4 d4", 500, 452, {w: 116, align: 2, size: [.46, .5]});
    doorsText();
    if (ready && !start) { HSD.scene(KIT.scenes.css); HSD.draw(KIT.scenes.css.models.ready, {f: ready < 10 ? ready : 10 + (ready - 10) % 90}); HSD.scene(KIT.camera); }
    window_();
    if (start) { const n = ports.filter(open).length; KIT.rect(0, 0, 640, 480, [0, 0, 0, clamp(start / 20)]); if (start > 24) KIT.text(E().name + " starts with " + n + (n > 1 ? " players." : " player."), 60, 240, {w: 520, align: 1, size: [.7, .75]}); }
  },
  init() { reset(); },
};
})();
MOCKUP.init();
