// SPDX-License-Identifier: GPL-3.0-only (the digital Phob part; the rest is GPL-2.0-or-later)
// Options > Controllers: Melee's Rumble moved into a list of five, beside our controller settings.
// Ports: what is plugged into each of the four sockets. Mapping: the controller itself, a button at a time.
// Phob: PhobGCC's stick and trigger settings for any controller, and its calibration on screen.
// Rumble: Melee's own page, as it is. Shortcuts: buttons pressed together that open the menu or mark a clip.
"use strict";
const MOCKUP = (() => {
const M = "menu";
let T = 0;
const loop = (t, a, b, l) => t <= b - a ? a + t : l + (t - (b - a)) % (b - l);   // AnimLoopSettings: start, end, loop
const lerp = (a, b, k) => a + (b - a) * k, clamp = (v, a, b) => Math.max(a, Math.min(b, v)), { PI, sin, cos, min, max, round, floor, ceil, abs } = Math;

// ---- Melee's own movements: joints' keyframes on the disc (MnMaAll), each brought to 0..1. f: frames since it began
const key = (model, j, t) => { const id = model + j + "." + t; return key[id] = key[id] || KIT.scenes[M].models["MenMain" + model + "_Top"][j].an.tr.find(q => q.t === t).k; };
const play = (model, j, t, f, a, b) => { const v = (HSD.ev(key(model, j, t), f) - a) / (b - a); return abs(v) < 1e-3 ? 0 : abs(v - 1) < 1e-3 ? 1 : v; };   // the ends exactly
const RY = 2, RZ = 3, TX = 5, TY = 6, SX = 8, SY = 9;
const MO = {
  rise: f => play("ConVi", 4, TY, 5 + clamp(f, 0, 5), .9, 12.3),   // Rumble's posts coming up: 5 frames, straight
  slide: f => play("ConDl", 1, TX, clamp(f, 0, 9), 30.4, 0),   // Erase Data's rows coming in: 9 frames, soft at both ends
  leave: f => play("ConDl", 1, TX, 20 + clamp(f, 0, 6), 0, 30.4),   // and going: 6
  grow: f => play("ConDf", 6, SX, 12 + clamp(f, 0, 3), 0, 1),   // Deflicker's cube coming out of its stand: 3 frames, and it turns to its angle in the same 3
  face: f => play("ConDf", 6, RY, 12 + clamp(f, 0, 3), 0, -.61084),
  turn: f => play("ConRl", 2, RY, 30 + clamp(f, 0, 10), 1.309, 0),   // the rules' dial, from one place to the next: 10 frames, soft
  over: f => play("ConTop", 3, RZ, 340 + clamp(f, 0, 15), 0, 3.141),   // the main menu's half turn: 15
  bump: f => HSD.ev(key("ConTs", 13, SX), clamp(f, 0, 10)) / 1.2,   // Sound Test: up in 5, under in 3, back in 2
  push: f => f < 0 || f > 6 ? 0 : 1 - play("ConSo", 12, TX, f < 3 ? 3 - f : f - 3, -1.4, 1.4) ,   // Sound's arrow: out in 3 frames, back in 3
  shiver: f => f < 0 || f > 13 ? 0 : HSD.ev(key("CtlVi", 1, TY), f),   // Rumble's controller: a shake each frame, 13 frames
  pulse: f => HSD.ev(key("CursorRl", 16, SX), f % 100),   // the rules' cursor: 1 to 1.03 and back in 20
  flash: f => HSD.ev(key("Cursor", 9, SY), clamp(f, 0, 10)) / 1.176,   // the chosen row's flash, closing in 10
  cross: f => HSD.ev(key("ConSn", 3, TX), f % 100) / 8.3,   // Snapshots' runner: still 10, across in 30, still 20, back in 30, still 10
  spark: f => { const v = HSD.ev(key("ConTop", 28, SY), 5 + f % 50) / .88; return clamp(v, 0, 1); },   // up in 5, gone in 5, then nothing until frame 50
  mark: f => HSD.ev(key("ConSo", 9, RZ), f % 200),   // a round mark: a turn in 200 frames
  slow: f => HSD.ev(key("Panel", 25, RZ), f % 800),   // the panel's ring: a turn in 800
  cube: f => HSD.ev(key("ConDf", 6, RY), 50 + f % 300) + .61084, tumble: f => HSD.ev(key("ConDf", 7, 1), 50 + f % 300),   // the cube: a turn in 300, on two axes
};
// a thing that moves to a new place: from where it stands, on one of the curves
const moves = {}, move = (id, to, frames, curve) => { const m = moves[id]; if (!m) { moves[id] = {a: to, b: to, at: T - 99, v: to}; return to; } if (abs(m.b - to) > 1e-6) { m.a = m.v; m.b = to; m.at = T; } const f = T - m.at; m.v = f >= frames ? m.b : lerp(m.a, m.b, curve(f)); return m.v; };

// ---- digital Phob: PhobGCC's own processing, as Melee Unlocked carries it (port/runtime/host/phob.cpp), for the pages to run on.
// Ported from PhobGCC (https://github.com/PhobGCC/PhobGCC-SW, GPL-3.0) by Phobos132, FrostSSBM, CarVac, NiceMitch and the PhobGCC contributors.
// This part, and so this file, is GPL-3.0-only. The steps are the firmware's own (0.31: calibrationAdvance, calibrationUndo, adjustNotch, legalizeNotch). Checked against the C++: the same calibration and the same filtered stick, number for number
const PH = (() => {
  const N = 16, ANG = .4886921906, ORDER = [0, 1, 8, 9, 16, 17, 24, 25, 4, 5, 12, 13, 20, 21, 28, 29, 2, 3, 6, 7, 10, 11, 14, 15, 18, 19, 22, 23, 26, 27, 30, 31], ADJ = [2, 6, 10, 14, 1, 3, 5, 7, 9, 11, 13, 15];
  const def = i => PI * i / 8, kind = i => i % 4 === 0 ? 3 : i % 2 === 0 ? 2 : 1;   // 3 a cardinal, 2 a diagonal, 1 a notch a modder added, 0 one that is not there
  const lin = (p, c) => c[0] * p * p * p + c[1] * p * p + c[2] * p + c[3];
  const rim = a => [100 * Math.atan2(sin(ANG) * cos(a), cos(ANG)) / ANG, 100 * Math.atan2(sin(ANG) * sin(a), cos(ANG)) / ANG];
  const onSphere = (x, y) => { const a = Math.atan2(cos(x * ANG / 100) * sin(y * ANG / 100), sin(x * ANG / 100) * cos(y * ANG / 100)); return a < 0 ? a + 2 * PI : a; };
  const away = v => v < 0 ? -Math.round(-v) : Math.round(v);   // C's round
  function clean(cx, cy, angles) {
    const X = [0], Y = [0], nx = [0], ny = [0], st = []; for (let i = 0; i < N; i++) { X[0] += cx[2 * i]; Y[0] += cy[2 * i]; X.push(cx[2 * i + 1]); Y.push(cy[2 * i + 1]); const [a, b] = rim(angles[i]); nx.push(away(a)); ny.push(away(b)); }
    const out = c => { let s0 = 0, s1 = 0, l1 = 0, l0 = 0; for (let i = 0; i < N; i++) { const v = c[2 * i]; if (v < c[s0]) { s1 = s0; s0 = 2 * i; } else if (v < c[s1]) s1 = 2 * i; if (v > c[l0]) { l1 = l0; l0 = 2 * i; } else if (v > c[l1]) l1 = 2 * i; } return c[s0] + c[s1] + c[l1] + c[l0]; };   // the two highest and lowest rests are left out
    X[0] = (X[0] - out(cx)) / (N - 4); Y[0] = (Y[0] - out(cy)) / (N - 4);
    for (let i = 0; i < N; i++) { st[i] = kind(i); if (Math.hypot(X[i + 1] - X[0], Y[i + 1] - Y[0]) < .02 && i % 2) { const p = (i - 1 + N) % N + 1, n = (i + 1) % N + 1; for (const a of [X, Y, nx, ny]) a[i + 1] = (a[p] + a[n]) / 2; st[i] = 0; } }
    return {X, Y, nx, ny, st};
  }
  function fit(px, py) {   // least squares, third order
    const a = []; for (let r = 0; r < 4; r++) { a.push([]); for (let c = 0; c < 4; c++) a[r][c] = px.reduce((s, x) => s + x ** (3 - r) * x ** (3 - c), 0); a[r][4] = px.reduce((s, x, i) => s + x ** (3 - r) * py[i], 0); }
    for (let c = 0; c < 4; c++) { let p = c; for (let r = c + 1; r < 4; r++) if (abs(a[r][c]) > abs(a[p][c])) p = r; [a[c], a[p]] = [a[p], a[c]]; if (!a[c][c]) return [0, 0, 0, 0]; for (let r = 0; r < 4; r++) if (r !== c) { const f = a[r][c] / a[c][c]; for (let k = c; k < 5; k++) a[r][k] -= f * a[c][k]; } } return a.map((r, i) => r[4] / r[i]);
  }
  function linearize(X, Y) {
    const o = [27.5, 53.2537879754, 127.5, 201.7462120246, 227.5], fx = [X[9], (X[7] + X[11]) / 2, X[0], (X[3] + X[15]) / 2, X[1]], fy = [Y[13], (Y[11] + Y[15]) / 2, Y[0], (Y[7] + Y[3]) / 2, Y[5]], cx = fit(fx, o), cy = fit(fy, o);
    cx[3] -= lin(X[0], cx); cy[3] -= lin(Y[0], cy); return {cx, cy, X: X.map(v => lin(v, cx)), Y: Y.map(v => lin(v, cy))};
  }
  function sectors(X, Y, nx, ny) {   // between each pair of notches a map of its own
    const affine = [], bound = []; for (let i = 1; i <= N; i++) { const j = i === N ? 1 : i + 1, a = X[i] - X[0], b = X[j] - X[0], c = Y[i] - Y[0], d = Y[j] - Y[0], D = a * d - b * c, u = nx[i] - nx[0], v = nx[j] - nx[0], w = ny[i] - ny[0], z = ny[j] - ny[0];
      affine.push([(u * d - v * c) / D, (v * a - u * b) / D, (w * d - z * c) / D, (z * a - w * b) / D]); let q = Math.atan2(c, a); if (i > 1 && q < bound[0]) q += 2 * PI; bound.push(q); } return {affine, bound};
  }
  function params(px, py, angles) { const c = clean(px, py, angles), l = linearize(c.X, c.Y); return Object.assign({cx: l.cx, cy: l.cy, st: c.st}, sectors(l.X, l.Y, c.nx, c.ny)); }
  function remap(x, y, p, scale, snap) {   // snap: undefined while calibrating
    let a = Math.atan2(y, x), r = N - 1; if (a < p.bound[0]) a += 2 * PI; for (let i = 1; i < N; i++) if (a < p.bound[i]) { r = i - 1; break; } const m = p.affine[r]; let X = (m[0] * x + m[1] * y) * scale / 100, Y = (m[2] * x + m[3] * y) * scale / 100; if (snap === undefined) return [X, Y];
    if (snap > 0) { if (abs(X) < snap + .5 && abs(Y) >= 79.5) X = 0; if (abs(Y) < snap + .5 && abs(X) >= 79.5) Y = 0; } else if (snap < 0) { const z = snap === -2 ? 6.5 : .5, q = snap === -2 ? 7 : 1; if (abs(X) < z && abs(Y) >= 79.5) X = X >= 0 ? q : -q; if (abs(Y) < z && abs(X) >= 79.5) Y = Y >= 0 ? q : -q; }
    return abs(X) < 3 && abs(Y) < 3 ? [0, 0] : [X, Y];
  }
  // how far a notch may be turned: the ruleset's limits, a diagonal 30% wider or 23.1% narrower, an added notch double or half
  function range(i, meas, ang) {
    const diag = i % 4 === 2, k = diag ? 2 : 1, pr = (i - k + N) % N, nt = (i + k) % N, pa = ang[pr], pm = meas[pr], me = meas[i]; let na = ang[nt], nm = meas[nt]; if (na < pa) na += 2 * PI; if (nm < me) nm += 2 * PI; const cmp = diag ? .769 : .5, str = diag ? 1.3 : 2;
    let lo = na - str * (nm - me), hi = pa + str * (me - pm); const t = .15 / .975, z = .2875 / .95, plus = .325 / .9375; if (pr % 4 === 0 && !diag && me - pm > t && me - pm < z) hi = pa + max(str * (me - pm), plus); if (nt % 4 === 0 && !diag && nm - me > t && nm - me < z) lo = na - max(str * (nm - me), plus);
    lo = max(pa + cmp * (me - pm), lo); hi = min(na - cmp * (nm - me), hi); if (hi < lo) hi += 2 * PI; return [lo, hi];
  }
  const legal = (step, meas, ang) => { for (let s = step; s < 44; s++) { const i = ADJ[s - 32], [lo, hi] = range(i, meas, ang); ang[i] = min(max(ang[i], lo), hi); } };
  function apply(c) {
    c.ang = c.saved.slice(); const D = [...Array(N)].map((_, i) => def(i)), sx = c.x.map((v, i) => (i + 1) % 4 ? v : c.x[0]), sy = c.y.map((v, i) => (i + 1) % 4 ? v : c.y[0]), p = params(sx, sy, D), q = clean(c.x, c.y, D);
    c.meas = D.map((d, i) => i % 2 ? onSphere(...remap(lin(q.X[i + 1], p.cx), lin(q.Y[i + 1], p.cy), p, c.scale)) : d); const st = clean(c.x, c.y, c.meas).st; for (let i = 0; i < N; i++) if (!st[i]) c.ang[i] = c.meas[i]; c.p = params(c.x, c.y, c.ang); c.st = c.p.st;
  }
  const none = c => c.step >= 32 && c.step < 44 && !c.st[ADJ[c.step - 32]];
  const begin = (saved, scale) => ({step: 0, x: Array(32).fill(0), y: Array(32).fill(0), saved: saved ? saved.ang.slice() : [...Array(N)].map((_, i) => def(i)), ang: null, meas: [...Array(N)].map((_, i) => def(i)), st: [...Array(N)].map((_, i) => kind(i)), p: saved ? params(saved.x, saved.y, saved.ang) : null, scale});
  function fix(saved, scale) { const c = begin(saved, scale); c.x = saved.x.slice(); c.y = saved.y.slice(); c.step = 32; apply(c); return c; }
  function advance(c, x, y) {   // true when it is finished
    if (c.step < 32) { c.x[ORDER[c.step]] = x; c.y[ORDER[c.step]] = y; } c.step++; if (c.step === 32) { if (!c.ang) c.ang = c.saved.slice(); legal(32, c.meas, c.ang); apply(c); } while (none(c)) { legal(c.step, c.meas, c.ang); c.step++; } if (c.step >= 44) { c.p = params(c.x, c.y, c.ang); return true; } return false;
  }
  function back(c) { if (c.step < 32) { if (c.step) c.step = c.step % 2 ? max(c.step - 3, 0) : c.step - 2; } else if (c.step > 32) c.step--; while (none(c)) c.step--; }
  function turn(c, d, reset) { const i = ADJ[c.step - 32]; if (reset) c.ang[i] = c.meas[i]; else c.ang[i] += d * 1000 / 60 * .000075; legal(c.step, c.meas, c.ang); c.p = params(c.x, c.y, c.ang); }
  // the filters, a step a millisecond. s: snap, wave, smooth, each [x, y]
  // the filters, a step a millisecond. s: snap, wave, smooth, each [x, y]
  const F = 1 / 1.2, VT = (1 / F) ** 2, AT = (1 / (3 * F)) ** 2, smoothing = v => (1 - (v <= 8 ? v / 10 : v / 100 + .72)) ** 1.2, damp = v => v >= 0 ? .125 * 2 ** ((v - 4) / 3) * 1.2 : 1 - .25 * 2 ** ((v + 4) / 3), shape = v => (v = abs(v), !v ? 0 : v <= 5 ? 1 / (440 - 40 * v) : v <= 15 ? 1 / (340 - 20 * v) : 1 / (100 - 4 * v));
  const rest = () => ({p: [0, 0], v: [0, 0], f: [0, 0], vf: [0, 0], w: [0, 0], wv: [0, 0], wo: [0, 0], s: [0, 0]});
  function filter(st, z, s, cstick) {   // the C-stick has no smart snapback
    const d2 = min(1e4, z[0] * z[0] + z[1] * z[1]) / 1e4, d6 = d2 ** 3, wx = shape(s.wave[0]), out = [0, 1].map(k => {
      let pos = z[k]; if (!cstick) { const op = st.p[k], of = st.f[k], ov = st.v[k], v = z[k] - op, vs = .5 * (v + ov), acc = v - ov, sn = s.snap[k], D = damp(sn), w1 = max(1 - min(1, vs * vs * VT + acc * acc * AT), d6); let f = z[k];
        if (sn > 0) { st.vf[k] = d2 * v + (1 - .1 * F) * (1 - d2) * st.vf[k] + .01 * F * (op - of); f = w1 * z[k] + (1 - w1) * (of + (1 - D) * st.vf[k]); } else if (sn < 0) f = w1 * z[k] + (1 - w1) * (of * D + z[k] * (1 - D)); st.p[k] = z[k]; st.v[k] = v; st.f[k] = pos = f; }
      const q = shape(s.wave[k]), hi = s.wave[k] < 0 ? 3 : 0, v = pos - st.w[k], vs = .5 * (v + st.wv[k]), acc = v - st.wv[k], o = min(1, vs * vs * VT * q + hi * acc * acc * AT * (cstick || !k ? q : wx)), r = st.wo[k] * o + pos * (1 - o); st.w[k] = pos; st.wv[k] = v; st.wo[k] = r;
      const g = smoothing(s.smooth[k]); return st.s[k] = g * r + (1 - g) * st.s[k]; }); return out;
  }
  return {ORDER, ADJ, rim, kind, lin, params, remap, range, begin, fix, advance, back, turn, rest, filter};
})();


// ---- what can be plugged in: settings.ini's port1 to port4 (app/controls.cpp: None, Keyboard, then four each of five kinds)
const KINDS = ["none", "keyboard", "gc", "xbox", "ps", "switch", "box"], LAMP = ["NONE", "KEYBOARD", "GC PAD", "XBOX PAD", "PS PAD", "SWITCH", "BOX"], NAME = ["Nothing", "Keyboard", "GameCube controller", "Xbox controller", "PlayStation controller", "Switch controller", "Box controller"];
const numbered = k => k > 1, lampOf = d => LAMP[d.k] + (numbered(d.k) ? " " + (d.i + 1) : ""), same = (a, b) => a.k === b.k && (!numbered(a.k) || a.i === b.i);
const HERE = [{k: 2, i: 0}, {k: 2, i: 1}, {k: 1, i: 0}, {k: 3, i: 0}, {k: 6, i: 0}], OUT = [{k: 4, i: 0}], here = d => HERE.some(q => same(q, d));   // plugged in, in the order they came (in this mockup), and one that is not
const PORTC = [[1, .4, .4], [.55, .6, 1], [1, .8, .2], [.2, .8, .4]];   // the ports' colours on Melee's Rumble page (MenMainCtlVi joint 1, frames 0 to 3)
// what the game asks for (BindAction, in the Controls page's order), with each device's defaults and the names it gives its buttons
const ACTS = {A: "A", B: "B", X: "X", Y: "Y", Z: "Z", Start: "START", L: "L CLICK", R: "R CLICK", LA: "L LIGHT", RA: "R LIGHT", DU: "D UP", DD: "D DOWN", DL: "D LEFT", DR: "D RIGHT",
  SU: "UP", SD: "DOWN", SL: "LEFT", SR: "RIGHT", CU: "C UP", CD: "C DOWN", CL: "C LEFT", CR: "C RIGHT", StickMod: "MODIFIER", ModX: "MOD X", ModY: "MOD Y", Light: "LIGHT", Mid: "MID"};
const DPAD = {DU: "D-UP", DD: "D-DOWN", DL: "D-LEFT", DR: "D-RIGHT"};
const STICKS = {SU: "LS UP", SD: "LS DOWN", SL: "LS LEFT", SR: "LS RIGHT", CU: "RS UP", CD: "RS DOWN", CL: "RS LEFT", CR: "RS RIGHT"};   // each direction of a stick is an input of its own, as in Dolphin
const DEFAULTS = {
  // the keyboard as a box: b0xx-ahk's layout (MIT, github.com/agirardeau/b0xx-ahk), each key about where that button is under the fingers
  keyboard: {A: "M", B: "O", X: "P", Y: "0", Z: "[", Start: "7", L: "Q", R: "9", DU: "UP", DD: "DOWN", DL: "LEFT", DR: "RIGHT", CU: "K", CD: "SPACE", CL: "N", CR: ",", SU: "]", SD: "3", SL: "2", SR: "4", ModX: "V", ModY: "B", Light: "-", Mid: "="},
  gc: {A: "A", B: "B", X: "X", Y: "Y", Z: "Z", Start: "START", L: "L", R: "R", LA: "L", RA: "R", ...DPAD}, xbox: {A: "A", B: "B", X: "X", Y: "Y", Z: "RB", Start: "START", L: "LT", R: "RT", LA: "LT", RA: "RT", ...DPAD, ...STICKS},
  ps: {A: "CROSS", B: "SQUARE", X: "CIRCLE", Y: "TRIANGLE", Z: "R1", Start: "OPTIONS", L: "L2", R: "R2", LA: "L2", RA: "R2", ...DPAD, ...STICKS}, switch: {A: "B", B: "A", X: "X", Y: "Y", Z: "ZR", Start: "PLUS", L: "L", R: "R", ...DPAD, ...STICKS},
  box: {B: "BUTTON 1", A: "BUTTON 2", X: "BUTTON 3", Y: "BUTTON 4", L: "BUTTON 5", R: "BUTTON 6", Z: "BUTTON 8", Start: "BUTTON 10", DU: "HAT UP", DD: "HAT DOWN", DL: "HAT LEFT", DR: "HAT RIGHT"},
};
const TABLES = {}, devKey = d => KINDS[d.k] + (numbered(d.k) ? d.i : ""), table = d => TABLES[devKey(d)] = TABLES[devKey(d)] || Object.assign({}, DEFAULTS[KINDS[d.k]] || {});
// from a pressed button (this page's names) to the device's own name for it
const RAW = {gc: {a: "A", b: "B", x: "X", y: "Y", z: "Z", l: "L", r: "R", start: "START"}, xbox: {a: "A", b: "B", x: "X", y: "Y", z: "RB", l: "LT", r: "RT", start: "START", lb: "LB", ls: "LS IN", rs: "RS IN"}, ps: {a: "CROSS", b: "SQUARE", x: "CIRCLE", y: "TRIANGLE", z: "R1", l: "L2", r: "R2", start: "OPTIONS", lb: "L1", ls: "L3", rs: "R3"},
  switch: {a: "B", b: "A", x: "X", y: "Y", z: "ZR", l: "L", r: "R", start: "PLUS", lb: "ZL", ls: "LS IN", rs: "RS IN"}, box: {b: "BUTTON 1", a: "BUTTON 2", x: "BUTTON 3", y: "BUTTON 4", l: "BUTTON 5", r: "BUTTON 6", z: "BUTTON 8", start: "BUTTON 10"}};
// ---- the controller ruleset (github.com/CarVac/MeleeConchRuleset): one button does one thing, and one thing has one button. A button
// that is already used trades places. A trigger's light and full press stay together; a trigger put on another job is a plain button.
const TRIG = {gc: ["L", "R"], xbox: ["LT", "RT"], ps: ["L2", "R2"]}, isTrig = (d, n) => (TRIG[KINDS[d.k]] || []).includes(n);
function place(d, act, n) {   // {traded: the action that got the old button} or {no: the action that has it}
  const t = table(d), light = act === "LA" || act === "RA"; if (light && isTrig(d, n)) act = act[0];
  const has = Object.keys(t).find(a => t[a] === n && a !== act && a !== "LA" && a !== "RA"); if (light && !isTrig(d, n)) { if (has) return {no: has}; const o = act === "LA" ? "RA" : "LA"; if (t[o] === n) t[o] = ""; t[act] = n; return {}; }
  const old = t[act]; t[act] = n; if (has) t[has] = old; for (const [x, l] of [["L", "LA"], ["R", "RA"]]) { if (isTrig(d, t[x])) t[l] = t[x]; else if (isTrig(d, t[l]) || t[l] && t[l] === n) t[l] = ""; } return has ? {traded: has} : {};
}
const rawName = (d, b) => d.k === 1 ? b === "start" ? "ENTER" : b.toUpperCase() : {up: "D-UP", down: "D-DOWN", left: "D-LEFT", right: "D-RIGHT"}[b] ? (d.k === 6 ? "HAT " + b.toUpperCase() : "D-" + b.toUpperCase()) : RAW[KINDS[d.k]][b];

// ---- the settings
const R = {}, ROWS = [], row = (sec, id, side, o) => { const r = R[id] = Object.assign({id, sec, side, v: 0, k: 999, way: 0, n: 1}, o); if (r.words) r.n = r.words.length; r.e = r.v; ROWS.push(r); return r; };
const OFFON = ["OFF", "ON"], at = (...a) => r => a[r.v], one = s => () => s;
for (let i = 0; i < 4; i++) row("ports", "p" + i, "PORT", {port: i, d: {k: i ? 0 : 2, i: 0}, say: r => r.d.k ? NAME[r.d.k] + (here(r.d) ? " in port " + (i + 1) + "." : ": not connected now.") : nextPort() === r ? "Press a button on a controller to take port " + (i + 1) + "." : "Port " + (i + 1) + " is free."});
const P4 = ROWS.slice(0, 4), nextPort = () => P4.find(r => !r.d.k), LOOSE = 6, loose = () => HERE.filter(d => !P4.some(r => r.d.k && same(r.d, d)));   // plugged in, and in no port: they wait here (a GameCube controller only while no port is free, or put here by hand)
for (let i = 0; i < LOOSE; i++) Object.defineProperty(row("ports", "l" + i, "NOT IN USE", {loose: i, when: () => S.hold && i < loose().length, say: r => NAME[r.d.k] + ": plays in no port."}), "d", {get: () => loose()[i] || {k: 0, i: 0}});
row("ports", "back", "BACKGROUND", {words: OFFON, v: 1, say: at("Controllers stop when you leave the window.", "Controllers work from behind other windows.")});
const LEFT = {b: ["LA", "L", "Start", "DU", "DL", "DR", "DD"], s: ["SU", "SL", "SR", "SD", "ModX", "ModY"]}, RIGHT = {b: ["RA", "R", "Z", "Y", "X", "A", "B"], s: ["CU", "CL", "CR", "CD", "Light", "Mid"]};
const SAYS = {A: "Attacks.", B: "Special moves.", X: "Jumps.", Y: "Jumps.", Z: "Grabs.", Start: "Pauses.", L: "The trigger pressed all the way: shield, dodge, tech.", R: "The trigger pressed all the way: shield, dodge, tech.", LA: "The trigger pressed part of the way: light shield.", RA: "The trigger pressed part of the way: light shield.",
  DU: "Taunts.", DD: "The D-pad.", DL: "The D-pad.", DR: "The D-pad.", SU: "Pushes the stick all the way.", SD: "Pushes the stick all the way.", SL: "Pushes the stick all the way.", SR: "Pushes the stick all the way.", CU: "Pushes the C-stick all the way.", CD: "Pushes the C-stick all the way.", CL: "Pushes the C-stick all the way.", CR: "Pushes the C-stick all the way.",
  StickMod: "Held: the stick goes only part of the way.", ModX: "Held: walks, and aims flatter.", ModY: "Held: walks slowly, and aims steeper.", Light: "A light shield.", Mid: "A shield between light and full."};
const pads = d => d.k > 2 && d.k < 6;   // Xbox, PlayStation, Switch: sticks and triggers of their own, set as precisely as in Dolphin
const PG = () => pads(PORT()) ? ["b", "s", "t"][R.page.v] : PORT().k === 1 ? "k" : "b", TR = {LA: 1, L: 1, RA: 1, R: 1};
const PORT = () => P4[R.port.v].d;   // a keyboard has keys for the sticks too; a box's own firmware makes its sticks
for (const side of ["b", "s"]) for (const [col, list] of [[-1, LEFT[side]], [1, RIGHT[side]]]) list.forEach((a, i) => row("buttons", "b" + a, ACTS[a], {act: a, col, line: i, when: () => PORT().k > 0 && ({b: side === "b" && !(pads(PORT()) && TR[a]), s: /^[SC][UDLR]$/.test(a), t: TR[a], k: a !== "LA" && a !== "RA"})[PG()], lamp: () => table(PORT())[a] || "NONE", say: one(SAYS[a])}));
row("buttons", "port", "PORT", {when: () => false});   // not chosen: v is the port of the controller that pressed a button last
const ME = {d: HERE[0]}, myPort = () => P4.findIndex(r => same(r.d, ME.d));   // the controller in your hands
row("buttons", "page", "LIST", {words: ["BUTTONS", "STICKS", "TRIGGERS"], when: () => pads(PORT()), say: at("Now: the buttons and the D-pad.", "Now: both sticks.", "Now: both triggers.")});
row("buttons", "bStickMod", "MODIFIER", {act: "StickMod", when: () => PG() === "s", lamp: () => table(PORT()).StickMod || "NONE", say: one(SAYS.StickMod)});
// the precise values: each controller keeps its own. FINE: {v: {row: value}, gate: {s, c: a measured stick}, lv: {action: how deep its input counts as pressed}}
const FINE = {}, fine = d => FINE[devKey(d)] = FINE[devKey(d)] || {v: {}, gate: {}, lv: {}};
function num(id, side_, lo, hi, def, o) { const r = row("buttons", id, side_, Object.assign({lo, n: hi - lo + 1, lamp: () => r.v + lo + "%"}, o)); Object.defineProperty(r, "v", {get: () => { const q = fine(PORT()).v[id]; return q === undefined ? def - lo : q; }, set: v => { fine(PORT()).v[id] = v; }}); r.e = r.v; r.num = 1; return r; }
const value = (d, id) => { const q = fine(d).v[id]; return ((q === undefined ? DEF[id] : q + R[id].lo)) / 100; }, DEF = {};
const travels = (d, n) => isTrig(d, n) || /^[LR]S (UP|DOWN|LEFT|RIGHT)$/.test(n || "");   // an input that can be pressed part of the way
for (const w of ["s", "c"]) {
  const its = w === "s" ? "control stick" : "C-stick", on = () => PG() === "s"; num(w + "dead", "DEAD ZONE", 0, 50, DEF[w + "dead"] = 0, {when: on, abt: "dead", say: one("In this circle the " + its + " counts as let go.")}); num(w + "range", "RANGE", 50, 100, DEF[w + "range"] = 100, {when: on, abt: "range", say: one("How far the " + its + " goes when pushed all the way.")});
  row("buttons", w + "round", "CALIBRATE", {round: w, when: on, lamp: () => fine(PORT()).gate[w] ? "DONE" : "START", say: () => fine(PORT()).gate[w] ? "Measured. A measures it again." : "Measures how far this stick really goes."});
}
num("spush", "PUSH", 5, 95, DEF.spush = 50, {when: () => PG() === "s", say: one("How far the stick goes with the modifier held.")});
for (const w of ["l", "r"]) {
  const T_ = w.toUpperCase(), on = () => PG() === "t", mine = () => travels(PORT(), table(PORT())[T_ + "A"]);
  num(w + "start", "STARTS AT", 0, 60, DEF[w + "start"] = 0, {when: on, abt: "start", say: () => mine() ? "Before this, the trigger counts as let go." : "A button has no travel."}); num(w + "click", "CLICKS AT", 10, 100, DEF[w + "click"] = 78, {when: on, abt: "click", say: () => travels(PORT(), table(PORT())[T_]) ? "From here on it is pressed all the way." : "A button has no travel."});
  num(w + "top", "GOES UP TO", 31, 100, DEF[w + "top"] = 100, {when: () => on() && mine(), abt: "top", say: r => r.v + r.lo < 100 ? "A light shield only: it never clicks." : "The light press goes all the way up."}); num(w + "dep", "PRESSES", 31, 99, DEF[w + "dep"] = 39, {when: () => on() && !mine(), abt: "dep", say: one("How deep this button presses the trigger.")});
}
const level = num("level", "PRESSED AT", 5, 100, 78, {when: () => false, say: () => spoken(S.row).replace(/^./, q => q.toUpperCase()) + ": pressed from here on."}); Object.defineProperty(level, "v", {get: () => { const q = S.row && S.row.act && fine(PORT()).lv[S.row.act]; return (q === undefined || !q ? 78 : q) - 5; }, set: v => { if (S.row && S.row.act) fine(PORT()).lv[S.row.act] = v + 5; }});
row("buttons", "reset", "DEFAULTS", {words: ["RESET"], when: () => PORT().k > 0, say: () => pads(PORT()) ? "Puts everything of this controller back." : "Puts every button of this controller back."});
// ---- Phob: calibrating a real PhobGCC (firmware 0.31). The Phob does it and saves it; the page only guides
const sticks = d => d.k > 1 && d.k < 6;
// a stick to try this page with no controller: its middle is a little off, and its gate is not quite even
const gate = a => { const b = a + .045 * sin(3 * a + 1); return [.507 + .39 * cos(b) * (1 + .05 * cos(b)), .489 + .37 * sin(b)]; };
const SAMPLE = () => { const c = PH.begin(null, 100); while (c.step < 32) { const k = PH.ORDER[c.step]; PH.advance(c, ...(k % 2 ? gate((k >> 1) * PI / 8) : [.507 + .001 * (k % 3), .489])); } while (!PH.advance(c, 0, 0)); return {x: c.x, y: c.y, ang: c.ang}; };
const NOPHOB = () => PORT().k !== 2;   // a Phob is a GameCube controller
// ---- the Phob's own settings: everything its buttons can change once safe mode is off (firmware 0.31, processButtons). The page changes
// nothing itself. It says which buttons to hold, and reads what the Phob answers with: its sticks and triggers held at the value for a moment
const PSET = {}, pset = (id, g, name, hold, last, lo, hi, def, o) => PSET[id] = Object.assign({id, g, name, hold, last, lo, hi, def}, o), UD = "ud";
const signed = v => (v > 0 ? "+" : "") + v, SNAPS = v => v === 0 ? ["0: off. The bounce gets", "through to the game."] : v > 0 ? [signed(v) + ": the quick filter.", "Higher is stronger.", "Most sticks need 4 to 7."] : [v + ": the gentle filter, nearer", "to an original controller.", "Lower is stronger."];
const WAVES = v => v === 0 ? ["0: off."] : v > 0 ? [signed(v) + ": mild. Fast moves read", "a little like an old stick's."] : [v + ": strong. Fast moves read", "much like an old stick's."], SMOOTHS = v => v === 0 ? ["0: off."] : [v + " of 18. Higher is smoother,", "and a little slower."];
const CARDS = v => v > 0 ? [v + ": straight from " + v + (v > 1 ? " units" : " unit"), "away. 6 is the widest."] : v === 0 ? ["0: no pull, as an original", "controller."] : v === -1 ? ["-1: never exactly straight,", "1 unit off (for UCF 0.84)."] : ["-2: never straight at all,", "7 units off."], REACHES = v => [v + ". 100 is the usual.", "From 90 to 110."];
const MODES = ["", ["1: as an original. Analog,", "then the click."], ["2: the click only.", "No analog."], ["3: analog only.", "No click."], ["4: analog up to VALUE, then", "the click gives all of it."], ["5: the click gives VALUE as", "analog. No click sent."], ["6: the click gives VALUE as", "analog, and the click."], ["7: analog times VALUE", "(1x to 3x), then the click."], ["8: analog up to VALUE.", "No click sent."], ["9: as 4, but 2.5 times as", "sensitive. For short triggers."]];
const TOURS = ["", ["1: D-pad up and START", "answer at once."], ["2: D-pad up must be held", "1.5 seconds."], ["3: D-pad up is off."], ["4: START must be held", "1.5 seconds."], ["5: D-pad up and START must", "be held 1.5 seconds."], ["6: D-pad up is off, START", "must be held 1.5 seconds."]];
for (const [w, g, st] of [["", 0, "stick"], ["c", 1, "C-stick"]]) { const z = w ? ["z"] : [];
  if (!w) for (const ax of ["x", "y"]) pset("s" + ax, 0, "SNAPBACK " + ax.toUpperCase(), ["a", ax], UD, -10, 10, 4, {say: "Stops the stick's bounce when you let go.", lines: SNAPS});
  for (const ax of ["x", "y"]) pset(w + "w" + ax, g, "WAVESHAPING " + ax.toUpperCase(), ["l", ax, ...z], UD, -24, 24, 0, {say: "Makes fast moves read as on a worn stick.", lines: WAVES});
  for (const ax of ["x", "y"]) pset(w + "m" + ax, g, (w ? "SNAPBACK " : "SMOOTHING ") + ax.toUpperCase(), [w ? "a" : "r", ax, ...z], UD, 0, 18, w ? 5 : 0, {say: w ? "Smooths the C-stick, so its bounce does nothing." : "Smooths what the stick sends.", lines: SMOOTHS});
  pset(w + "card", g, "CARDINALS", ["r", "a", ...z], UD, -2, 6, 6, {say: "Pulls the " + st + " onto straight up, down, left, right.", lines: CARDS});
  pset(w + "scale", g, "REACH", ["l", "a", ...z], UD, 90, 110, 100, {say: "How far the " + st + " goes to reach the edge.", lines: REACHES});
  pset("show" + (w || "a"), g, "READ THEM", [w ? "r" : "l"], "start", 0, 0, 0, {act: "READ", say: "Your Phob shows its " + st + " filters. Nothing changes.", lines: () => ["Cardinals and reach show", "only when they are changed."]});
}
for (const t of ["l", "r"]) { pset(t + "m", 2, t.toUpperCase() + " MODE", ["a", "b"], t, 1, 9, 1, {say: "What the " + t.toUpperCase() + " trigger sends. Each press: the next of 9.", lines: v => MODES[v]});
  pset(t + "o", 2, t.toUpperCase() + " VALUE", [t, "b"], UD, 49, 227, 49, {say: "The number modes 4 to 9 use. Hold the D-pad to run.", lines: (v, s) => { const m = s.val[t + "m"]; return [v + " of 49 to 227.", m === 7 ? "In mode 7: " + (0.0112 * v + 0.4494).toFixed(2) + " times." : m > 3 ? "The most analog it sends." : "Not used in modes 1 to 3."]; }}); }
pset("showt", 2, "READ THEM", ["l", "r"], "z", 0, 0, 0, {act: "READ", say: "Your Phob shows both triggers' settings.", lines: () => ["Nothing changes."]});
pset("rumble", 3, "RUMBLE", ["a", "b"], UD, 0, 11, 9, {say: "How hard your Phob rumbles.", lines: v => [v === 0 ? "0: off." : v + " of 11.", "9 is as an original.", "A, B then START shows it."]});
pset("auto", 3, "AUTO START", ["a", "x", "y"], "z", 0, 1, 0, {say: "Whether the sticks work at once when plugged in.", lines: v => v ? ["On: no B needed first."] : ["Off: after plugging in,", "press B on it first."]});
pset("tourn", 3, "LOCKOUTS", ["z", "start"], "dup", 1, 6, 1, {say: "Keeps START and D-pad up from pausing by mistake.", lines: v => TOURS[v]});
pset("raw", 3, "RAW STICKS", ["l", "r"], UD, 0, 1, 0, {say: "Sends the sensors as they are, to test a stick.", lines: v => [v ? "On, until safe mode." : "Off.", "D-pad up: on. Down: off."]});
pset("remap", 3, "BUTTONS", ["b", "x"], "y", 0, 1, 0, {say: "Which button does what, inside your Phob.", lines: () => ["Then press, in this order, the", "buttons to be A, B, D-pad up,", "L, R, X, Y and Z."]});
pset("unmap", 3, "BUTTONS BACK", ["b", "x"], "r", 0, 0, 0, {act: "RESET", say: "Every button as printed on it again.", lines: () => ["Only the buttons. No other", "setting changes."]});
pset("version", 3, "FIRMWARE", ["a", "z"], "dup", 0, 999, 31, {say: "Which firmware your Phob has.", lines: v => v === undefined ? ["This page follows 0.31."] : v === 31 ? ["0.31: the one this page", "follows."] : ["This page follows 0.31.", "Buttons may differ on yours."]});
pset("safe", 3, "SAFE MODE", ["a", "x", "y"], "start", 0, 0, 0, {act: "LOCK", say: "Locks these commands again. Plugging in locks them too.", lines: () => ["This page goes back to", "the step before."]});
pset("soft", 3, "SETTINGS BACK", ["a", "b", "z"], "start", 0, 0, 0, {act: "RESET", red: 1, say: "Every setting here back to how a new Phob has it.", lines: () => ["The calibration stays."]});
pset("hard", 3, "ERASE ALL", ["a", "b", "z"], "ddown", 0, 0, 0, {act: "ERASE", red: 1, say: "Settings and both calibrations, erased.", lines: () => ["Hold for a second.", "It can't be taken back."]});
// what the page knows of the Phob in hand: its stand-in, the values it has shown, and whether safe mode was seen to go off
const PHX = {m: null, val: {}, open: false};
for (const w of ["a", "c"]) row("phob" + w, w + "cal", "CALIBRATION", {cal: w, words: ["START"], say: one("Calibrates your Phob's " + (w === "a" ? "left stick" : "C-stick") + ", all in one go.")});
for (const id in PSET) { const p = PSET[id]; row(["phoba", "phobc", "phobt", "phobm"][p.g], "p_" + id, p.name, {ph: id, words: ["--"], lamp: () => id === "safe" ? (PHX.open ? "OFF" : "ON") : p.act || setWord(id, PHX.val[id]), say: () => p.say}); }
for (const id of ["tourn", "remap", "safe", "rumble", "auto"]) R["p_" + id].sec = "phob";
for (const [id, t] of [["goL", "l"], ["goR", "r"]]) row("phob", id, t.toUpperCase() + " TRIGGER", {go: "phobt", lamp: () => PHX.val[t + "m"] === undefined ? "--" : "MODE " + PHX.val[t + "m"], say: one("The " + t.toUpperCase() + " trigger: what it sends, in nine modes.")});
row("phob", "goA", "LEFT STICK", {go: "phoba", words: ["OPEN"], say: one("The left stick: its filters, and calibrating it.")});
row("phob", "goC", "C STICK", {go: "phobc", words: ["OPEN"], say: one("The C-stick: its filters, and calibrating it.")});
row("phob", "goM", "MORE", {go: "phobm", words: ["OPEN"], say: one("Raw sticks, the firmware, and putting things back.")});
const WORDS4 = ["L", "R", "A", "D-DOWN"];
row("shortcuts", "menu", "MENU", {words: OFFON, v: 1, say: at("No buttons open the menu during a match.", "Opens the menu during a match. Not online.")});
row("shortcuts", "clip", "CLIP", {words: OFFON, v: 1, say: at("No buttons mark a clip.", "Marks a clip in the replay at that moment.")});
row("shortcuts", "menukeys", "BUTTONS", {keys: WORDS4, of: "menu", say: one("Pressed together, on any controller.")});
row("shortcuts", "clipkeys", "BUTTONS", {keys: ["D-DOWN"], of: "clip", say: one("Pressed in a match, on any controller.")});
const SECTIONS = [["ports", "Ports", "See which controller plays as which port."], ["buttons", "Mapping", "Choose what each button does."], ["phob", "Phob", "Calibrate a PhobGCC and change its settings."], ["rumble", "Rumble", "Turn the Rumble feature on or off."], ["shortcuts", "Shortcuts", "Open the menu or mark a clip with buttons."]];
const OPTIONS = ["Set up controllers and Rumble.", "Select sound options.", "Select video options.", "Select language display.", "Erase melee records, etc."];
const S = {full: false, about: false, keep: null, ask: null, cap: null, rec: null, err: "", errAt: 999, note: ["", ""], noteAt: 999, page: "options", row: R.p0, at: 0, hover: 0, sec: 0, cal: null, since: [999, 999, 999, 999, 999], cool: 0, out: null, outAt: 99, back: false, boxes: {}, grab: null, hold: null, from: 0, no: 99, tap: 99, on: 0, did: -1};
const live = sec => ROWS.filter(r => r.sec === (sec || S.row.sec) && (!r.when || r.when())), locked = () => false, val = r => r.port !== undefined || r.loose !== undefined ? lampOf(r.d) : r.lamp ? r.lamp(r) : r.words ? r.words[r.v] : "";
// what is held down now, on the page's keyboard or a real controller: names as RAW has them, sticks -1 to 1, triggers 0 to 1
const IN = {keys: new Set(), mouse: null, raw: [0, 0, 0, 0], aim: null, down: new Set(), pulse: {}, axes: [0, 0, 0, 0], lt: 0, rt: 0, real: false};
const isDown = b => IN.down.has(b) || (IN.pulse[b] || 0) > T;

// ---- pictures made from the disc's own letters. BLOCK: the plates' lettering (STEREO, MONO, MUSIC, SAMPLE, PLAY, BACK);
// GLOW: the side words' (CHANNEL, NAME, NEXT SCREEN). What the disc has no letter for is made here, and listed in the notes.
const pic = {}, inks = {}, block = {}, glow = {}, K2 = 4;   // K2: made at four times the disc's size
const mk = (w, h) => { const c = document.createElement("canvas"); c.width = w; c.height = h; return c; };
const upload = c => { const d = c.getContext("2d").getImageData(0, 0, c.width, c.height).data, p = new Uint8Array(d.length); for (let i = 0; i < d.length; i += 4) p.fill(d[i + 3], i, i + 4); return HSD.addTex(c.width, c.height, p); };
function letters(im, into, names, thr, pad) {   // cuts a word's picture into its letters by the empty columns between them
  const [w, h, p] = KIT.pixels[im], on = x => { for (let y = 0; y < h; y++) if (p[(y * w + x) * 4 + 3] > thr) return true; return false; }, runs = [];
  for (let x = 0; x < w; x++) if (on(x)) { if (runs.length && x - runs[runs.length - 1][1] <= 1) runs[runs.length - 1][1] = x; else runs.push([x, x]); }
  let y0 = h, y1 = 0; for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) if (p[(y * w + x) * 4 + 3] > thr) { y0 = Math.min(y0, y); y1 = Math.max(y1, y); }
  if (runs.length !== [...names].length) console.warn("letters", names, runs.length, JSON.stringify(runs));
  runs.forEach(([a, b], i) => {
    const n = names[i]; if (!n || into[n]) return;
    a = Math.max(0, a - pad); b = Math.min(w - 1, b + pad); const t = pad ? 0 : y0, hh = pad ? h : y1 - y0 + 1, c = mk(b - a + 1, hh), g = c.getContext("2d"), d = g.createImageData(c.width, hh);
    for (let y = 0; y < hh; y++) for (let x = a; x <= b; x++) { const s = ((y + t) * w + x) * 4, q = (y * c.width + x - a) * 4; d.data.set([255, 255, 255, p[s + 3]], q); }
    g.putImageData(d, 0, 0); into[n] = c;
  });
}
const imOf = (m, j, d) => KIT.scenes[M].models[m][j].d[d].tex[0].im;
function shapes() {   // the block letters the disc lacks, on its 16-pixel height: upright strokes 5 wide, level ones 3.6
  const V = 5, H = 3.6, U = 4, make = (n, w, fn) => { if (block[n]) return; const c = mk(w * U, 16 * U), g = c.getContext("2d"); g.scale(U, U); g.fillStyle = "#fff"; fn(g, w); block[n] = c; };
  const box = (g, x, y, w, h, r) => { g.beginPath(); g.roundRect(x, y, w, h, r || 0); g.fill(); }, poly = (g, ...p) => { g.beginPath(); p.forEach(([x, y], i) => i ? g.lineTo(x, y) : g.moveTo(x, y)); g.closePath(); g.fill(); };
  const ring = (g, x) => { box(g, 0, 0, V, 16, [2, 0, 0, 2]); box(g, 11, 0, V, 16, [0, 2, 2, 0]); box(g, 1, 0, 14, H); box(g, 1, 12.4, 14, H); if (x) box(g, 1, 6.2, 14, H); };
  make("V", 18, g => poly(g, [0, 0], [5.4, 0], [9, 11], [12.6, 0], [18, 0], [12, 16], [6, 16]));
  make("W", 25, g => { poly(g, [0, 0], [5, 0], [7.5, 10.5], [10.4, 0], [14.6, 0], [17.5, 10.5], [20, 0], [25, 0], [20.4, 16], [15.2, 16], [12.5, 6.8], [9.8, 16], [4.6, 16]); });
  make("X", 18, g => { poly(g, [0, 0], [6, 0], [18, 16], [12, 16]); poly(g, [12, 0], [18, 0], [6, 16], [0, 16]); });
  make("H", 16, g => { box(g, 0, 0, V, 16); box(g, 11, 0, V, 16); box(g, 0, 6.2, 16, H); });
  make("G", 16, g => { box(g, 0, 0, V, 16, [2, 0, 0, 2]); box(g, 1, 0, 15, H, [2, 2, 0, 0]); box(g, 1, 12.4, 15, H, [0, 0, 2, 2]); box(g, 11, 7, V, 9, [0, 0, 2, 0]); box(g, 8.4, 7, 7.6, 3.2); });
  make("Y", 18, g => { poly(g, [0, 0], [5.8, 0], [9, 5], [12.2, 0], [18, 0], [11.5, 9.4], [11.5, 16], [6.5, 16], [6.5, 9.4]); });
  make("Q", 18, g => { ring(g); poly(g, [8, 9], [12, 9], [18, 16], [13, 16]); }); make("J", 15, g => { box(g, 10, 0, V, 16, [0, 0, 2, 0]); box(g, 0, 12.4, 14, H, [0, 0, 0, 2]); box(g, 0, 10, V, 6, [0, 0, 0, 2]); });
  make("/", 11, g => poly(g, [6.4, 0], [11, 0], [4.6, 16], [0, 16])); make("\\", 11, g => poly(g, [0, 0], [4.6, 0], [11, 16], [6.4, 16]));
  make("[", 9, g => { box(g, 0, 0, V, 16); box(g, 0, 0, 9, H); box(g, 0, 12.4, 9, H); }); make("]", 9, g => { box(g, 4, 0, V, 16); box(g, 0, 0, 9, H); box(g, 0, 12.4, 9, H); }); make("=", 12, g => { box(g, 0, 3, 12, H); box(g, 0, 9.4, 12, H); });
  make(",", 6, g => poly(g, [1, 10], [6, 10], [6, 13], [3, 18], [0, 18], [1.4, 14])); make(";", 6, g => { box(g, 1, 3, 4.6, 4.4); poly(g, [1, 10], [6, 10], [6, 13], [3, 18], [0, 18], [1.4, 14]); }); make("'", 5, g => poly(g, [0, 0], [5, 0], [4, 7], [1, 7])); make("`", 7, g => poly(g, [0, 0], [4.6, 0], [7, 5], [4, 5]));
  make("1", 9, g => { box(g, 4, 0, V, 16); poly(g, [0, 3.6], [4, 0], [4, 3.6]); });
  make("8", 16, g => ring(g, 1));
  make("0", 16, g => ring(g));
  make("2", 16, g => { box(g, 0, 0, 16, H, [1, 2, 0, 0]); box(g, 11, 0, V, 9.8, [0, 2, 2, 0]); box(g, 0, 6.2, 16, H, [2, 0, 2, 0]); box(g, 0, 6.2, V, 9.8, [2, 0, 0, 0]); box(g, 0, 12.4, 16, H); });
  make("K", 17, g => { box(g, 0, 0, V, 16); poly(g, [4, 8.6], [11, 0], [17, 0], [8.6, 10]); poly(g, [6.4, 7], [10.4, 5.4], [17, 16], [11, 16]); });
  make(".", 5, g => box(g, 0, 11.6, 4.6, 4.4)); make("-", 10, g => box(g, 0, 6.2, 10, H)); make("+", 13, g => { box(g, 0, 6.2, 13, H); box(g, 4.7, 1.6, H, 12.8); });
  make(":", 5, g => { box(g, 0, 3, 4.6, 4.4); box(g, 0, 10, 4.6, 4.4); });
  make("Z", 16, g => { box(g, 0, 0, 16, H); box(g, 0, 12.4, 16, H); poly(g, [9.6, 3], [16, 3], [6.4, 13], [0, 13]); });
  make("5", 16, g => { box(g, 0, 0, 16, H); box(g, 0, 0, V, 9.8); box(g, 0, 6.2, 16, H, [0, 2, 0, 0]); box(g, 11, 6.2, V, 9.8, [0, 2, 2, 0]); box(g, 0, 12.4, 16, H, [0, 0, 2, 1]); });
  make("3", 16, g => { box(g, 0, 0, 16, H, [1, 2, 0, 0]); box(g, 11, 0, V, 16, [0, 2, 2, 0]); box(g, 3, 6.2, 12, H); box(g, 0, 12.4, 16, H, [0, 0, 2, 1]); });
  make("4", 16, g => { box(g, 0, 0, V, 9.8); box(g, 10, 0, V, 16); box(g, 0, 7.6, 16, H); });
  make("6", 16, g => { box(g, 0, 0, V, 16, [2, 0, 0, 2]); box(g, 1, 0, 14, H); box(g, 1, 6.2, 15, H, [0, 2, 0, 0]); box(g, 11, 6.2, V, 9.8, [0, 2, 2, 0]); box(g, 1, 12.4, 14, H); });
  make("9", 16, g => { box(g, 11, 0, V, 16, [0, 2, 2, 0]); box(g, 1, 12.4, 14, H); box(g, 0, 6.2, 15, H, [0, 0, 0, 2]); box(g, 0, 0, V, 9.8, [2, 0, 0, 2]); box(g, 1, 0, 14, H); });
  make("7", 15, g => { box(g, 0, 0, 15, H, [0, 1, 0, 0]); poly(g, [10, 3], [15, 3], [9, 16], [4, 16]); });
  make("%", 23, g => { for (const [x, y] of [[0, 0], [13, 7]]) { box(g, x, y, 10, 9, 1.6); g.globalCompositeOperation = "destination-out"; box(g, x + 3.4, y + 2.8, 3.2, 3.4); g.globalCompositeOperation = "source-over"; } poly(g, [15.5, 0], [19.5, 0], [7.5, 16], [3.5, 16]); });
}
function ink(s) {   // a word in block letters, white, 80 high: {c, w: its width at the disc's 16-pixel height}
  if (inks[s]) return inks[s];
  const gap = 2.6, list = [...s].map(c => c === " " ? null : block[c]), wide = c => c ? c.width * 16 / c.height : 7, w = list.reduce((t, c) => t + wide(c) + gap, -gap);
  [...s].forEach(c => { if (c !== " " && !block[c]) console.warn("no letter", c); });
  const c = mk(Math.ceil((w + 4) * K2), 20 * K2), g = c.getContext("2d"); g.imageSmoothingQuality = "high"; let x = 2;
  for (const l of list) { if (l) g.drawImage(l, x * K2, 2 * K2, wide(l) * K2, 16 * K2); x += wide(l) + gap; }
  return inks[s] = {c, w: w + 4};
}
const tinted = (c, col) => { const q = mk(c.width, c.height), g = q.getContext("2d"); g.drawImage(c, 0, 0); g.globalCompositeOperation = "source-in"; g.fillStyle = col; g.fillRect(0, 0, q.width, q.height); return q; };
function side(s) {   // the bay's name on DEFLICKER's 136 by 16, its letters 15 pixels apart as there; longer words closer and narrower
  if (pic["|" + s]) return pic["|" + s];
  const c = mk(136 * K2, 16 * K2), g = c.getContext("2d"), st = min(15.2, 133 / s.length), k = min(1, st / 12.5), x0 = 68 - (s.length - 1) * st / 2; g.globalCompositeOperation = "lighten";
  [...s].forEach((ch, i) => { const l = glow[ch]; if (l) g.drawImage(l, (x0 + i * st - l.width * k / 2) * K2, 0, l.width * k * K2, 16 * K2); else if (ch !== " ") console.warn("no side letter", ch); });
  return pic["|" + s] = upload(c);
}
function makePictures() {
  letters(imOf("MenMainConSo_Top", 8, 3), block, "STEREO", 90, 0); letters(imOf("MenMainConSo_Top", 8, 2), block, "MONO", 90, 0);
  const ts = KIT.scenes[M].models.MenMainConTs_Top;
  letters(ts[9].d[0].tex[0].im, block, "MUSIC", 90, 0); letters(ts[1].d[8].tex[0].im, block, "A", 90, 0); letters(ts[1].d[6].tex[0].im, block, "B", 90, 0);
  letters(ts[1].d[2].tex[0].im, block, "PLAY", 110, 0); letters(ts[1].d[1].tex[0].im, block, "FADEOUT", 110, 0);
  shapes();
  const p = "MenMainPanel_Top";
  letters(imOf(p, 73, 0), glow, "NAME", 150, 4); letters(imOf(p, 74, 0), glow, "NEXTSCREEN", 150, 4); letters(imOf(p, 72, 0), glow, "DEFLICKER", 150, 4);
  letters(imOf(p, 76, 0), glow, "VOLUME", 150, 4); letters(imOf(p, 75, 0), glow, "SUBJECTTABLE", 150, 4);
  letters(imOf(p, 71, 0), glow, "CHANNEL", 150, 4);
  // P is R without its leg; Y is V on the stem of T
  const cut = (src, fn) => { const c = mk(src.width, src.height), g = c.getContext("2d"); fn(g, c); return c; };
  glow.P = cut(glow.R, (g, c) => { g.drawImage(glow.R, 0, 0); g.globalCompositeOperation = "destination-out"; const q = g.createLinearGradient(c.width * .42, 0, c.width * .6, 0); q.addColorStop(0, "#0000"); q.addColorStop(1, "#000"); g.fillStyle = q; g.fillRect(0, 9, c.width, 7); });
  glow.W = cut(glow.M, (g, c) => { g.translate(0, 16); g.scale(1, -1); g.drawImage(glow.M, 0, 0); });
  glow.G = cut(glow.C, (g, c) => { g.globalCompositeOperation = "lighten"; g.drawImage(glow.C, 0, 0); g.drawImage(glow.E, 4, 6, glow.E.width - 8, 4, c.width * .5, 7, c.width * .5 - 3, 4); g.drawImage(glow.I, 0, 7, glow.I.width, 9, c.width - glow.I.width / 2 - 6, 6.6, glow.I.width, 8); });
  glow.Z = cut(glow.N, (g, c) => { g.translate(c.width / 2, 8); g.scale(c.width / 16, 16 / glow.N.width); g.rotate(PI / 2); g.drawImage(glow.N, -glow.N.width / 2, -8); });
  glow.Y = cut(glow.V, (g, c) => { g.save(); g.beginPath(); g.rect(0, 0, c.width, 8.6); g.clip(); g.drawImage(glow.V, 0, 0, c.width, 13); g.restore(); g.save(); g.beginPath(); g.rect(0, 8, c.width, 8); g.clip(); g.globalCompositeOperation = "lighten"; g.drawImage(glow.T, (c.width - glow.T.width) / 2, 0); g.restore(); });
}


// ---- gold: solids of the striped cube's own material (MenMainConDf_Top joint 7, its edges' draw), lit as it is
let GOLD, FACE;
const mat = (mesh, dif) => Object.assign({}, GOLD, {mesh: [mesh]}, dif ? {dif: [...dif, 255]} : {});
const mesh = () => { const g = {fl: 0, pos: [], nrm: [], tri: []}; g.poly = (n, ...p) => { const k = g.pos.length / 3; p.forEach((q, i) => { g.pos.push(...q); g.nrm.push(...(Array.isArray(n[0]) ? n[i] : n)); }); for (let i = 2; i < p.length; i++) g.tri.push(k, k + i - 1, k + i); }; return g; };
const unit = (...v) => { const n = Math.hypot(...v) || 1; return v.map(q => q / n); };
function ears(p) {   // a simple outline, anticlockwise, into triangles
  const id = p.map((_, i) => i), out = [], cr = (a, b, c) => (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
  while (id.length > 2) { let ok = false; for (let i = 0; i < id.length; i++) { const A = id[(i + id.length - 1) % id.length], B = id[i], C = id[(i + 1) % id.length], a = p[A], b = p[B], c = p[C]; if (cr(a, b, c) <= 1e-9) continue; if (id.some(q => q !== A && q !== B && q !== C && cr(a, b, p[q]) >= 0 && cr(b, c, p[q]) >= 0 && cr(c, a, p[q]) >= 0)) continue; out.push([A, B, C]); id.splice(i, 1); ok = true; break; } if (!ok) break; }
  return out;
}
function solid(p, d, b, dif) {   // an outline (anticlockwise) with thickness d and a sloped edge b wide
  const g = mesh(), n = p.length, N = p.map((q, i) => { const w = p[(i + 1) % n]; return unit(w[1] - q[1], q[0] - w[0]); });
  const inn = p.map((q, i) => { const a = N[(i + n - 1) % n], c = N[i], k = b / max(.35, 1 + a[0] * c[0] + a[1] * c[1]); return [q[0] - (a[0] + c[0]) * k, q[1] - (a[1] + c[1]) * k]; }), z = d / 2;
  for (let i = 0; i < n; i++) { const j = (i + 1) % n, [x, y] = N[i], a = p[i], c = p[j]; g.poly([x, y, 0], [...a, b - z], [...c, b - z], [...c, z - b], [...a, z - b]); for (const s of [1, -1]) g.poly(unit(x * .75, y * .75, .66 * s), [...a, (z - b) * s], [...c, (z - b) * s], [...inn[j], z * s], [...inn[i], z * s]); }
  for (const t of ears(inn)) for (const s of [1, -1]) g.poly([0, 0, s], ...t.map(i => [...inn[i], z * s]));
  return mat(g, dif);
}
function round3(fn, ri, d, b, n, dif) {   // a turned part: its rim at fn(angle), a hole of radius ri
  const g = mesh(), z = d / 2, P = (r, a) => [r * cos(a), r * sin(a)];
  for (let i = 0; i < n; i++) {
    const a = 2 * PI * i / n, c = 2 * PI * (i + 1) / n, r0 = fn(a, i), r1 = fn(c, (i + 1) % n), p = P(r0, a), q = P(r1, c), e = unit(q[1] - p[1], p[0] - q[0]), smooth = abs(r0 - r1) < 1e-6, na = smooth ? P(1, a) : e, nc = smooth ? P(1, c) : e;
    g.poly([[...na, 0], [...nc, 0], [...nc, 0], [...na, 0]], [...p, b - z], [...q, b - z], [...q, z - b], [...p, z - b]);
    for (const s of [1, -1]) { const f = v => unit(v[0] * .75, v[1] * .75, .66 * s); g.poly([f(na), f(nc), f(nc), f(na)], [...p, (z - b) * s], [...q, (z - b) * s], [...P(r1 - b, c), z * s], [...P(r0 - b, a), z * s]); g.poly([0, 0, s], [...P(r0 - b, a), z * s], [...P(r1 - b, c), z * s], [...P(ri, c), z * s], [...P(ri, a), z * s]); }
    if (ri) g.poly([[...P(-1, a), 0], [...P(-1, c), 0], [...P(-1, c), 0], [...P(-1, a), 0]], [...P(ri, a), -z], [...P(ri, c), -z], [...P(ri, c), z], [...P(ri, a), z]);
  }
  return mat(g, dif);
}
const rect = (w, h) => [[-w / 2, -h / 2], [w / 2, -h / 2], [w / 2, h / 2], [-w / 2, h / 2]], made = {}, once = (k, f) => made[k] = made[k] || f();
const bar = (w, h, d, dif) => once("bar" + [w, h, d, dif], () => solid(rect(w, h), d, min(w, h, d) * .16, dif));
const disc = (r, ri, d, dif) => once("disc" + [r, ri, d, dif], () => round3(() => r, ri, d, min(d, r - ri) * .2, 40, dif));
const face = (w, h, tex, dif) => Object.assign({}, FACE, {tex: [Object.assign({}, FACE.tex[0], {im: tex, wt: 0, rt: 1, ws: 0, rs: 1})], mesh: [{fl: 0, pos: [-w / 2, -h / 2, 0, w / 2, -h / 2, 0, w / 2, h / 2, 0, -w / 2, h / 2, 0], nrm: [0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1], uv0: [0, 1, 1, 1, 1, 0, 0, 0], tri: [0, 1, 2, 0, 2, 3]}]}, dif ? {dif: [...dif, 255]} : {});
const RED = [190, 40, 34], DARK = [44, 44, 52], PALE = [255, 255, 255];
const numeral = i => KIT.scenes[M].models.MenMainCtlVi_Top[3].d[0].tex[0].tb[i + ",0"];   // Rumble's own 1 to 4

const cvs = im => { const [w, h, p] = KIT.pixels[im], c = mk(w, h), g = c.getContext("2d"), d = g.createImageData(w, h); d.data.set(p); g.putImageData(d, 0, 0); return c; };
// ---- controllers, drawn as Melee's is on its Rumble page (MenMainCtlVi, 172 x 112): even lines, a body you can see through, parts a little brighter
const AW = 1204, AH = 784;   // seven times that size
function pen(g, col, line) {   // each shape clears what is behind it, so nothing shows twice
  const c = a => `rgba(${col.map(v => round(v * 255))},${a})`, end = (a, w, lit) => { g.globalCompositeOperation = "destination-out"; g.fillStyle = "#000"; if (a !== null) g.fill(); g.globalCompositeOperation = "source-over"; if (a !== null) { g.fillStyle = lit ? `rgba(255,226,120,${a})` : c(a); g.fill(); } g.lineWidth = w || line; g.lineJoin = "round"; g.strokeStyle = lit ? "#fff" : c(1); g.stroke(); };
  return {
    path(s, a, w, lit) { const p = new Path2D(s); g.globalCompositeOperation = "destination-out"; g.fillStyle = "#000"; if (a !== null) g.fill(p); g.globalCompositeOperation = "source-over"; if (a !== null) { g.fillStyle = lit ? `rgba(255,226,120,${a})` : c(a); g.fill(p); } g.lineWidth = w || line; g.lineJoin = "round"; g.strokeStyle = lit ? "#fff" : c(1); g.stroke(p); },
    round(x, y, r, a, lit) { g.beginPath(); g.arc(x, y, r, 0, 7); end(a, 0, lit); }, box(x, y, w, h, r, a, lit) { g.beginPath(); g.roundRect(x, y, w, h, r); end(a, 0, lit); },
    gate(x, y, r) { g.beginPath(); for (let i = 0; i < 8; i++) g.lineTo(x + r * sin(i * PI / 4), y - r * cos(i * PI / 4)); g.closePath(); end(.2); },
    cross(x, y, r, w, lit) { const p = [[-w, -r], [w, -r], [w, -w], [r, -w], [r, w], [w, w], [w, r], [-w, r], [-w, w], [-r, w], [-r, -w], [-w, -w]]; g.beginPath(); p.forEach(q => g.lineTo(x + q[0], y + q[1])); g.closePath(); end(.5); for (const [i, dx, dy] of [[0, 0, -1], [1, 0, 1], [2, -1, 0], [3, 1, 0]]) if (lit && lit[i]) { g.beginPath(); g.rect(x + dx * (r + w) / 2 - (dx ? (r - w) / 2 : w), y + dy * (r + w) / 2 - (dy ? (r - w) / 2 : w), dx ? r - w : 2 * w, dy ? r - w : 2 * w); end(.95, 0, 1); } },
    word(s, x, y, h, lit) { const k = ink(s).c, w = k.width * h / k.height; g.globalCompositeOperation = "source-over"; g.drawImage(tinted(k, lit ? "#201400" : c(1)), x - w / 2, y - h / 2, w, h); },
  };
}
const BODY = "M130 150C250 50 430 5 610 5C790 5 970 50 1088 150C1160 200 1188 280 1188 352C1188 460 1120 550 1005 572C965 580 950 610 945 650C935 730 870 772 805 772C715 772 652 705 652 625C652 560 690 515 735 490C752 478 760 462 758 448C710 425 660 418 610 418C560 418 510 425 462 448C460 462 468 478 485 490C530 515 566 560 566 625C566 705 500 772 415 772C340 772 280 725 270 650C265 605 250 580 205 570C100 550 30 460 30 352C30 280 60 200 130 150Z";
// st: how far each part is pressed (0 to 1) by name, the sticks' places, and lit: the parts to show bright
function gamecube(g, col, st) {
  st = st || {}; const p = pen(g, col, 7), on = n => st.lit && st.lit.has(n), d = n => (st.press && st.press[n] || 0), sink = n => 1 - .12 * d(n), [sx, sy] = st.stick || [0, 0], [cx, cy] = st.c || [0, 0];
  p.path("M30 410C5 560 5 650 35 710C65 770 140 780 180 725C215 675 225 640 245 600L205 570C110 545 45 480 30 410Z", .27); p.path("M1188 410C1213 560 1213 650 1183 710C1153 770 1078 780 1038 725C1003 675 993 640 973 600L1013 570C1108 545 1173 480 1188 410Z", .27);
  g.save(); g.translate(0, 34 * max(d("LA") * .5, d("L"))); p.path("M125 165C130 60 190 20 240 20C285 20 310 38 335 60C250 85 180 115 125 165Z", on("L") || on("LA") ? .9 : .53, 0, on("L") || on("LA")); g.restore();
  g.save(); g.translate(0, 34 * max(d("RA") * .5, d("R"))); p.path("M1093 165C1088 60 1028 20 978 20C933 20 908 38 883 60C968 85 1038 115 1093 165Z", on("R") || on("RA") ? .9 : .53, 0, on("R") || on("RA")); g.restore();
  g.save(); g.translate(-6 * d("Z"), 14 * d("Z")); p.path("M880 40C1000 40 1110 95 1150 185L1172 265C1130 165 1010 85 880 62Z", on("Z") ? .95 : .4, 0, on("Z")); g.restore();
  p.path(BODY, .27); p.path("M100 185C240 85 430 45 610 45C790 45 980 85 1118 185", null); p.path("M165 158C330 90 468 200 468 352C468 385 462 420 462 448", null); p.path("M1053 158C890 90 750 200 750 352C750 385 758 420 758 448", null);
  p.round(243, 353, 155, .2); p.gate(243, 353, 102); p.round(243 + 40 * sx, 353 - 40 * sy, 75, on("stick") ? .95 : .53, on("stick")); p.round(243 + 40 * sx, 353 - 40 * sy, 46, null);
  p.gate(805, 625, 100); p.round(805 + 26 * cx, 625 - 26 * cy, 72, on("c") ? .95 : .45, on("c")); p.round(805 + 32 * cx, 625 - 32 * cy, 40, on("c") ? .95 : .53, on("c")); p.word("C", 805 + 32 * cx, 625 - 32 * cy, 44, on("c"));
  p.cross(428, 632, 88, 36, ["DU", "DD", "DL", "DR"].map(on));
  p.round(610, 352, 42 * sink("Start"), on("Start") ? .95 : .53, on("Start")); p.word("START", 610, 275, 38);
  p.round(985, 370, 78 * sink("A"), on("A") ? .95 : .53, on("A")); p.word("A", 985, 370, 74, on("A")); p.round(847, 407, 42 * sink("B"), on("B") ? .95 : .53, on("B")); p.word("B", 847, 407, 44, on("B"));
  const bean = (n, s, x, y, cx0, cy0) => { g.save(); g.translate(cx0, cy0); g.scale(sink(n), sink(n)); g.translate(-cx0, -cy0); p.path(s, on(n) ? .95 : .53, 0, on(n)); p.word(n, x, y, 44, on(n)); g.restore(); };
  bean("Y", "M870 265C880 215 925 192 970 192C1010 192 1022 215 1018 238C1012 262 985 262 955 262C925 262 920 285 905 293C885 302 865 292 870 265Z", 944, 228, 944, 240); bean("X", "M1070 250C1110 240 1155 275 1160 325C1163 365 1152 402 1122 402C1092 402 1096 375 1092 345C1088 315 1062 305 1060 280C1059 264 1062 254 1070 250Z", 1122, 322, 1112, 325);
  if (st.mods) st.mods.forEach((lit, i) => { p.round(430 + i * 90, -1, 30, lit ? .95 : .4, lit); });
}
const DEVICE = {
  gc: g_ => gamecube(...g_),
  xbox([g, col]) { modern(g, col, 0); }, ps([g, col]) { modern(g, col, 1); }, switch([g, col]) { modern(g, col, 2); },
  keyboard([g, col]) {
    const p = pen(g, col, 7); p.box(40, 180, 1124, 440, 36, .27); const w = 76; for (let r = 0; r < 4; r++) { const x0 = 72 + [0, 22, 40, 62][r], n = [14, 13, 13, 12][r]; for (let i = 0; i < n && x0 + i * w + 62 < 1140; i++) p.box(x0 + i * w, 208 + r * 80, 60, 62, 8, .5); }
    for (const [x, W] of [[72, 130], [214, 90], [316, 460], [788, 90], [890, 238]]) p.box(x, 528, W, 62, 8, .5);
  },
  box([g, col]) {   // the usual layout: four fingers each side, the thumbs below
    const p = pen(g, col, 7); p.box(30, 130, 1144, 530, 40, .27); for (const [x, y] of [[120, 330], [220, 265], [325, 245], [430, 285], [770, 285], [875, 245], [980, 265], [1085, 330], [785, 185], [890, 145 + 5], [995, 165], [1095, 225]]) p.round(x, y + 25, 42, .53);
    for (const [x, y] of [[395, 510], [480, 560], [725, 560], [810, 500], [725, 460], [640, 500], [895, 560]]) p.round(x, y, 42, .53); p.round(602, 260, 28, .53);
  },
};
function modern(g, col, kind) {
  const p = pen(g, col, 7), top = kind === 1 ? 170 : 150;
  p.path(`M250 ${top}C260 95 330 78 420 90L450 ${top}Z`, .53); p.path(`M954 ${top}C944 95 874 78 784 90L754 ${top}Z`, .53);
  p.path("M330 135C430 118 774 118 874 135C1000 145 1060 240 1108 420C1152 590 1165 715 1072 738C990 756 940 640 862 588C820 562 384 562 342 588C264 640 214 756 132 738C39 715 52 590 96 420C144 240 204 145 330 135Z", .27);
  const face = (x, y, d) => { for (const [i, dx, dy] of [[0, 0, 1], [1, 1, 0], [2, -1, 0], [3, 0, -1]]) { const X = x + dx * d, Y = y + dy * d; p.round(X, Y, 40, .53); if (kind === 1) { g.lineWidth = 6; g.beginPath(); if (i === 0) { g.moveTo(X - 14, Y - 14); g.lineTo(X + 14, Y + 14); g.moveTo(X + 14, Y - 14); g.lineTo(X - 14, Y + 14); } if (i === 1) g.arc(X, Y, 18, 0, 7); if (i === 2) g.rect(X - 15, Y - 15, 30, 30); if (i === 3) { g.moveTo(X, Y - 19); g.lineTo(X + 18, Y + 13); g.lineTo(X - 18, Y + 13); g.closePath(); } g.stroke(); } else p.word((kind ? "BAYX" : "ABXY")[i], X, Y, 44); } };
  const stick = (x, y) => { p.round(x, y, 78, .2); p.round(x, y, 54, .53); p.round(x, y, 34, null); };
  if (kind === 1) { p.cross(300, 300, 74, 26); face(905, 300, 76); stick(450, 455); stick(754, 455); p.box(452, 165, 300, 150, 20, .4); p.round(602, 400, 22, .53); p.box(405, 185, 18, 50, 9, .53); p.box(781, 185, 18, 50, 9, .53); }
  else { stick(300, 300); p.cross(448, 455, 74, 26); face(905, 300, 76); stick(756, 455); p.round(602, 215, 40, .53); if (kind) { p.box(478, 275, 46, 14, 7, .9); p.box(680, 275, 46, 14, 7, .9); p.box(696, 259, 14, 46, 7, .9); p.box(505, 360, 36, 36, 6, .4); p.round(680, 378, 20, .4); } else { p.round(520, 300, 22, .53); p.round(684, 300, 22, .53); } }
}
const device = (k, col) => once("dev" + k + col, () => { const c = mk(AW, AH), g = c.getContext("2d"); DEVICE[KINDS[k]]([g, col]); return picture(c, 344); });
const picture = (c, w) => { const q = mk(w, round(c.height * w / c.width)), g = q.getContext("2d"); g.imageSmoothingQuality = "high"; g.drawImage(c, 0, 0, q.width, q.height); return HSD.addTex(q.width, q.height, new Uint8Array(g.getImageData(0, 0, q.width, q.height).data.buffer)); };
const flat = (tex, x, y, w, h, col, o) => { const z = o && o.z || 17.65, [u0, v0, u1, v1] = o && o.uv || [0, 0, 1, 1]; HSD.quads(tex, [x - w, y + h, z, u0, v0, x + w, y + h, z, u1, v0, x + w, y - h, z, u1, v1, x - w, y + h, z, u0, v0, x + w, y - h, z, u1, v1, x - w, y - h, z, u0, v1], col, o && o.rgb ? {rgb: 1} : undefined); };
const CREAM = [.93, .93, .72, 1], edge = (x0, x1, y0, y1, col, t) => { t = t || .055; flat(-1, (x0 + x1) / 2, y1, (x1 - x0) / 2 + t, t, col); flat(-1, (x0 + x1) / 2, y0, (x1 - x0) / 2 + t, t, col); flat(-1, x0, (y0 + y1) / 2, t, (y1 - y0) / 2, col); flat(-1, x1, (y0 + y1) / 2, t, (y1 - y0) / 2, col); };
const refresh = (id, c) => { gl.bindTexture(gl.TEXTURE_2D, HSD.tex[id].t); gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, gl.UNSIGNED_BYTE, c); };
// ---- parts of the page
const joint = (p, t, d, o) => Object.assign({p, fl: 8, r: [0, 0, 0], s: [1, 1, 1], t, d: d || []}, o);
function setup() {
  const s = KIT.scenes[M]; s.full = true;
  s.lights.forEach(l => { if ((l.fl & 3) === 2) l.k = .000337; });
  s.lights[1].c = [0xF0, 0xC8, 0x5A, 255];   // Options' colour (mn_804D4B5C)
  makePictures();
  const df = s.models.MenMainConDf_Top, D = df[4].d, cv = i => { const [w, h, p] = KIT.pixels[i], c = mk(w, h), g = c.getContext("2d"), d = g.createImageData(w, h); d.data.set(p); g.putImageData(d, 0, 0); return c; }; FACE = df[7].d[0]; GOLD = df[7].d[1];
  HSD.scene(KIT.camera);
}

// ---- text, as HSD_SisLib lays it at z 17: x, y in units, k units a pixel
function text(s, x, y, w, o) {
  o = o || {}; const sc = [o.sc || .7, o.sc || .7], u = .0521, z = o.z || 17, fit = SIS.width(s, {sc}) > w / u ? 1 : 0, a = [];
  for (const [x0, y0, x1, y1, u0, v0, u1, v1] of SIS.quads(s, {x: 0, y: 0, bw: w / u, al: o.al === undefined ? 1 : o.al, fit, sc})) { const X = q => x + q * u - (fit ? .06 : 0), Y = q => y - q * u, A = [X(x0), Y(y0), z, u0, v0], B = [X(x1), Y(y0), z, u1, v0], C = [X(x1), Y(y1), z, u1, v1], D = [X(x0), Y(y1), z, u0, v1]; a.push(...A, ...B, ...C, ...A, ...C, ...D); }
  HSD.quads(FONT, a, o.col || [.75, .75, .75, 1]);
}
const say = s => text(s, -9.5, -9.1, 19);

// ---- the pages
// a lamp with any word in it, no wider than most. dead: dark
function sign(s, x, y, most, h, on, dead, red) {
  const key = "sign" + s + !!dead + !!red, L = pic[key] = pic[key] || (() => { const k = ink(s), w = min(480, max(130, k.w * 6.4 + 40)), c = mk(512, 136), g = c.getContext("2d"), X = 256 - w / 2, glowing = red ? "200,30,24" : "0,140,0";
    if (!dead) { g.shadowColor = `rgb(${glowing})`; g.shadowBlur = 16; g.fillStyle = `rgb(${glowing})`; for (let i = 0; i < 2; i++) g.fillRect(X, 26, w, 84); g.shadowBlur = 0; } else { g.fillStyle = "#000"; g.fillRect(X, 26, w, 84); } g.drawImage(tinted(k.c, dead ? "rgb(120,120,120)" : "#000"), 256 - (w - 34) / 2, 36, w - 34, 64); return {t: HSD.addTex(512, 136, new Uint8Array(g.getImageData(0, 0, 512, 136).data.buffer)), w}; })();
  const half = min(most, h * 512 / 136 * L.w / 512); flat(L.t, x, y, half * 512 / L.w, h, [on, on, on, 1], {rgb: 1}); return half;
}
const line = (x0, y0, x1, y1, w, col, z) => { const d = Math.hypot(x1 - x0, y1 - y0) || 1, a = -(y1 - y0) / d * w, b = (x1 - x0) / d * w; z = z || 17.6; HSD.quads(-1, [x0 + a, y0 + b, z, 0, 0, x1 + a, y1 + b, z, 1, 0, x1 - a, y1 - b, z, 1, 1, x0 + a, y0 + b, z, 0, 0, x1 - a, y1 - b, z, 1, 1, x0 - a, y0 - b, z, 0, 1], col); };
const redX = (x, y, s) => HSD.draw(KIT.scenes[M].models.MenMainCtlVi_Top, {f: 20, t: [x, y, 17.7], s: [s, s, s], hide: new Set([2, 3]), hd: new Set(["0,0", "1,0"])});   // Melee's own, for no controller
const M_ = {};
const PUSH = {SU: [0, 1], SD: [0, -1], SL: [-1, 0], SR: [1, 0], CU: [0, 1], CD: [0, -1], CL: [-1, 0], CR: [1, 0]};
const BOX = {ModX: [59 / 80, 25 / 80], ModY: [25 / 80, 59 / 80]};   // a diagonal with a mod held (box_melee.h)
let padC, padT, padK; const paintPad = (col, st) => { const key = JSON.stringify([col, st.press, [...st.lit || []], st.stick, st.c]); if (key === padK) return padT; padK = key; if (!padC) { padC = mk(1024, 667); padT = HSD.addTex(1024, 667, null); } const g = padC.getContext("2d"); g.setTransform(1, 0, 0, 1, 0, 0); g.globalCompositeOperation = "source-over"; g.clearRect(0, 0, 1024, 667); g.setTransform(1024 / AW, 0, 0, 1024 / AW, 0, 0); gamecube(g, col, st); refresh(padT, padC); return padT; };
function pressing(a, q) {   // how the drawn controller looks with one action pressed q deep
  const st = {press: {[a]: q}, lit: new Set([a])}, v = PUSH[a]; if (v) { const cs = a[0] === "C"; st.lit = new Set([cs ? "c" : "stick"]); st[cs ? "c" : "stick"] = v.map(t => t * q); } return st;
}
const label = r => ({L: "L click", R: "R click", LA: "L light", RA: "R light", Start: "START", StickMod: "Modifier", ModX: "Mod X", ModY: "Mod Y", Light: "Light", Mid: "Mid"})[r.act] || (r.act.length === 1 ? r.act : ({D: "D-pad ", S: "Stick ", C: "C "})[r.act[0]] + ({U: "up", D: "down", L: "left", R: "right"})[r.act[1]]);
// Melee's page: MenMainConVi with a MenMainCtlVi for each port, a MenMainOnoffVi for each name, and its cursor (mnvibration.c)
const RB = {on: [1, 0, 0, 0], mode: [0, 0, 0, 0], row: 0, top: 0, at: [99, 99, 99, 99], names: [["ACE", 1], ["ZAP", 0], ["KIWI", 1], ["ROOK", 1], ["DASH", 0], ["PLUM", 1], ["NOVA", 0], ["FERN", 1], ["OTTO", 0], ["BYTE", 1]]};
const ctl = i => once("ctl" + i, () => KIT.scenes[M].models.MenMainCtlVi_Top.map((j, n) => n !== 1 ? j : Object.assign({}, j, {d: [Object.assign({}, j.d[0], {an: null, dif: PORTC[i].map(v => round(v * 255)).concat(255)})]})));
function rumblePage(t, leavingT) {
  const go = leavingT !== undefined, f = go ? 50 + leavingT : min(20, t), m = KIT.scenes[M].models.MenMainConVi_Top, plug = P4.map(r => r.d.k > 0 && here(r.d)), hide = new Set(), jf = {}, P = {0: 22, 1: 21, 2: 20, 3: 19};
  for (let i = 0; i < 4; i++) { jf[P[i]] = RB.mode[i]; if (!plug[i] || !go && t < 10 + i || go) hide.add(P[i]); } const o = {f, jf, hide}, X = HSD.pose(m, o).X; HSD.draw(m, o); if (go) return;
  for (let i = 0; i < 4; i++) { if (t < 10 + i) continue; const q = X[23].slice(); q[12] += (X[24][12] - X[23][12]) * i; HSD.draw(plug[i] ? ctl(i) : KIT.scenes[M].models.MenMainCtlVi_Top, {f: 0, root: q, jf: plug[i] ? {1: RB.on[i] ? t % 14 : 0, 2: RB.on[i], 3: i + 1} : {1: 20, 2: 20, 3: 20}}); }
  if (t < 14) return; const dy = X[18][13] - X[17][13];
  for (let i = 0; i < min(8, RB.names.length); i++) { const q = X[17].slice(); q[13] += dy * i; const [n, on] = RB.names[RB.top + i]; HSD.draw(KIT.scenes[M].models.MenMainOnoffVi_Top, {f: on, root: q}); text(n, q[12] - .4, q[13] + .5, 6, {sc: .03 / .0521}); if (i === RB.row) HSD.draw(KIT.scenes[M].models.MenMainCursorVi_Top, {f: 0, root: q}); }
}
function rumblePress(b, who) {
  const i = (who || 1) - 1; if (S.at < 20 || i > 3) return; if (b === "a") { if (RB.mode[i]) RB.names[RB.top + RB.row][1] ^= 1; else { RB.on[i] ^= 1; buzz(RB.on[i]); } return; }
  if (b === "left") RB.mode[i] = 0; if (b === "right") RB.mode[i] = 1; if (!RB.mode[i]) return; const n = RB.names.length; if (b === "up") RB.row ? RB.row-- : RB.top && RB.top--; if (b === "down") RB.row < min(7, n - 1) ? RB.row++ : RB.top + 8 < n && RB.top++;
}
const buzz = on => { for (const p of navigator.getGamepads ? navigator.getGamepads() : []) if (p && p.vibrationActuator && on) p.vibrationActuator.playEffect("dual-rumble", {duration: 250, strongMagnitude: .8, weakMagnitude: .5}).catch(() => {}); };
// a button's cap, as the controller has it
const BEAN = {X: 1, Y: 1};
const capTex = (n, lit) => once("cap" + n + lit, () => { const c = mk(320, 320), g = c.getContext("2d"), col = lit ? [1, .86, .42] : [.82, .82, .88], p = pen(g, col, 9), t = {START: "START"}[n] || n;
  if (n.startsWith("D-")) { p.cross(160, 160, 128, 48, ["D-UP", "D-DOWN", "D-LEFT", "D-RIGHT"].map(d => d === n)); }
  else if (n === "L" || n === "R") { p.path(n === "L" ? "M60 250C60 120 110 55 190 55C250 55 280 110 280 160C200 175 120 205 60 250Z" : "M260 250C260 120 210 55 130 55C70 55 40 110 40 160C120 175 200 205 260 250Z", .5); p.word(n, n === "L" ? 178 : 142, 132, 78); }
  else if (n === "Z") { p.box(36, 100, 248, 110, 40, .5); p.word("Z", 160, 155, 78); } else if (n === "X" || n === "Y") { p.box(84, 40, 152, 240, 74, .5); p.word(n, 160, 160, 92); }
  else { p.round(160, 160, n === "A" ? 126 : n === "START" ? 92 : 100, .5); p.word(t, 160, 160, n === "START" ? 34 : 104); } return HSD.addTex(320, 320, new Uint8Array(g.getImageData(0, 0, 320, 320).data.buffer)); });

// ---- our pages, from Rumble's parts: its frames and their cream, its controllers (turned the right way up, as they are held), cords, numbers, lamps, ruled names and orange cursor.
// Its times too: the frames come up in frames 5 to 10, what is in them is there from frame 10 on, one frame after the other (mnvibration.c)
const RIM = [1, 1, .8, 1], VI = n => KIT.scenes[M].models["MenMain" + n + "_Top"], up = t => MO.rise(t - 5);
const held = (tex, x, y, w, col, z) => flat(tex, x, y, w, w * AH / AW, col || [1, 1, 1, 1], {rgb: 1, z: z || 17.7}), TALL = AH / AW;   // the right way up, w half its width
const CORD = [.27, .27, .27, 1];
const frame = (x0, x1, y0, y1, t, col) => { const y = lerp(y0, y1, up(t)); if (t >= 5) { flat(-1, (x0 + x1) / 2, (y0 + y) / 2, (x1 - x0) / 2, (y - y0) / 2, [0, 0, 0, .28]); edge(x0, x1, y0, y, col || RIM, .05); } };
const cursorAt = (x0, x1, y0, y1) => HSD.draw(VI("CursorVi"), {f: 0, t: [x0 + .9 * (x1 - x0) / 5.22, (y0 + y1) / 2, 17.62], s: [(x1 - x0) / 5.22, (y1 - y0) / 1.2, 1]});
const heading = (s, x, y, w) => flat(side(s), x, y, w || 3.2, .46, [.62, .62, .62, 1]);
const names = (s, x, y, w, col, k, al) => text(s, x, y + .5, w, {sc: k || .576, col: col || [.8, .8, .8, 1], z: 17.75, al: al || 0});
const cord = (...p) => { for (let i = 0; i + 3 < p.length; i += 2) line(p[i], p[i + 1], p[i + 2], p[i + 3], .07, S.cordCol || CORD, 17.64); };
// a line of Rumble's table: a name, and its lamp in the cell beside it
function entry(r, x0, x1, y, h, name, sel, o) {
  o = o || {}; const cw = o.cell || 3.4, right = o.right !== false, c0 = right ? x1 - cw : x0, n0 = right ? x0 : x0 + cw, n1 = right ? x1 - cw : x1, on = o.on || 1, nudge = sel ? 2.4 * MO.shiver(S.no) : 0; S.boxes[r.id] = [x0, x1, y - h, y + h];
  if (sel) cursorAt(n0, n1, y - h, y + h); names(name, n0 + .3 + nudge, y, n1 - n0 - .5, [.85 * on, .85 * on, .85 * on, 1]); const s = o.lamp || val(r); if (!o.blink) sign(s, c0 + cw / 2, y, cw / 2 - .12, h * .78 * (sel ? min(1.2, MO.bump(r.k)) : 1), on, s === "OFF" || s === "NONE" || s === "--", o.red);
  flat(-1, (x0 + x1) / 2, y - h, (x1 - x0) / 2, .04, RIM); flat(-1, right ? c0 : x0 + cw, y, .04, h, RIM);
}

// Ports: the front of the console, and four controllers hanging from it by their cords; what is in no port lies on the shelf below. A picks one up, cord and all
const PX = i => -9.98 + 6.65 * i, PY = 1.95, LX = j => (j - (loose().length - 1) / 2) * 4.38, LY = -3.55, PW = 2.5, LW = 1.62;
const consoleTex = () => once("console", () => { const c = mk(2080, 170), g = c.getContext("2d"), p = pen(g, [.8, .8, .86], 5); p.path("M40 140L70 164H2010L2040 140", .1); p.box(6, 6, 2068, 136, 34, .16); for (let i = 0; i < 4; i++) { const x = (PX(i) + 13.1) / 26.2 * 2080, y = 74; p.round(x, y, 56, .22); p.round(x, y, 41, null); g.beginPath(); for (const [a, b] of [[-16, -13], [0, -13], [16, -13], [-16, 9], [0, 9], [16, 9]]) { g.moveTo(x + a + 5, y + b); g.arc(x + a, y + b, 5, 0, 7); } g.lineWidth = 4; g.stroke(); } return HSD.addTex(2080, 170, new Uint8Array(g.getImageData(0, 0, 2080, 170).data.buffer)); });
const SOCKY = 6.17;
M_.ports = t => {
  const f = min(1, max(0, (t - 5) / 5)), aim = S.hold ? [1, .72, .16, 1] : RIM; if (f > 0) { flat(consoleTex(), 0, 6.05, 13.1, 1.07 * f, [1, 1, 1, 1], {rgb: 1}); if (f >= 1) for (let i = 0; i < 4; i++) flat(numeral(i), PX(i) + 1.35, SOCKY, .5, .56, [...PORTC[i], 1]); }
  for (let i = 0; i < 4; i++) { const r = P4[i], sel = r === S.row, x = PX(i); S.boxes[r.id] = [x - 3.15, x + 3.15, -1.35, 4.65]; frame(x - 3.15, x + 3.15, -1.35, 4.65, t, sel ? aim : RIM); if (t < 10 + i) continue;
    if (sel) { cursorAt(x - 3.1, x + 3.1, -1.3, -.2); if (!S.hold) mark(x, -1.4); } if (r.d.k) sign(lampOf(r.d), x, -.75, 2.4, .5 * min(1.15, MO.bump(r.k)), 1, !here(r.d)); else if (r === nextPort() && loose().length) { sign("NEXT", x, -.75, 1.7, .5, 1, T % 60 > 40); names("Press a button", x - 2.9, 1.7, 5.8, GREY, .5, .5); } else sign("FREE", x, -.75, 1.7, .5, 1, 1); }
  heading("NOT IN USE", 0, -2.02, 2.9); frame(-13.13, 13.13, -5.7, -2.35, t, S.hold && S.row.loose !== undefined ? aim : RIM);
  if (t >= 12 && !loose().length) names("Every controller plugged in has a port.", -9, -4, 18, GREY, .56, .5);
  if (t < 10) { for (const id in moves) if (id.startsWith("pad")) delete moves[id]; return; } const all = [...P4.filter(r => r.d.k).map(r => [r.d, r.port, r]), ...loose().map((d, j) => [d, 4 + j, R["l" + j]])], inHand = S.hold && S.hold.d;
  all.sort((a, b) => (inHand && same(a[0], inHand)) - (inHand && same(b[0], inHand)));
  for (const [d, at, r] of all) {
    const id = "pad" + devKey(d), port = at < 4, ok = here(d), up_ = inHand && same(d, inHand), sel = r === S.row, X = move(id + "x", port ? PX(at) : LX(at - 4), 5, MO.rise), Y = move(id + "y", (port ? PY : LY) - (up_ && port ? .5 : 0), 5, MO.rise), w = move(id + "s", port || up_ ? port ? PW : 1.8 : LW, 5, MO.rise), out = move(id + "l", up_ || !port ? 1 : 0, 5, MO.rise);
    if (t < 10 + min(at, 6)) continue; const wag = ok && r.k < 14 && !up_ ? MO.shiver(r.k) * 2 : 0, nudge = sel ? 2.4 * MO.shiver(S.no) : 0, col = !ok ? [.5, .5, .5] : port || up_ && S.row.port !== undefined ? PORTC[port ? at : 0] : [.78, .78, .84], top = Y + w * TALL - .1;
    if (out < .02 && port) { cord(X, top, X, SOCKY); flat(-1, X, SOCKY, .27, .27, [.24, .24, .27, 1], {z: 17.66}); flat(-1, X, SOCKY, .18, .18, [...col, 1], {z: 17.67}); }
    else if (port) { cord(X, top, X, SOCKY - 1.5); flat(-1, X, SOCKY - 1.32, .17, .22, [.4, .4, .44, 1], {z: 17.66}); flat(-1, X, SOCKY - 1.02, .1, .1, [.7, .7, .74, 1], {z: 17.66}); }
    else { const q = X + w * 1.12, y = Y + w * TALL * .5; cord(X, top - .06, X, top + .16, q, top + .16, q, y); flat(-1, q, y - .16, .15, .18, [.4, .4, .44, 1], {z: 17.66}); flat(-1, q, y - .4, .08, .08, [.7, .7, .74, 1], {z: 17.66}); }
    held(device(d.k, col), X + nudge, Y + wag, w); if (!ok) redX(X, Y, 1.05);
    if (!port) { S.boxes[r.id] = [X - 2.1, X + 2.1, -5.7, -2.35]; if (sel) { cursorAt(X - 2.1, X + 2.1, -5.62, -4.72); if (!S.hold) mark(X, -5.72); } sign(lampOf(d), X, -5.17, 1.9, .4, 1, 0); }
  }
  if (t >= 14) { flat(-1, 0, -6.72, 13.13, .5, [0, 0, 0, .28]); edge(-13.13, 13.13, -7.22, -6.22, RIM, .05); entry(R.back, -13.13, 13.13, -6.72, .48, "Controllers work behind other windows", S.row === R.back, {cell: 3.4}); }
};
const mark = (x, y) => flat(VI("ConVi")[22].d[0].tex[0].im, x, y - .1, .56 * MO.pulse(T), .45 * MO.pulse(T), [1, 1, 1, 1], {rgb: 1, uv: [0, 0, .36, 1], z: 17.9});   // Rumble's arrow, without its P1
const tagArrow = (i, x, y) => flat(VI("ConVi")[22 - i].d[0].tex[0].im, x, y, 1.57, .45, [1, 1, 1, 1], {rgb: 1, z: 17.9});

// Mapping: one of Rumble's frames, twice the size, for the controller that pressed a button last; it controller presses the button the line in the tables is about,
// and under it that button and what the game gets from it
const stickCap = (c, dx, dy, lit) => once("cap" + c + dx + dy + lit, () => { const q = mk(320, 320), g = q.getContext("2d"), p = pen(g, lit ? [1, .86, .42] : [.82, .82, .88], 9); p.gate(160, 160, 140); p.round(160 + 46 * dx, 160 - 46 * dy, 84, .5); if (c) p.word("C", 160 + 46 * dx, 160 - 46 * dy, 74); else p.round(160 + 46 * dx, 160 - 46 * dy, 52, null); return HSD.addTex(320, 320, new Uint8Array(g.getImageData(0, 0, 320, 320).data.buffer)); });
const GAMECAP = {Start: "START", DU: "D-UP", DD: "D-DOWN", DL: "D-LEFT", DR: "D-RIGHT", LA: "L", RA: "R"}, gameCap = a => /^[SC][UDLR]$/.test(a) ? stickCap(a[0] === "C", PUSH[a][0], PUSH[a][1], 1) : /^Mod/.test(a) ? stickCap(0, ...BOX[a], 1) : a === "Light" || a === "Mid" ? capTex("R", 1) : capTex(GAMECAP[a] || a, 1);
M_.buttons = t => {
  const which = PG(); if (which !== "b") return which === "s" ? sticksPage(t) : which === "t" ? triggersPage(t) : boxPage(t);
  const r = S.row, cap = S.cap, i = R.port.v, d = PORT(), c = d.k ? PORTC[i] : [.5, .5, .5], w = 4.05, y = 2.6 + (R.port.k > 2 && R.port.k < 17 ? 2 * MO.shiver(R.port.k - 3) : 0);
  frame(-4.4, 4.4, -7.2, 7.1, t, RIM); for (const x of [-8.95, 8.95]) heading("BUTTON", x, 7.25, 2.8);
  if (t >= 10) {
    const q = r.act ? (cap ? .5 + .5 * MO.spark(S.capAt % 50) : S.on < 6 ? MO.push(S.on) * .5 + .5 : 1) : 0, st = r.act ? pressing(r.act, q) : {}; if (S.no < 13 && r.act) st.press = {};
    cord(0, y + w * TALL - .1, 0, 7.1); flat(numeral(i), -3.5, 6.2, .55, .62, [...PORTC[i], 1]); if (R.port.k > 2) held(paintPad(c, st), 0, y, w); if (!d.k) redX(0, y, 2);
    if (r.act && d.k) { const n = table(d)[r.act]; flat(side("CONTROLLER"), -2.3, -1.05, 1.6, .3, [.62, .62, .62, 1]); flat(side("GAME"), 2.5, -1.05, 1.1, .3, [.62, .62, .62, 1]); cap ? S.capAt % 40 <= 25 && sign("PRESS", -2.3, -2.95, 1.7, .55, 1, 0, 1) : capKnown(n) ? flat(capTex(n, ""), -2.3, -2.95, 1.35, 1.35, [1, 1, 1, 1], {rgb: 1}) : sign(n || "NONE", -2.3, -2.95, 1.75, .55, 1, !n);
      const k = cap ? 0 : MO.push(r.k); sideArrow(.3 + .3 * k, -2.95, .5, 1); flat(gameCap(r.act), 2.5, -2.95, 1.35, 1.35, [1, 1, 1, 1], {rgb: 1}); names(label(r), .7, -4.65, 3.6, GREY, .5, .5); if (!cap && pads(d) && travels(d, n)) depthBar(-2.3, -4.65, 1.5, d, n, r.act); }
    flat(-1, 0, -5.4, 4.4, .04, RIM); sign(lampOf(d), 0, -6.3, 2.6, .56 * min(1.15, MO.bump(R.port.k)), 1, !d.k);
  }
  for (const w of [-1, 1]) {
    const x0 = w < 0 ? -13.3 : 4.65, x1 = x0 + 8.65, L = live("buttons").filter(b => b.act && b.col === w), h = .76; frame(x0, x1, -7.2, 6.48, t); if (t < 14 || !d.k) continue;
    for (const [i, b] of L.entries()) { const s = b === r; b.line = i; entry(b, x0, x1, 5.72 - 2 * h * b.line, h, label(b), s, {right: w > 0 ? false : true, on: cap && !s ? .35 : 1, lamp: cap && s ? "PRESS" : undefined, red: cap && s, blink: cap && s && S.capAt % 40 > 25}); }
    const b = w < 0 ? (pads(d) ? R.page : null) : R.reset; if (b) { const y = -7.2 + h; flat(-1, (x0 + x1) / 2, y + h, (x1 - x0) / 2, .04, RIM); entry(b, x0, x1, y, h, b === R.page ? "List" : "All as at first", b === r, {right: w < 0, on: cap ? .35 : 1}); }
  }
};
const capKnown = n => /^([ABXYZLR]|START|D-(UP|DOWN|LEFT|RIGHT))$/.test(n || "");
const holdArrows = (x0, x1, y, r, s) => { for (const w of [-1, 1]) sideArrow((w < 0 ? x0 : x1) + w * (r.way === w ? .25 * MO.push(r.k) : 0), y, s || .32, w); };

// Shortcuts: a controller with its buttons held, wired to what they bring up
const screenTex = (id, n) => once("scr" + id + n, () => { const c = mk(620, 460), g = c.getContext("2d"), on = n >= 0, p = pen(g, on ? [.86, .86, .92] : [.42, .42, .46], 6);
  if (id === "menu") { p.box(10, 10, 600, 400, 30, .2); p.box(44, 44, 532, 300, 12, .12); p.round(560, 378, 11, on ? .9 : .2); p.path("M230 410L210 450H410L390 410", .2); if (n > 0) { p.box(150, 64 + (4 - n) * 50, 320, 60 + n * 50 - 20, 10, .3); for (let i = 0; i < n; i++) p.box(172, 84 + (4 - n) * 50 + i * 50, 276, 32, 5, i ? .3 : .95, i === 0); } else if (on) { p.path("M130 270H490L430 312H190Z", .5); p.box(170, 205, 84, 9, 4, .5); p.box(366, 205, 84, 9, 4, .5); p.box(268, 145, 84, 9, 4, .5); } }
  else { p.box(10, 150, 600, 220, 12, .2); for (let i = 0; i < 10; i++) { p.box(28 + i * 59, 164, 30, 22, 4, .5); p.box(28 + i * 59, 334, 30, 22, 4, .5); } for (let i = 0; i < 4; i++) p.box(24 + i * 146, 200, 134, 120, 6, on && i === 2 && n > 0 ? .5 : .16); if (n > 0) { const y = [0, 0, 40, 80, 120][n]; p.path(`M382 260V${140 - y}`, null, 9, 1); p.path(`M382 ${140 - y}L490 ${175 - y}L382 ${210 - y}Z`, .95, 6, 1); } }
  return HSD.addTex(620, 460, new Uint8Array(g.getImageData(0, 0, 620, 460).data.buffer)); });
const SAY = {"D-UP": "D-pad up", "D-DOWN": "D-pad down", "D-LEFT": "D-pad left", "D-RIGHT": "D-pad right"}, ACTOF = {START: "Start", "D-UP": "DU", "D-DOWN": "DD", "D-LEFT": "DL", "D-RIGHT": "DR"};
let heldPads = {}; const comboPad = (id, col, keys, q) => { const h = heldPads[id] = heldPads[id] || (() => { const c = mk(602, 392); return {c, t: HSD.addTex(602, 392, null), k: ""}; })(), k = col + keys.join() + q; if (h.k !== k) { h.k = k; const g = h.c.getContext("2d"), st = {press: {}, lit: new Set()}; for (const n of keys) { const a = ACTOF[n] || n; st.press[a] = q; if (q > 0) st.lit.add(a); } g.setTransform(1, 0, 0, 1, 0, 0); g.globalCompositeOperation = "source-over"; g.clearRect(0, 0, 602, 392); g.setTransform(.5, 0, 0, .5, 0, 0); gamecube(g, col, st); refresh(h.t, h.c); } return h.t; };
M_.shortcuts = t => {
  for (const [id, x, word] of [["menu", -6.75, "MENU"], ["clip", 6.75, "CLIP"]]) {
    const r = R[id], b = R[id + "keys"], rec = S.rec && S.rec.r === b, x0 = x - 6.45, x1 = x + 6.45, dimmed = S.rec && !rec ? .35 : 1; heading(word, x, 7.25, 2.4); frame(x0, x1, -7.2, 6.45, t); if (t < 10) continue;
    const c = (T + (id === "clip" ? 50 : 0)) % 200, act = r.v && !S.rec ? c : 0, q = rec ? 1 : act >= 20 && act < 60 ? 1 : 0, n = !r.v ? -1 : act < 24 ? 0 : act < 28 ? act - 23 : act < 150 ? 4 : act < 154 ? 154 - act : 0, keys = rec ? [...S.rec.peak] : b.keys;
    const px = x - 3.2, tx = x + 3.15, w = 2.95, py = .55, land = id === "menu" ? tx : tx - 1.95, foot_ = id === "menu" ? 3.05 : 1.55, hi = 5.35; S.cordCol = r.v ? [.45, .45, .5, 1] : [.22, .22, .24, 1]; const y0 = py + w * TALL - .1;
    r.v ? cord(px, y0, px, hi, land, hi, land, foot_) : (cord(px, y0, px, hi, px + 1.7, hi), cord(px + 2.7, hi, land, hi, land, foot_)); S.cordCol = null;
    held(comboPad(id, r.v || rec ? [.86, .86, .92] : [.42, .42, .46], keys, q), px, py + (b.k < 14 ? MO.shiver(b.k) * 2 : 0), w); flat(screenTex(id, n), tx, .75, 3.05, 2.27, [1, 1, 1, 1], {rgb: 1});
    if (t < 14) continue; const h = .98; flat(-1, x, -7.2 + 4 * h, 6.45, .04, RIM);
    const y = -7.2 + 3 * h, sel = S.row === b, word_ = rec ? (keys.length ? keys.map(n => SAY[n] || n).join(" + ") : "") : b.keys.map(n => SAY[n] || n).join(" + "); S.boxes[b.id] = [x0, x1, y - h, y + h]; if (sel) cursorAt(x0, x1, y - h, y + h); names(word_, x0 + .3 + (sel ? 2.4 * MO.shiver(S.no) : 0), y, 12.3, [dimmed * .9, dimmed * .9, dimmed * .9, 1], .72, .5); if (rec && !keys.length && S.rec.t % 40 < 25) sign("HOLD", x, y, 2.2, .7, 1, 0, 1); flat(-1, x, y - h, 6.45, .04, RIM);
    entry(r, x0, x1, -7.2 + h, h, id === "menu" ? "Opens the menu" : "Marks a clip", S.row === r, {cell: 3.8, on: dimmed});
  }
};
const sideArrow = (x, y, s, w) => { const z = 17.9, a = [x - w * s, y + s, z, 0, 1], b = [x + w * s, y + s, z, 0, 0], c = [x + w * s, y - s, z, .36, 0], d = [x - w * s, y - s, z, .36, 1]; HSD.quads(VI("ConVi")[22].d[0].tex[0].im, [...a, ...b, ...c, ...a, ...c, ...d], [1, 1, 1, 1], {rgb: 1}); };   // the same arrow, on its side
// ---- Mapping, as precise as Dolphin's (GCPadEmu, AnalogStick, MixedTriggers, StickGate): each direction of a stick mapped by itself, and what the
// controller gives turned into what the game gets, drawn live. The dead zone, the range, where a trigger clicks and how high it goes are the
// port's own (input_bindings.h); calibrating a stick, and where a trigger starts, are Dolphin's and new.
const oct = a => { const s = PI / 4, q = ((a % s) + s) % s; return cos(PI / 8) / cos(q - PI / 8); };   // the gate's edge that way, 1 at its corners
const PADX = {s: -6.75, c: 6.75}, PADY = 1.95, PADR = 2.4;
function rawStick(w) {   // where the stick is, -1 to 1. No controller here: the arrow keys, or the mouse on the gate, push a stand-in whose edge is not even
  if (IN.real) return w === "s" ? IN.raw.slice(0, 2) : IN.raw.slice(2, 4); const k = b => isDown(b) ? 1 : 0; let v = w === "s" ? [k("right") - k("left"), k("up") - k("down")] : [0, 0];
  if (IN.mouse && S.page === "buttons" && !S.full && PG() === "s") { const q = [(IN.mouse[0] - PADX[w]) / PADR, (IN.mouse[1] - PADY) / PADR]; if (Math.hypot(...q) < 1.6) v = q; }
  const n = Math.hypot(...v), a = Math.atan2(v[1], v[0]), r = min(1, n) * (.88 + .06 * cos(3 * a + 1)); return [.02 + r * cos(a), -.015 + r * sin(a)];
}
function strengths(d) {   // how far each of the controller's inputs is pressed, 0 to 1, by the controller's own names
  const o = {}, add = (n, v) => { if (n) o[n] = max(o[n] || 0, v); }; for (const b of ["a", "b", "x", "y", "z", "l", "r", "start", "lb", "ls", "rs"]) if (isDown(b)) add(RAW[KINDS[d.k]][b], IN.real && (b === "l" || b === "r") && isTrig(d, RAW[KINDS[d.k]][b]) ? 0 : 1);
  for (const b of ["dup", "ddown", "dleft", "dright"]) if (isDown(b)) add(rawName(d, b.slice(1)), 1); if (IN.real) for (const [b, v] of [["l", IN.lt], ["r", IN.rt]]) if (isTrig(d, RAW[KINDS[d.k]][b])) add(RAW[KINDS[d.k]][b], v);
  if (!IN.real && IN.mouse && S.page === "buttons" && !S.full && PG() === "t") for (const [b, x] of [["l", PADX.s], ["r", PADX.c]]) if (abs(IN.mouse[0] - x) < 6.4 && IN.mouse[1] > -2.4) add(RAW[KINDS[d.k]][b], isTrig(d, RAW[KINDS[d.k]][b]) ? clamp((BAR1 - IN.mouse[1]) / (BAR1 - BAR0), 0, 1) : 1);   // pulled down, as a trigger is
  for (const [w, n] of [["s", "LS "], ["c", "RS "]]) { const [x, y] = rawStick(w); add(n + "RIGHT", max(0, x)); add(n + "LEFT", max(0, -x)); add(n + "UP", max(0, y)); add(n + "DOWN", max(0, -y)); } return o;
}
const edgeAt = (data, a) => { const n = data.length, p = ((a / (2 * PI)) % 1 + 1) % 1 * n, i = floor(p) % n, j = (i + 1) % n, P = k => [data[k] * cos(k * 2 * PI / n), data[k] * sin(k * 2 * PI / n)], v = cross_([cos(a), sin(a)], P(i), P(j)); return v === null ? data[i] : v; };
function cross_(d, p, q) { const s = [q[0] - p[0], q[1] - p[1]], k = d[0] * s[1] - d[1] * s[0]; if (abs(k) < 1e-9) return null; const t = (p[0] * s[1] - p[1] * s[0]) / k, u = (p[0] * d[1] - p[1] * d[0]) / k; return t > 0 && u >= -1e-6 && u <= 1 + 1e-6 ? t : null; }   // how far along d the line from p to q is met
function shaped(d, w, v, mod) {   // the stick's own place to the game's: measured edge, dead zone, range, modifier
  const g = fine(d).gate[w]; let [x, y] = v; if (g) { x -= g.c[0]; y -= g.c[1]; const a = Math.atan2(y, x), k = oct(a) / max(.2, edgeAt(g.data, a)); x *= k; y *= k; } const n = Math.hypot(x, y); if (n > 1) { x /= n; y /= n; }
  if (min(1, n) < value(d, w + "dead")) return [0, 0]; const k = value(d, w + "range") * (mod ? value(d, "spush") : 1); return [x * k, y * k];
}
const limit = (d, a) => (fine(d).lv[a] || 78) / 100, deep = r => !!r && !!r.act && S.page === "buttons" && PG() === "b" && pads(PORT()) && travels(PORT(), table(PORT())[r.act]);
function pulled(d, t, o, T_) {   // one trigger: {raw, v: 0 to 1 for the game, full: clicked}
  const w = T_.toLowerCase(), n = t[T_ + "A"], raw = o[n] || 0, own = travels(d, n), top = own ? value(d, w + "top") : 1, c = t[T_], full = !!c && (travels(d, c) ? (o[c] || 0) >= value(d, w + "click") && !(c === n && top < 1) : !!o[c]);
  return {raw, full, v: full ? 1 : own ? raw < value(d, w + "start") ? 0 : min(raw, top) : raw ? value(d, w + "dep") : 0};
}
function readPad(d, t, st, v) {
  const o = strengths(d), names = new Set(Object.keys(o).filter(n => o[n] > .3)), acts = Object.keys(t).filter(a => t[a] && !PUSH[a] && !TR[a] && (o[t[a]] || 0) >= (travels(d, t[a]) ? limit(d, a) : .5)), S_ = a => o[t[a]] || 0; v.pull = {};
  for (const [T_, w] of [["L", "l"], ["R", "r"]]) { const q = v.pull[w] = pulled(d, t, o, T_); v[w] = q.v; if (q.full) acts.push(T_); if (q.v > .05) { acts.push(T_ + "A"); st.press[T_ + "A"] = q.v; st.lit.add(T_ + "A"); } }
  for (const [k, w, id] of [["S", "stick", "s"], ["C", "c", "c"]]) { st[w] = shaped(d, id, [S_(k + "R") - S_(k + "L"), S_(k + "U") - S_(k + "D")], id === "s" && acts.includes("StickMod")); for (const a of ["U", "D", "L", "R"]) if (S_(k + a) > .3) acts.push(k + a); if (Math.hypot(...st[w]) > .28) st.lit.add(w); }
  for (const a of acts) if (!PUSH[a] && a !== "LA" && a !== "RA") { st.press[a] = 1; st.lit.add(a); } return {d, st, v, names, acts, o};
}
const mine = () => { const was = S.testPort; S.testPort = R.port.v; const q = reading(R.port.v); S.testPort = was; return q; };   // the page's own controller, live

// calibrating a stick, as Dolphin does it: the middle, then the farthest it goes each of 32 ways, from the line between two readings
function roundTick() { const s = S.round, v = rawStick(s.w); s.t++; if (s.st !== "roll") return; const p = [v[0] - s.c[0], v[1] - s.c[1]], q = s.last || p; s.last = p; s.data = s.data.map((e, i) => { const a = i * 2 * PI / 32, k = cross_([cos(a), sin(a)], q, p); return k === null ? e : max(e, k); }); if (!s.full && s.data.every(e => e > .5)) { s.full = 1; s.fullAt = 0; } if (s.full) s.fullAt++; }
function roundPress(b) {
  const s = S.round; if (s.t < 10) return; if (b === "b") { S.round = null; S.cool = 8; return; } if (b !== "a" && b !== "start") return;
  if (s.st === "mid") { const v = rawStick(s.w); if (Math.hypot(...v) > .3) { S.no = 0; return; } s.c = v; s.st = "roll"; s.t = 0; return; } if (!s.full) { S.no = 0; return; } fine(PORT()).gate[s.w] = {c: s.c, data: s.data}; R[s.w + "round"].k = 0; S.round = null; S.cool = 8; note("Calibrated and saved.", "All the way is all the way now.");
}
const roundSays = () => { const s = S.round, its = s.w === "s" ? "control stick" : "C-stick"; return s.st === "mid" ? ["Let go of the " + its + ".", "A: Next   B: Cancel"] : s.full ? ["The ring is closed. Go around once more if you like.", "A: Save   B: Cancel"] : ["Roll the " + its + " around its edge.", "B: Cancel"]; };

const HALF = [["s", -13.2, -.3], ["c", .3, 13.2]], ringOf = (x, y, f, n, w, col, z) => { let p = f(0); for (let i = 1; i <= n; i++) { const q = f(i * 2 * PI / n); line(x + p[0], y + p[1], x + q[0], y + q[1], w, col, z); p = q; } }, polar = (a, r) => [r * cos(a), r * sin(a)];
const listed = (r, x0, x1, y, h, name, o) => { entry(r, x0, x1, y, h, name, r === S.row, Object.assign({cell: 2.95, on: S.cap || S.round ? .35 : 1}, o)); if (S.grab === r) holdArrows(x1 - 2.95 + .1, x1 - .1, y, r, .3); };
function dirLamp(r, x, y, w, h) {   // a direction's lamp, where that direction is
  S.boxes[r.id] = [x - w, x + w, y - h, y + h]; const cap = S.cap === r, on = S.round || S.cap && !cap ? .35 : 1, dx = r === S.row ? 2.4 * MO.shiver(S.no) : 0; if (r === S.row) cursorAt(x - w - .16, x + w + .16, y - h - .14, y + h + .14); if (cap) { if (S.capAt % 40 <= 25) sign("PRESS", x + dx, y, w, h, 1, 0, 1); } else { const s = r.lamp(); sign(s, x + dx, y, w, h * min(1.15, MO.bump(r.k)), on, s === "NONE"); }
}
const four4 = q => (q < 0 ? "-" : "") + abs(q).toFixed(4);
function sticksPage(t) {
  const d = PORT(), q = mine(), h = .76, c = PORTC[R.port.v];
  for (const [w, x0, x1] of HALF) {
    const x = PADX[w], K = w === "s" ? "S" : "C", s = S.round && S.round.w === w ? S.round : null, dimmed = S.round && !s ? .35 : 1; heading(w === "s" ? "CONTROL STICK" : "C STICK", x, 7.25, 3.6); frame(x0, x1, -7.2, 6.45, t); if (t < 12) continue;
    // the gate: its edge for the game, the range inside it, the dead zone in the middle, and the edge measured
    const lit = r => S.row === r && !S.round, G = [.62 * dimmed, .62 * dimmed, .68 * dimmed, 1], rg = value(d, w + "range"), dz = value(d, w + "dead"), g = s ? s.st === "roll" ? s : null : fine(d).gate[w]; line(x - PADR, PADY, x + PADR, PADY, .02, [.3, .3, .34, 1]); line(x, PADY - PADR, x, PADY + PADR, .02, [.3, .3, .34, 1]);
    ringOf(x, PADY, a => polar(a, PADR), 8, .045, G); if (rg < 1 || lit(R[w + "range"])) ringOf(x, PADY, a => polar(a, PADR * rg), 8, .05, lit(R[w + "range"]) ? [1, .86, .42, 1] : [...c, 1], 17.68);
    if (dz > 0) { dot(x, PADY, PADR * dz, "255,120,110", lit(R[w + "dead"]) ? .5 : .28, 17.66); ringOf(x, PADY, a => polar(a, PADR * dz), 28, .035, lit(R[w + "dead"]) ? [1, .86, .42, 1] : [.9, .5, .46, 1], 17.68); } else if (lit(R[w + "dead"])) ringOf(x, PADY, a => polar(a, .1), 12, .03, [1, .86, .42, 1], 17.68);
    if (g && g.data) { const P = i => [x + PADR * (g.c[0] + g.data[i % 32] * cos(i * PI / 16)), PADY + PADR * (g.c[1] + g.data[i % 32] * sin(i * PI / 16))]; for (let i = 0; i < 32; i++) { const a = P(i), b = P(i + 1), done = g.data[i] > .5 && g.data[(i + 1) % 32] > .5; line(...a, ...b, s ? .07 : .03, s ? done ? [.4, 1, .5, 1] : [.5, .5, .55, 1] : [.35, .7, .75, 1], 17.67); if (s && !done) { const e = [x + PADR * cos(i * PI / 16), PADY + PADR * sin(i * PI / 16)]; dot(...e, .09, "255,203,75", T % 40 < 25 ? 1 : .4, 17.72); } } }
    const raw = rawStick(w), out = q.st[w === "s" ? "stick" : "c"], P = v => [x + v[0] * PADR, PADY + v[1] * PADR]; dot(...P(raw), .17, "190,190,205", .8, 17.74); if (!S.round) { dot(...P(out), .2, "255,219,107", 1, 17.76); } else if (s && s.st === "mid") { dot(x, PADY, .45, "255,255,255", T % 50 < 30 ? .35 : .1, 17.72); }
    const m = melee(out); names("Game", x - 6.2, -.55, 2.6, [.55, .55, .6, 1], .42, 1); names(four4(m[0]), x - 6.3, -1.2, 2.8, WHITE, .46, 1); names(four4(m[1]), x - 6.3, -1.95, 2.8, WHITE, .46, 1); names("Stick", x + 3.6, -.55, 2.6, [.55, .55, .6, 1], .42, 1); names(four4(raw[0]), x + 3.5, -1.2, 2.8, GREY, .46, 1); names(four4(raw[1]), x + 3.5, -1.95, 2.8, GREY, .46, 1);
    for (const [k, dx, dy] of [["U", 0, 3.45], ["D", 0, -3.3], ["L", -4.4, 0], ["R", 4.4, 0]]) dirLamp(R["b" + K + k], x + dx, PADY + dy, 1.62, .46);
    if (t < 14) continue; const Y = i => -7.2 + h * (5 - 2 * i), o = {on: dimmed < 1 || S.cap ? .35 : 1}; flat(-1, x, -7.2 + 6 * h, 6.45, .04, RIM); w === "s" ? flat(-1, x, -7.2 + 3 * h, .04, 3 * h, RIM) : flat(-1, x, -7.2 + 5 * h, .04, h, RIM);
    if (w === "s") { listed(R.bStickMod, x0, x, Y(0), h, "Modifier", {lamp: S.cap === R.bStickMod ? "PRESS" : undefined, red: S.cap === R.bStickMod, blink: S.cap === R.bStickMod && S.capAt % 40 > 25, on: S.cap && S.cap !== R.bStickMod || S.round ? .35 : 1}); listed(R.spush, x, x1, Y(0), h, "Push", {on: d.k && table(d).StickMod && !S.cap && !S.round ? 1 : .45}); listed(R.sdead, x0, x, Y(1), h, "Dead zone"); listed(R.srange, x, x1, Y(1), h, "Range"); listed(R.page, x0, x, Y(2), h, "List"); listed(R.sround, x, x1, Y(2), h, "Calibrate"); }
    else { listed(R.cdead, x0, x, Y(0), h, "Dead zone"); listed(R.crange, x, x1, Y(0), h, "Range"); listed(R.cround, x0, x1, Y(1), h, "Calibrate"); listed(R.reset, x0, x1, Y(2), h, "All as at first"); }
  }
}
// a trigger beside its own travel: grey what it reads, bright what the game gets, and the marks it is set to
const BAR0 = -1.75, BAR1 = 5.55;
function triggersPage(t) {
  const d = PORT(), q = mine(), h = .76, c = PORTC[R.port.v];
  for (const [w, x0, x1] of HALF) {
    const T_ = w === "s" ? "L" : "R", k = T_.toLowerCase(), x = PADX[w], u = q.v.pull ? q.v.pull[k] : {raw: 0, v: 0}, own = travels(d, table(d)[T_ + "A"]), clicks = travels(d, table(d)[T_]), dirn = T_ === "L" ? 1 : -1, bx = x + 1.35 * dirn, tx = x - 3.85 * dirn; heading(T_ + " TRIGGER", x, 7.25, 3); frame(x0, x1, -7.2, 6.45, t); if (t < 12) continue;
    const drop = 1.1 * u.raw; line(tx - 1.9, -.05, tx + 1.9, -.05, .03, [.4, .4, .45, 1]); flat(capTex(T_, u.full ? 1 : ""), tx, 3 - drop, 2.15, 2.15, [1, 1, 1, 1], {rgb: 1});
    const n = round(u.v * 140); names(u.full ? "Full press" : n >= 43 ? "Light shield" : n ? "Too light" : "Let go", tx - 2.7, -.8, 5.4, u.full ? [1, .86, .42, 1] : n >= 43 ? WHITE : GREY, .54, 1); names(n + " of 140", tx - 2.7, -1.65, 5.4, GREY, .46, 1);
    // the travel runs down, as the trigger does
    const Y = v => BAR1 - (BAR1 - BAR0) * v, W = .62; flat(-1, bx, (BAR0 + BAR1) / 2, W, (BAR1 - BAR0) / 2, [.1, .1, .12, 1]); if (u.raw > 0) flat(-1, bx, (BAR1 + Y(u.raw)) / 2, W, (BAR1 - Y(u.raw)) / 2, [.4, .4, .46, 1]); if (u.v > 0) flat(-1, bx, (BAR1 + Y(u.v)) / 2, W * .62, (BAR1 - Y(u.v)) / 2, u.full ? [1, .86, .42, 1] : [...c, 1], {z: 17.67}); edge(bx - W, bx + W, BAR0, BAR1, [.62, .62, .68, 1], .04);
    const mark = (r, v, word, on) => { const y = Y(v), sel = S.row === r, col = !on ? [.32, .32, .36, 1] : sel ? [1, .86, .42, 1] : [.85, .85, .9, 1], side_ = word === "Click" ? 1 : -1; flat(-1, bx + side_ * .3, y, W + .3, .045, col, {z: 17.7}); names(word, side_ > 0 ? bx + W + .75 : bx - W - 2.75, clamp(y, BAR0 + .1, BAR1 - .1), 2.0, col, .44, side_ > 0 ? 0 : 2); };
    mark(R[k + "start"], value(d, k + "start"), "Start", own); mark(R[k + "click"], value(d, k + "click"), "Click", clicks && !(table(d)[T_] === table(d)[T_ + "A"] && value(d, k + "top") < 1)); own ? mark(R[k + "top"], value(d, k + "top"), "Most", 1) : mark(R[k + "dep"], value(d, k + "dep"), "Press", !!table(d)[T_ + "A"]);
    if (t < 14) continue; const L = i => -7.2 + h * (5 - 2 * i), cap = r => ({lamp: S.cap === r ? "PRESS" : undefined, red: S.cap === r, blink: S.cap === r && S.capAt % 40 > 25, on: S.cap && S.cap !== r ? .35 : 1}); flat(-1, x, -7.2 + 6 * h, 6.45, .04, RIM); flat(-1, x, -7.2 + 3 * h, .04, 3 * h, RIM);
    const l = R["b" + T_ + "A"], f = R["b" + T_], more = own ? R[k + "top"] : R[k + "dep"]; listed(l, x0, x, L(0), h, "Light press", cap(l)); listed(f, x, x1, L(0), h, "Click", cap(f)); listed(R[k + "start"], x0, x, L(1), h, "Starts at", {on: S.cap ? .35 : own ? 1 : .45}); listed(R[k + "click"], x, x1, L(1), h, "Clicks at", {on: S.cap ? .35 : clicks ? 1 : .45});
    if (w === "s") { listed(R.page, x0, x, L(2), h, "List"); listed(more, x, x1, L(2), h, own ? "Goes up to" : "Presses", {on: S.cap || !table(d)[T_ + "A"] ? .45 : 1}); } else { listed(more, x0, x, L(2), h, own ? "Goes up to" : "Presses", {on: S.cap || !table(d)[T_ + "A"] ? .45 : 1}); listed(R.reset, x, x1, L(2), h, "Defaults"); }
  }
}
function depthBar(x, y, w, d, n, a) {   // an input with travel, on a button: how far it is, and where it counts
  y += .25; const o = strengths(d)[n] || 0, m = limit(d, a), on = o >= m, hold_ = S.grab === level; flat(-1, x, y, w, .2, [.1, .1, .12, 1]); if (o > 0) flat(-1, x - w + w * o, y, w * o, .2, on ? [1, .86, .42, 1] : [.5, .5, .56, 1]); edge(x - w, x + w, y - .2, y + .2, [.62, .62, .68, 1], .03); flat(-1, x - w + 2 * w * m, y, .05, .27, [1, .86, .42, 1], {z: 17.7}); names(Math.round(m * 100) + "%", x - w, y - .68, 2 * w, hold_ ? [1, .86, .42, 1] : GREY, .44, 1); if (hold_) holdArrows(x - w - .35, x + w + .35, y, level, .28);
}

// ---- the keyboard: a box controller, seen from above, with a key for each of its buttons. The places are HayBox's (docs/images/default-button-mapping.png),
// the D-pad's four are ours: on a box they are Mod X, Mod Y and the C buttons together, which works here too
const BX = {L: [139, 288], SL: [266, 235], SD: [396, 245], SR: [507, 320], Start: [745, 330], R: [958, 206], Y: [1069, 132], Light: [1199, 123], Mid: [1330, 174], B: [980, 332], X: [1090, 257], Z: [1221, 248], SU: [1352, 299], CU: [935, 484], CR: [1062, 522], CL: [845, 573], A: [971, 609], CD: [882, 699], ModX: [488, 612], ModY: [577, 702],
  DU: [745, 88], DD: [745, 212], DL: [683, 150], DR: [807, 150]};
const BXR = a => a[0] === "D" ? 35 : 52, BS = .0172, bx_ = px => (px - 746) * BS, by_ = py => (412 - py) * BS - .33;
const BXSAY = {L: ["L", 0, -1], SL: ["Left", 0, -1], SD: ["Down", 0, -1], SR: ["Right", 0, 1], Start: ["START", 0, 1], R: ["R", -1, 0], Y: ["Y", 0, -1], Light: ["Light", 0, -1], Mid: ["Mid", 0, -1], B: ["B", -1, 0], X: ["X", 0, 1], Z: ["Z", 0, 1], SU: ["Up", 0, 1], CU: ["C up", -1, 0], CR: ["C right", 1, 0], CL: ["C left", -1, 0], A: ["A", 1, 0], CD: ["C down", 0, 1], ModX: ["Mod X", 0, -1], ModY: ["Mod Y", 0, 1]};
let boxC, boxT, boxK; const paintBox = (col, t, st) => { const key = JSON.stringify([col, t, st]); if (key === boxK) return boxT; boxK = key; if (!boxC) { boxC = mk(1532, 790); boxT = HSD.addTex(1532, 790, null); }
  const g = boxC.getContext("2d"); g.setTransform(1, 0, 0, 1, 0, 0); g.globalCompositeOperation = "source-over"; g.clearRect(0, 0, 1532, 790); const p = pen(g, col, 6); p.box(6, 6, 1520, 778, 46, .16); const keys = pen(g, [.84, .84, .9], 6);
  for (const a in BX) { const x = BX[a][0] + 20, y = BX[a][1] - 17, r = BXR(a), on = st.down.includes(a), cap = st.cap === a, n = t[a] || "NONE"; keys.round(x, y, r, on || cap ? .95 : st.sel === a ? .3 : .45, on || cap); if (cap) continue; const w = ink(n).w * 80 / 20, h = min(r * .74, r * 1.62 * 80 / w); keys.word(n, x, y, h, on); }
  refresh(boxT, boxC); return boxT; };
function boxPage(t) {
  const i = R.port.v, d = PORT(), r = S.row, q = mine(), c = PORTC[i], k = table(d); heading("BOX", 0, 7.25, 2.8); frame(-13.35, 13.35, -7.2, 6.62, t); if (t < 11) return;
  const nudge = 2.4 * MO.shiver(S.no); for (const a in BX) { const x = bx_(BX[a][0]), y = by_(BX[a][1]), z = BXR(a) * BS; S.boxes["b" + a] = [x - z, x + z, y - z, y + z]; if (r.act === a) { const s = z * (r.k < 14 ? min(1.35, MO.bump(r.k)) : 1); dot(x + nudge, y, s + .2, "255,160,40", 1, 17.66); ringOf(x + nudge, y, u => polar(u, s + .2), 28, .05, [1, .9, .55, 1], 17.67); } }
  // the picture holds the places from -20 to 1512 across and 17 to 807 down
  flat(paintBox(c, k, {down: Object.keys(BX).filter(a => q.acts.includes(a)), sel: r.act || "", cap: S.cap ? S.cap.act : ""}), bx_(746), by_(412), 766 * BS, 395 * BS, [1, 1, 1, 1], {rgb: 1, z: 17.7});
  for (const a in BXSAY) { const [word, sx, sy] = BXSAY[a], x = bx_(BX[a][0]) + sx * 1.15, y = by_(BX[a][1]) - sy * (sy > 0 ? 1.45 : 1.25), on = r.act === a ? [1, .86, .42, 1] : S.cap ? [.4, .4, .4, 1] : GREY; names(word, sx > 0 ? x : sx < 0 ? x - 3 : x - 1.5, y, 3, on, .46, sx > 0 ? 0 : sx < 0 ? 2 : 1); } names("D-pad", bx_(683) - .85 - 3, by_(150), 3, GREY, .46, 2);
  if (S.cap && S.capAt % 40 <= 25) { const [x, y] = BX[S.cap.act]; sign("PRESS", bx_(x), by_(y), 1.5, .42, 1, 0, 1); }
  if (t < 14) return; flat(numeral(i), -12.2, -6.1, .5, .56, [...c, 1]); sign(lampOf(d), -9.4, -6.1, 2.1, .5 * min(1.15, MO.bump(R.port.k)), 1);
  if (r.act) { const v = k[r.act]; S.cap ? S.capAt % 40 <= 25 && sign("PRESS", -11.3, -4.1, 1.35, .5, 1, 0, 1) : sign(v || "NONE", -11.3, -4.1, 1.35, .5, 1, !v); sideArrow(-9.55 + .3 * (S.cap ? 0 : MO.push(r.k)), -4.1, .38, 1); flat(gameCap(r.act), -8.15, -4.1, .92, .92, [1, 1, 1, 1], {rgb: 1}); }
  edge(7.75, 12.95, -6.75, -5.35, RIM, .04); entry(R.reset, 7.75, 12.95, -6.05, .7, "Defaults", r === R.reset, {cell: 2.4, on: S.cap ? .35 : 1});
}
const KEYS = {Space: "SPACE", Enter: "ENTER", ArrowUp: "UP", ArrowDown: "DOWN", ArrowLeft: "LEFT", ArrowRight: "RIGHT", ShiftLeft: "L SHIFT", ShiftRight: "R SHIFT", ControlLeft: "L CTRL", ControlRight: "R CTRL", AltLeft: "L ALT", AltRight: "R ALT", Tab: "TAB", CapsLock: "CAPS", Backspace: "BACK", BracketLeft: "[", BracketRight: "]", Minus: "-", Equal: "=", Comma: ",", Period: ".", Slash: "/", Semicolon: ";", Quote: "'", Backquote: "`", Backslash: "\\", Escape: "ESC", Insert: "INS", Delete: "DEL", Home: "HOME", End: "END", PageUp: "PG UP", PageDown: "PG DN"};
const keyName = c => KEYS[c] || (/^Key([A-Z])$/.exec(c) || /^Digit(\d)$/.exec(c) || /^(F\d+)$/.exec(c) || [])[1] || (/^Numpad(\d)$/.test(c) ? "NUM " + c.slice(6) : "");

// ---- Phob: the controller with a line from each stick to its gate, and what can be done with it under that
const NOTGC = "A Phob is a GameCube controller.", needs = () => NOPHOB() ? [NOTGC, "Press a button on yours first."] : ME.d.k !== 2 ? [NOTGC, "Press A on the Phob itself."] : null;
const ngon = (x, y, r, col, w, z) => { for (let i = 0; i < 8; i++) { const a = PH.rim(i * PI / 4), b = PH.rim((i + 1) * PI / 4); line(x + a[0] * r / 100, y + a[1] * r / 100, x + b[0] * r / 100, y + b[1] * r / 100, w, col, z); } };
const nowAt = w => { const raw = rawOf(w); return IN.real ? raw.map(v => (v - .5) / .39 * 100) : [0, 0]; };   // as the controller sends it
const STICKAT = {a: [243, 353], c: [805, 625]};
// ---- Phob: the controller with its parts named round it; a part opens its own page. Every entry is a setting the Phob itself keeps:
// A on one shows the buttons to hold, and the page then reads the value from what the Phob answers
const PARTS = {goL: [230, 90, -1, 0], goA: [243, 353, -1, 1], p_tourn: [428, 575, -1, 2], goR: [978, 60, 1, 0], p_remap: [985, 370, 1, 1], goC: [805, 625, 1, 2]}, PARTNAME = {goL: "L trigger", goA: "Left stick", p_tourn: "Lockouts", goR: "R trigger", p_remap: "Buttons", goC: "C-stick"};
const hears = r => S.listen && S.listen.row === r, known = id => PHX.val[id] !== undefined, pval = id => known(id) ? PHX.val[id] : PSET[id].def;
// the drawn controller while the page listens: the buttons to hold lit, then the last one; whatever is really down, pressed in
function listenState() { const s = S.listen, o = s.out || s.m.out, p = PSET[s.row.ph], st = {press: {}, lit: new Set(), stick: o.a.map(q => clamp(q / 100, -1, 1)), c: o.c.map(q => clamp(q / 100, -1, 1))}, last = p.last === UD ? ["dup", "ddown"] : [p.last], beat = T % 80;
  if (!s.ans && !s.jump && s.rmp < 0) { if (beat < 56) p.hold.forEach(b => st.lit.add(LIT[b])); if (beat >= 40 && beat < 72) last.forEach(b => st.lit.add(LIT[b])); } o.b.forEach(b => { st.lit.add(LIT[b]); st.press[LIT[b]] = 1; }); return st; }
const BTN = b => b === "dup" ? "D-UP" : b === "ddown" ? "D-DOWN" : BIG[b];
function listenSigns(x, y, h) {   // one row: the buttons to hold, a gap, the one pressed last
  const s = S.listen, o = s.out || s.m.out, p = PSET[s.row.ph], last = p.last === UD ? ["dup", "ddown"] : [p.last], k = h / .34;
  if (s.rmp >= 0) { ORDER8.forEach((b, i) => sign(i === 2 ? "D-UP" : NICE[b], x + (i - 3.5) * 1.3 * k, y, .6 * k, h, i === s.rmp ? 1 : .55, i > s.rmp)); return; }
  const W = b => (b.length > 5 ? 1.8 : b.length > 2 ? 1.45 : 1.02) * k, items = [...p.hold.map(BTN), null, ...last.map(BTN)], total = items.reduce((a, b) => a + (b ? W(b) : .5 * k), 0); let at = x - total / 2;
  for (const b of items) { if (!b) { at += .5 * k; continue; } const w = W(b), id = Object.keys(BIG).find(q => BIG[q] === b) || (b === "D-UP" ? "dup" : "ddown"); sign(b, at + w / 2, y, w / 2 - .08, h, 1, !(o.b.has(id) || s.ans || s.jump), p.red && !p.hold.includes(id)); at += w; }
  if (s.ans || s.jump) sign("HEARD", x, y + h * 2.3, 1.1 * k, h, 1, 0);
}
M_.phob = t => {
  const r = S.row, none = NOPHOB(), c = none ? [.5, .5, .5] : PORTC[R.port.v], w = 5.5, y = 2.05, L = S.listen, act = {goL: "L", goR: "R", p_tourn: "DU", p_remap: "A"}[r.id], st = L ? listenState() : act ? pressing(act, S.on < 6 ? MO.push(S.on) * .5 + .5 : 1) : {}; if (!L && r.id === "goA") st.lit = new Set(["stick"]); if (!L && r.id === "goC") st.lit = new Set(["c"]);
  if (t >= 10) { cord(0, y + w * TALL - .1, 0, 7.4); for (const id in PARTS) { const [px, py, s, n] = PARTS[id], X = (px / AW * 2 - 1) * w, Y = y - (py / AH * 2 - 1) * w * TALL, by = 5.6 - 3.7 * n, on = R[id] === r, col = on ? [1, .72, .16, 1] : [.42, .42, .46, 1]; line(X, Y, s * 6.3, by, .045, col, 17.63); line(s * 6.3, by, s * 7.1, by, .045, col, 17.63); }
    held(paintPad(c, st), 0, y, w); for (const id in PARTS) { const [px, py] = PARTS[id], on = R[id] === r; if (on) flat(-1, (px / AW * 2 - 1) * w, y - (py / AH * 2 - 1) * w * TALL, .1, .1, [1, .72, .16, 1], {z: 17.8}); }
    if (L) listenSigns(0, -2.95, .36); else if (none) { names("Press a button", -4.4, -2.35, 8.8, GREY, .52, .5); names("on your Phob", -4.4, -3.25, 8.8, GREY, .52, .5); } else sign(lampOf(PORT()), 0, -2.8, 2.4, .42 * min(1.15, MO.bump(R.port.k)), 1, 0); }
  let k = 0; for (const id in PARTS) {
    const [, , s, n] = PARTS[id], p = R[id], x0 = s < 0 ? -13.3 : 7.1, x1 = x0 + 6.2, by = 5.6 - 3.7 * n, sel = p === r, dead = none ? .4 : 1, hot = hears(p); frame(x0, x1, by - 1.45, by + 1.45, t, hot ? [1, .72, .16, 1] : RIM); S.boxes[id] = [x0, x1, by - 1.45, by + 1.45]; if (t < 10 + ++k) continue;
    if (sel) cursorAt(x0 + .05, x1 - .05, by + .1, by + 1.4); names(PARTNAME[id], x0 + .3 + (sel ? 2.4 * MO.shiver(S.no) : 0), by + .75, 5.6, [.85 * dead, .85 * dead, .85 * dead, 1]); const l = val(p); sign(l, (x0 + x1) / 2, by - .72, 2.6, .52 * (sel || hot ? min(1.15, MO.bump(hot && S.listen.flash ? S.listen.flash.t : p.k)) : 1), dead, l === "--");
  }
  if (t < 14) return; const h = .78; flat(-1, 0, -5.64, 13.3, 1.56, [0, 0, 0, .28]); edge(-13.3, 13.3, -7.2, -4.08, RIM, .05); flat(-1, 0, -5.64, .04, 1.56, RIM); const on = none ? .4 : 1;
  entry(R.p_safe, -13.3, 0, -4.86, h, "Safe mode", r === R.p_safe, {cell: 4, on}); entry(R.p_rumble, 0, 13.3, -4.86, h, "Rumble", r === R.p_rumble, {cell: 4, on}); entry(R.p_auto, -13.3, 0, -6.42, h, "Auto start", r === R.p_auto, {cell: 4, on}); entry(R.goM, 0, 13.3, -6.42, h, "More", r === R.goM, {cell: 4, on});
};

// a stick's page: each setting beside what it does to a stick let go (snapback) or pushed fast (waveshaping, smoothing), worked out by the
// Phob's own filter (PH.filter): grey the stick, gold what the game gets. An example, not this controller's own stick
const FLICK = 90, swing = t => t < 14 ? 100 : 100 * Math.exp(-.06 * (t - 14)) * cos(2 * PI * .035 * (t - 14)), dash = t => t < 10 ? 0 : t > 26 ? 100 : 50 - 50 * cos(PI * (t - 10) / 16);
const curves = {}, G2 = [420, 300];
function curve(kind, w, axis, v) {   // {t: texture, out: where the gold line is at each millisecond}
  const key = kind + w + axis + "," + v; if (curves[key]) return curves[key]; const s = {snap: [0, 0], wave: [0, 0], smooth: [0, 0]}; s[kind][axis] = v; const st = PH.rest(), f = kind === "snap" || kind === "smooth" && w === "c" ? swing : dash, n = f === dash ? 60 : FLICK, z = [0, 0], out = [], src = []; z[axis] = f(0); if (f(0)) for (let i = 0; i < 400; i++) PH.filter(st, z, s, w === "c"); for (let i = 0; i < n; i++) { z[axis] = f(i); src.push(f(i)); out.push(PH.filter(st, z, s, w === "c")[axis]); }
  const c = mk(...G2), g = c.getContext("2d"), X = i => 10 + i / (n - 1) * 400, lo = f === dash ? -8 : -62, Y = q => 288 - (q - lo) / (108 - lo) * 276, path = (l, col, w_) => { g.strokeStyle = col; g.lineWidth = w_; g.lineJoin = "round"; g.beginPath(); l.forEach((q, i) => i ? g.lineTo(X(i), Y(q)) : g.moveTo(X(i), Y(q))); g.stroke(); };
  g.fillStyle = "rgba(255,255,255,.22)"; g.fillRect(10, Y(0) - 1.5, 400, 3); if (f === swing) { g.fillStyle = "rgba(200,60,50,.55)"; for (let x = 10; x < 410; x += 22) g.fillRect(x, Y(-23) - 1.5, 13, 3); } path(src, "rgba(150,150,160,.9)", 5); path(out, "#ffcb4b", 7);
  return curves[key] = {t: HSD.addTex(...G2, new Uint8Array(g.getImageData(0, 0, ...G2).data.buffer)), out, at: (i, x, y, W, H) => [x - W + (10 + i / (n - 1) * 400) / G2[0] * 2 * W, y + H - Y(out[i]) / G2[1] * 2 * H], n};
}
function snapTex(v) {   // the stick's places near the right edge, one step of the stick each; gold: where a place ends up when it is moved
  return once("card" + v, () => { const c = mk(840, 480), g = c.getContext("2d"), X = q => 30 + (q - 72) * 25, Y = q => 240 - q * 20; g.fillStyle = "rgba(255,255,255,.22)"; g.fillRect(0, 239, 840, 3); g.strokeStyle = "rgba(255,255,255,.35)"; g.lineWidth = 3; g.beginPath(); for (let a = -.16; a <= .165; a += .02) g.lineTo(X(80 * cos(a)), Y(80 * sin(a))); g.stroke();
    for (let q = 74; q <= 102; q += 4) for (let y = -10; y <= 10; y++) { let to = y; if (q >= 79.5) { if (v > 0 && abs(y) < v + .5) to = 0; if (v < 0 && abs(y) < (v === -2 ? 6.5 : .5)) to = (y >= 0 ? 1 : -1) * (v === -2 ? 7 : 1); } if (to !== y || q >= 79.5 && y === 0 && v > 0) { g.strokeStyle = "rgba(255,203,75,.55)"; g.lineWidth = 3; g.beginPath(); g.moveTo(X(q), Y(y)); g.lineTo(X(q), Y(to)); g.stroke(); g.fillStyle = "rgba(150,150,160,.55)"; g.beginPath(); g.arc(X(q), Y(y), 3.5, 0, 7); g.fill(); g.fillStyle = "#ffcb4b"; g.beginPath(); g.arc(X(q), Y(to), 8, 0, 7); g.fill(); } else { g.fillStyle = "rgba(200,200,210,.9)"; g.beginPath(); g.arc(X(q), Y(y), 5, 0, 7); g.fill(); } }
    return HSD.addTex(840, 480, new Uint8Array(g.getImageData(0, 0, 840, 480).data.buffer)); });
}
const hoop = (r, w, col) => once("hoop" + r + w + col, () => { const c = mk(512, 512), g = c.getContext("2d"); g.strokeStyle = `rgba(${col})`; g.lineWidth = w; g.beginPath(); g.arc(256, 256, r, 0, 7); g.stroke(); return HSD.addTex(512, 512, new Uint8Array(g.getImageData(0, 0, 512, 512).data.buffer)); });
function stickPage(w, t) {
  const r = S.row, C = w === "c", col = (i, n) => [-13.3 + 8.97 * i, -13.3 + 8.97 * i + (n || 1) * 8.97 - .27], pc = NOPHOB() ? [.5, .5, .5] : PORTC[R.port.v], ID = {snap: ["sx", "sy"], wave: C ? ["cwx", "cwy"] : ["wx", "wy"], smooth: C ? ["cmx", "cmy"] : ["mx", "my"], card: [C ? "ccard" : "card"], scale: [C ? "cscale" : "scale"]};
  const cells = C ? [["smooth", "SNAPBACK"], ["wave", "WAVESHAPING"], ["card", "CARDINALS"], ["scale", "REACH"], ["cal", "CALIBRATION", 2]] : [["snap", "SNAPBACK"], ["wave", "WAVESHAPING"], ["smooth", "SMOOTHING"], ["card", "CARDINALS"], ["scale", "REACH"], ["cal", "CALIBRATION"]];
  cells.forEach(([kind, word, wide_], n) => {
    const [x0, x1] = col(n % 3, wide_), top = n < 3 ? 6.4 : -1.08, y0 = top - 6.1, x = (x0 + x1) / 2, h = .66, ids = ID[kind] || [], L = ids.map(id => R["p_" + id]), calR = [R[w + "cal"], R["p_show" + w]], mine = kind === "cal" ? calR : L, hot = S.listen && mine.includes(S.listen.row);
    heading(word, x, top + .55, 3.6); frame(x0, x1, y0, top, t, hot ? [1, .72, .16, 1] : RIM); if (t < 10 + n) return; const gy = y0 + 2 * h + 2.36, bump = p => hears(p) && S.listen.flash && S.listen.flash.t < 30;
    if (hot && kind !== "cal") { held(paintPad(pc, listenState()), x, gy + .65, 2.6); listenSigns(x, gy - 1.82, .36); }
    if (L.length === 2) L.forEach((p, k) => { const cx = k ? (x + x1) / 2 : (x0 + x) / 2, a = k ? x : x0, b = k ? x1 : x, id = ids[k], d = known(id) ? 1 : .45, u = curve(kind, w, k, pval(id)), i = floor(T / 3) % (u.n + 12), sel = p === r;
      if (!hot) { flat(u.t, cx, gy, 1.98, 2.25, [d, d, d, 1], {rgb: 1}); if (i < u.n && d === 1) flat(-1, ...u.at(i, cx, gy, 1.98, 2.25), .1, .1, [1, 1, 1, 1], {z: 17.7}); } flat(-1, x, y0 + h, (x1 - x0) / 2, .001, RIM); if (bump(p)) p.k = S.listen.flash.t; entry(p, a, b, y0 + h, h, k ? "Y" : "X", sel, {cell: 2.7}); });
    else if (kind === "card") { const p = L[0], d = known(ids[0]) ? 1 : .45; if (!hot) flat(snapTex(pval(ids[0])), x, gy, 4.1, 2.3, [d, d, d, 1], {rgb: 1}); if (bump(p)) p.k = S.listen.flash.t; entry(p, x0, x1, y0 + h, h, "Snap", p === r, {cell: 3.4}); }
    else if (kind === "scale") { const p = L[0], k = 2.05, v = pval(ids[0]), d = known(ids[0]) ? 1 : .45; if (!hot) { ngon(x, gy, k, [.36, .36, .4, 1], .035); ngon(x, gy, k * v / 100, [d, .8 * d, .3 * d, 1], .06); flat(hoop(200, 10, "120,190,255,1"), x, gy, k * .8 * 256 / 200, k * .8 * 256 / 200, [d, d, d, 1], {rgb: 1}); names("80", x - 1, gy + .05, 2, [.47, .74, 1, 1], .46, .5); } if (bump(p)) p.k = S.listen.flash.t; entry(p, x0, x1, y0 + h, h, "Reach", p === r, {cell: 3.4}); }
    else { const [p, f] = calR, big = !!wide_, live_ = !NOPHOB() && same(ME.d, PORT()) ? nowAt(w) : [0, 0], gx = big ? x0 + 3.6 : x, gY = big ? (y0 + top) / 2 : gy + .72, gr = big ? 2.75 : 1.68;
      if (hot && !big) { held(paintPad(pc, listenState()), x, gy + 1.05, 2.3); listenSigns(x, gy - .95, .28); } else if (hot) { held(paintPad(pc, listenState()), gx, gY + .5, 3.2); listenSigns(gx, gY - 2.2, .32); }
      else { ngon(gx, gY, gr, [.8, .8, .86, 1], .05); line(gx - gr, gY, gx + gr, gY, .02, [.3, .3, .34, 1]); line(gx, gY - gr, gx, gY + gr, .02, [.3, .3, .34, 1]); flat(capOn(w, C ? [1, .82, .25] : pc), gx + live_[0] * gr / 100, gY + live_[1] * gr / 100, gr * .22, gr * .22, [1, 1, 1, 1], {rgb: 1, z: 17.7}); }
      if (big) { flat(-1, x0 + 7.2, (y0 + top) / 2, .04, 3.12, RIM); entry(p, x0 + 7.2, x1, top - .9, .9, "Calibrate", p === r, {cell: 4.2}); entry(f, x0 + 7.2, x1, top - 2.7, .9, "Read them", f === r, {cell: 4.2}); names("Kept in the Phob itself.", x0 + 7.6, top - 4.6, 9.6, GREY, .54); }
      else { flat(-1, x, y0 + 4 * h, (x1 - x0) / 2, .04, RIM); entry(p, x0, x1, y0 + 3 * h, h, "Calibrate", p === r, {cell: 3.4}); entry(f, x0, x1, y0 + h, h, "Read them", f === r, {cell: 3.4}); } }
  });
}
M_.phoba = t => stickPage("a", t); M_.phobc = t => stickPage("c", t);

// Triggers: each on its spring, what it sends over its travel beside it (the firmware's trigger modes, 1 to 9; travel 0 to 255)
const sends = (mode, travel, click, level) => { const r = travel < 3 ? 0 : travel; return [[r, click], [0, click], [r, 0], [click ? 255 : min(level, r), click], [click ? level : 0, 0], [click ? level : 0, click], [min(255, r * (.0112 * level + .4494)), click], [min(level, r), 0], [click ? 255 : min(level, 2.5 * r), click]][mode].map(floor); };
const trigTex = (k, col, lit) => once("trig" + k + col + lit, () => { const c = mk(360, 300), g = c.getContext("2d"), p = pen(g, lit ? [1, .86, .42] : col, 7); if (k) { g.translate(360, 0); g.scale(-1, 1); } p.path("M30 280C34 120 110 24 210 20C285 18 330 60 336 120C338 150 330 176 310 190C210 205 110 235 30 280Z", .5); p.path("M78 214C100 120 150 66 215 60", null, 5); if (k) g.setTransform(1, 0, 0, 1, 0, 0); p.word("LR"[k], k ? 160 : 200, 122, 72); return HSD.addTex(360, 300, new Uint8Array(g.getImageData(0, 0, 360, 300).data.buffer)); });
const outTex = (mode, level) => once("out" + mode + "," + level, () => { const c = mk(560, 420), g = c.getContext("2d"), X = v => 20 + v / 255 * 440, Y = v => 400 - v / 255 * 380; g.fillStyle = "rgba(255,255,255,.22)"; g.fillRect(18, 398, 524, 4); g.fillRect(18, 18, 4, 384); g.fillRect(468, 18, 3, 382); g.fillStyle = "rgba(120,190,255,.7)"; for (let x = 20; x < 540; x += 24) g.fillRect(x, Y(43) - 1.5, 14, 3); g.strokeStyle = "#ffcb4b"; g.lineWidth = 9; g.lineJoin = "round"; g.beginPath(); for (let v = 0; v <= 255; v += 3) g.lineTo(X(v), Y(sends(mode, v, 0, level)[0])); const e = sends(mode, 255, 1, level); g.lineTo(476, Y(e[0])); g.lineTo(538, Y(e[0])); g.stroke(); return HSD.addTex(560, 420, new Uint8Array(g.getImageData(0, 0, 560, 420).data.buffer)); });
const held_ = (tex, x, y, w, h) => flat(tex, x, y, w, h, [1, 1, 1, 1], {rgb: 1, z: 17.7});
M_.phobt = t => {
  const c = NOPHOB() ? [.5, .5, .5] : PORTC[R.port.v], base = -5.75, h = .8; for (const k of [0, 1]) {
    const n = "lr"[k], x = k ? 6.75 : -6.75, x0 = x - 6.5, x1 = x + 6.5, m = R["p_" + n + "m"], l = R["p_" + n + "o"], hot = hears(m) || hears(l), mode = pval(n + "m") - 1, level = pval(n + "o"), d = known(n + "m") ? 1 : .45; heading("LR"[k] + " TRIGGER", x, 7.25, 3.4); frame(x0, x1, base, 6.45, t, hot ? [1, .72, .16, 1] : RIM); if (t < 10 + k) continue;
    const cyc = T % 200, mine = IN.real ? [IN.lt, IN.rt][k] : 0, auto = cyc < 80 ? cyc / 80 : cyc < 130 ? 1 : max(0, 1 - (cyc - 130) / 30), p = mine > .02 ? mine : auto, trav = round(p * 255), click = mine > .02 ? p > .97 : cyc >= 86 && cyc < 130, [v, dig] = sends(mode, trav, click ? 1 : 0, level), sink = 1.25 * p + (click ? .22 : 0);
    const tx = x0 + 2.75, ty = 3.5 - sink; edge(tx - 2.2, tx + 2.2, -.85, -.4, [.5, .5, .56, 1], .05); for (let i = 0; i < 6; i++) { const a = -.4, b = ty - 1.6, y = u => lerp(a, b, u / 6); line(tx + (i % 2 ? .5 : -.5), y(i), tx + (i % 2 ? -.5 : .5), y(i + 1), .05, [.6, .6, .66, 1]); } held_(trigTex(k, c, click), tx, ty, 2.2, 1.84);
    const gx = x0 + 9.25, gy = 2.95; if (hot) { held(paintPad(c, listenState()), gx, gy + .25, 3.2); listenSigns(gx, .2, .4); }
    else { flat(outTex(mode, level), gx, gy, 3.45, 2.59, [d, d, d, 1], {rgb: 1}); const dx = click ? 507 : 20 + trav / 255 * 440, dy = 400 - v / 255 * 380; flat(-1, gx - 3.45 + dx / 560 * 6.9, gy + 2.59 - dy / 420 * 5.18, .13, .13, [1, 1, 1, 1], {z: 17.75}); names("Press", gx - 3.2, .22, 3, GREY, .44); names("Click", gx + 1.62, .22, 1.7, GREY, .44); names("Light shield", gx - 3, 1.75 + .27, 4, [.47, .74, 1, 1], .4); }
    flat(side("GAME"), tx, -1.65, 1.3, .36, [.62, .62, .62, 1]); sign("LIGHT " + v, gx - 1.2, -1.65, 2, .46, 1, !v); sign("CLICK", gx + 2.1, -1.65, 1.2, .46, 1, !dig);
    if (t < 14) continue; flat(-1, x, base + 4 * h, 6.5, .04, RIM); for (const q of [m, l]) if (hears(q) && S.listen.flash && S.listen.flash.t < 30) q.k = S.listen.flash.t; entry(m, x0, x1, base + 3 * h, h, "Mode", m === S.row, {cell: 5.2}); entry(l, x0, x1, base + h, h, mode === 6 ? "Times" : "Value", l === S.row, {cell: 5.2, on: mode > 2 ? 1 : .5});
  }
  if (t < 14) return; const q = R.p_showt; flat(-1, 0, -6.55, 13.25, .6, [0, 0, 0, .28]); edge(-13.25, 13.25, -7.15, -5.95, hears(q) ? [1, .72, .16, 1] : RIM, .05); entry(q, -13.25, 13.25, -6.55, .6, "Read both triggers from the Phob", q === S.row, {cell: 4});
};
// More: what is left, as a list beside the controller
const MORE5 = ["raw", "unmap", "version", "soft", "hard"];
M_.phobm = t => {
  const r = S.row, c = NOPHOB() ? [.5, .5, .5] : PORTC[R.port.v], L = S.listen, st = L ? listenState() : {}; heading("YOUR PHOB", -6.9, 7.25, 3); heading("MORE", 6.9, 7.25, 2.2); frame(-13.3, -.4, -7.2, 6.45, t); frame(.4, 13.3, -7.2, 6.45, t, L ? [1, .72, .16, 1] : RIM); if (t < 10) return;
  held(paintPad(c, st), -6.85, 2.2, 5.2); if (L) listenSigns(-6.85, -2.6, .4); else { const p = PSET[r.ph] || PSET.raw; (p.lines(PHX.val[p.id], {val: PHX.val}) || []).forEach((q, i) => names(q, -12.9, -2.6 - .85 * i, 12, GREY, .5)); }
  if (PHX.val.version !== undefined && PHX.val.version !== 31) names("Firmware " + setWord("version", PHX.val.version) + ": buttons may differ.", -12.9, -6.4, 12, [1, .6, .5, 1], .46);
  if (t < 12) return; MORE5.forEach((id, i) => { const p = R["p_" + id], y = 6.45 - 1.05 - 2.1 * i; if (hears(p) && S.listen.flash && S.listen.flash.t < 30) p.k = S.listen.flash.t; entry(p, .4, 13.3, y, 1.05, PSET[id].name[0] + PSET[id].name.slice(1).toLowerCase(), p === r, {cell: 4.4, red: PSET[id].red}); });
  ["Raw sticks and buttons back keep", "nothing else from changing."].forEach((q, i) => names(q, .8, -4.75 - .85 * i, 12.2, [.55, .55, .58, 1], .46));
};

// ---- the calibration on screen. The steps are PhobGCC's: the middle and a notch in turn, 16 times; then the notches that need it are turned
const GX = -5.15, GY = 1.35, GR = 4.35, REST = {};
function rawOf(w) {   // the stick itself, 0 to 1, before anything is done to it
  const v = IN.real ? (w === "a" ? IN.raw.slice(0, 2) : IN.raw.slice(2, 4)) : IN.aim || [(isDown("right") ? 1 : 0) - (isDown("left") ? 1 : 0), (isDown("up") ? 1 : 0) - (isDown("down") ? 1 : 0)]; if (IN.real) return [.5 + .39 * v[0], .5 + .39 * v[1]];
  const n = min(1, Math.hypot(...v)), g = gate(Math.atan2(v[1], v[0])); return [lerp(.507, g[0], n), lerp(.489, g[1], n)];
}
const WAY = ["right", "", "up and right", "", "up", "", "up and left", "", "left", "", "down and left", "", "down", "", "down and right", ""], between = n => "between " + (WAY[(n + 15) % 16] + " and " + WAY[(n + 1) % 16]);
const spot = (a, r) => { const [x, y] = PH.rim(a); return [GX + x * r / 100, GY + y * r / 100]; }, deg = v => (v >= 0 ? "+" : "") + v.toFixed(1), four = v => (v < 0 ? "-" : "") + abs(v).toFixed(4);
const coords = (x, y) => { x = round(x); y = round(y); const n = Math.hypot(x, y), k = min(1, 80 / n); return [Math.trunc(round(x) * k) / 80, Math.trunc(round(y) * k) / 80]; }, inGame = a => coords(...PH.rim(a));   // meleeCoordClamp
const ringTex = (col, fill) => once("ring" + col + fill, () => { const c = mk(128, 128), g = c.getContext("2d"); g.beginPath(); g.arc(64, 64, 50, 0, 7); g.fillStyle = `rgba(${col},${fill})`; g.fill(); g.lineWidth = 12; g.strokeStyle = `rgb(${col})`; g.stroke(); return HSD.addTex(128, 128, new Uint8Array(g.getImageData(0, 0, 128, 128).data.buffer)); }), dot = (x, y, r, col, fill, z) => flat(ringTex(col, fill), x, y, r * 1.14, r * 1.14, [1, 1, 1, 1], {rgb: 1, z: z || 17.72});
const capOn = (w, col) => once("stickcap" + w + col, () => { const c = mk(256, 256), g = c.getContext("2d"), p = pen(g, col, 7); p.round(128, 128, 112, .4); p.round(128, 128, 74, null); if (w === "c") p.word("C", 128, 128, 70); return HSD.addTex(256, 256, new Uint8Array(g.getImageData(0, 0, 256, 256).data.buffer)); });
const gateLines = () => {ngon(GX, GY, GR, [.8, .8, .86, 1], .07); ngon(GX, GY, GR * 1.07, [.42, .42, .48, 1], .04); line(GX - GR, GY, GX + GR, GY, .02, [.3, .3, .34, 1]); line(GX, GY - GR, GX, GY + GR, .02, [.3, .3, .34, 1]); };
const keyList = L => { const h = L.length > 4 ? .8 : 1.2; L.forEach(([b, say_], i) => { const y = -7.2 + h * (L.length - i) - h / 2; flat(-1, 8.45, y + h / 2, 4.85, .03, RIM); sign(b, 4.75, y, .95, min(.36, h * .4), 1, 0); names(say_, 5.95, y, 7.2, [.85, .85, .85, 1], .5); }); };
// The numbers, under the gate: what Melee gets (80 to the edge), the analog value itself (about 100 at the edge, as a tester shows it) and the angle
const BLUE = [.47, .74, 1, 1], angleOf = (x, y) => Math.hypot(x, y) < 20 ? null : (Math.atan2(y, x) * 180 / PI + 360) % 360, whole = v => (round(v) < 0 ? "-" : "") + abs(round(v));
function values(rows, note_) {
  const h = .75, top = -7.2 + 5 * h, Y = i => top - h * i - h / 2; flat(-1, GX, top, 8.15, .04, RIM); [["In Melee", -9], ["Analog", -3.75], ["Angle", .45]].forEach(([n, x]) => names(n, x, Y(0) - .1, 4.6, GREY, .36)); for (const x of [-9.25, -4, .2]) flat(-1, x, top - h * (rows.length + 1) / 2, .025, h * (rows.length + 1) / 2, [.4, .4, .44, 1]);
  rows.forEach(([n, x, y, cl], i) => { const m = coords(x, y), a = angleOf(x, y), q = Y(i + 1); flat(-1, GX, q + h / 2, 8.15, .02, [.4, .4, .44, 1]); names(n, -13.05, q, 3.7, cl, .42); names(four(m[0]), -9, q, 2.4, cl, .42); names(four(m[1]), -6.45, q, 2.4, cl, .42); names(whole(x), -3.75, q, 1.8, cl, .42); names(whole(y), -1.6, q, 1.8, cl, .42); names(a === null ? "-" : a.toFixed(1), .45, q, 2.4, cl, .42); });
  if (note_) note_.forEach((n, i) => names(n, -13.05, Y(rows.length + 1 + i), 15.8, GREY, .42));
}
const offBy = (a, i) => ((a - angleOf(...PH.rim(i * PI / 8))) % 360 + 540) % 360 - 180, exactTick = i => line(...spot(i * PI / 8, GR * .86), ...spot(i * PI / 8, GR * 1.16), .06, BLUE, 17.69);
function toExact(d, near) { if (d === null) { names("Hold the stick in this notch.", 3.95, -2.15, 9.2, GREY, .5); return; } const ok = abs(d) < near; names(ok ? "Exact." : "To exact: hold " + (d > 0 ? "X" : "Y") + ", " + abs(d).toFixed(1) + " deg", 3.95, -2.15, 9.2, ok ? [.4, .95, .45, 1] : BLUE, .5); }

// ---- a real Phob. What it does when a button is held, as its firmware has it (0.31: processButtons, freezeSticks, displayNotch, adjustNotch),
// a frame at a time. This stands in for the controller: the page below only ever sees what comes out of it, as the game would
function simPhob(w, scale) { return {w, safe: true, lock: 48, hlock: 48, still: 0, c: null, was: new Set([...HELD_].filter(isDown)), saved: GEN(w), out: {b: new Set(), a: [0, 0], c: [0, 0], la: 0, ra: 0}, scale, set: Object.assign(simDefaults(), {sx: 5, wx: -3, cmx: 6, cmy: 6, lm: 4, lo: 120, tourn: 2}), filt: {}, trg: {}, rmap: null, rm: null, show: null}; }
const HELD_ = ["a", "b", "x", "y", "z", "l", "r", "start", "dup", "ddown"], GEN = w => w === "a" ? SAMPLE() : null, TOP = [127, 127];
function simTick(m) {
  const o = m.out, down = new Set(HELD_.filter(isDown)), has = (...k) => k.every(b => down.has(b)), hit = b => down.has(b) && !m.was.has(b), dpad = () => new Set([...down].filter(b => /^d(up|down)$/.test(b)));
  for (const t of ["l", "r"]) { m.trg[t] = down.has(t) ? (m.trg[t] || 0) + 1 : 0; if (m.trg[t] && m.trg[t] < 3) down.delete(t); }   // a trigger goes down before it clicks
  if (m.still > 0) { m.still--; o.b = dpad(); if (m.show) Object.assign(o, m.show); else { o.a = o.c = TOP; o.la = o.ra = 59; } if (!m.still) { m.was = new Set(); m.show = null; } return; }
  const freeze = n => { m.still = n; m.show = null; o.b = dpad(); o.a = o.c = TOP; o.la = o.ra = 59; return true; }, pick = (q, k, i, now) => q[k] ? q[k][i] : q[k + "xy"[i]] !== undefined ? q[k + "xy"[i]] : now[i];
  const answer = (n, q) => { m.still = n; m.show = {a: [pick(q, "a", 0, o.a), pick(q, "a", 1, o.a)], c: [pick(q, "c", 0, o.c), pick(q, "c", 1, o.c)], la: q.la !== undefined ? q.la : o.la, ra: q.ra !== undefined ? q.ra : o.ra}; o.b = dpad(); Object.assign(o, m.show); return true; };
  if (!m.rmap) o.b = new Set(down); else { o.b = new Set(["start", "ddown"].filter(b => down.has(b))); for (const b of ORDER8) if (m.rmap[b] && down.has(m.rmap[b])) o.b.add(b); }
  if (!m.c && m.safe) { if (has("a", "x", "y", "start") && !down.has("l") && !down.has("r")) { if (m.lock-- <= 0) { m.lock = 48; m.safe = false; return freeze(120); } } else m.lock = min(48, m.lock + 1); }
  else if (!m.c && m.rm) { const pr = ORDER8.filter(b => down.has(b)), used = Object.values(m.rm.map); if (pr.length === 1 && !used.includes(pr[0])) { m.rm.map[ORDER8[m.rm.step++]] = pr[0]; if (m.rm.step > 7) { m.rm = null; return freeze(120); } } }
  else if (!m.c) {   // the commands, as processButtons has them; erasing everything needs 0.8 s of holding first
    if (has("a", "b", "z", "ddown")) { if (m.hlock-- <= 0) { m.hlock = 48; m.set = Object.assign(simDefaults(), {raw: m.set.raw}); m.rmap = null; m.saved = null; return freeze(120); } } else m.hlock = min(48, m.hlock + 1);
    const q = phobCommand(down); if (q && simDo(m, q, freeze, answer)) return; }
  else { const c = m.c, raw = rawOf(m.which); if (hit("start") && c.step < 32 && m.saved) m.c = PH.fix(m.saved, 100); else if (hit("z") && c.step >= 2 && c.step !== 32) PH.back(c); else if (["a", "l", "r"].some(hit) && !["a", "l", "r"].some(b => m.was.has(b))) { if (PH.advance(c, ...raw)) { m.saved = {x: c.x, y: c.y, ang: c.ang}; m.c = null; } } else if (c.step >= 32) { const d = (down.has("y") ? 1 : 0) - (down.has("x") ? 1 : 0); if (d) PH.turn(c, d); else if (hit("b")) PH.turn(c, 0, true); } }
  m.was = down; const which = m.which || m.w, p = m.c ? m.c.p : m.saved && PH.params(m.saved.x, m.saved.y, m.saved.ang), raw = rawOf(which), live_ = p ? PH.remap(PH.lin(raw[0], p.cx), PH.lin(raw[1], p.cy), p, 100, m.c ? undefined : 6).map(v => round(clamp(v, -125, 125))) : [round(raw[0] * 100), round(raw[1] * 100)];
  let show = [0, 0]; if (m.c) { const c = m.c; if (c.step >= 32) show = PH.rim(c.meas[PH.ADJ[c.step - 32]]).map(round); else { const k = PH.ORDER[c.step]; if (k % 2) show = PH.rim((k >> 1) * PI / 8).map(round); } } o[which] = m.c ? live_ : simFilter(m, which, live_); o[which === "a" ? "c" : "a"] = m.c ? show : simFilter(m, which === "a" ? "c" : "a", [0, 0]);
  for (const t of ["l", "r"]) { const [an, dig] = simTrigger(m, t, down); o[t + "a"] = an; if (!dig) o.b.delete(t); }
}

// ---- the page beside it. st: wake (tap B), safe (safe mode off), start (into calibration), run, saved, stopped
function phobFor(w) { let m = PHX.m; if (!m) { m = PHX.m = simPhob(w); m.savedBy = {a: GEN("a"), c: GEN("c")}; m.saved = m.savedBy[w]; } else if (!m.c) { m.savedBy[m.w] = m.saved; m.w = w; m.saved = m.savedBy[w]; m.which = null; } m.was = new Set(HELD_.filter(isDown)); return m; }
const follower = o => Object.assign({val: PHX.val, cur: "sx", P: new Set(), lastP: new Set(), jP: new Set(), ans: null, rmp: -1, quiet: 0, flash: null, jump: 0, t: 0, bad: 999, ok: 999, why: ""}, o);
function listen(r) { S.listen = follower({kind: "set", st: "set", m: phobFor("a"), cur: r.ph, row: r, armed: false, solo: null, soloT: 0}); S.tap = 0; S.errAt = S.noteAt = 999; }
function listenTick() {   // the page listens on a row: the Phob's answers are read, whatever setting they are about
  const s = S.listen, o = (simTick(s.m), s.m.out), top = o.a[0] > 120 && o.a[1] > 120 && o.c[0] > 120 && o.c[1] > 120; s.t++; s.bad++; s.ok++; s.out = o;
  if (top) { if (!s.jump) { s.jP = s.lastP; s.jdp = o.b.has("dup") ? 1 : o.b.has("ddown") ? -1 : 0; s.ans = null; } s.jump++; return; }
  if (s.jump) { const len = s.jump; s.jump = 0; setJumped(s, len, o); s.P = new Set(); s.armed = false;
    if (s.st === "safe") { PHX.open = false; S.listen = null; S.cool = 10; return error("Safe mode is on: your Phob is locked again.", "A on a setting opens it once more."); }
    if (s.kind === "cal") { const w = s.w; S.listen = null; followPhob(w); Object.assign(S.cal, {st: "run", step: 0, t: 0}); return tell(S.cal, "Your Phob is calibrating.", 1); } }
  setTick(s, o); const to = R["p_" + s.cur]; if (to && to !== s.row && s.rmp < 0) { s.row = to; if (to.sec === S.page) { S.row = to; S.on = 0; } }
  const n = o.b.size; if (!s.armed) { if (!n) s.armed = true; return; }   // done: A or B alone, pressed and let go
  if (n === 1 && (o.b.has("a") || o.b.has("b")) && s.solo !== "no") { s.solo = "yes"; s.soloT++; } else if (n) s.solo = "no"; else { if (s.solo === "yes" && s.soloT < 30 && !s.ans && s.rmp < 0) { S.listen = null; S.cool = 8; S.row.k = 0; return; } s.solo = null; s.soloT = 0; }
}
function followPhob(w, kind, then) { S.cal = {kind: kind || "cal", kind0: kind || "cal", then, val: PHX.val, cur: "sx", P: new Set(), lastP: new Set(), jP: new Set(), ans: null, rmp: -1, quiet: 0, flash: null, w, t: 0, st: "wake", m: phobFor(w), jump: 0, held: 0, step: 0, seen: new Set(), leave: 0, hit: 99, bad: 999, why: "", ok: 999, was: new Set(HELD_.filter(isDown))}; }
const ASKS = s => s.st === "safe" ? ["a", "x", "y", "start"] : s.st === "start" ? ["a", "x", "y", s.w === "a" ? "l" : "r"] : s.st === "wake" ? ["b"] : [], BIG = {a: "A", b: "B", x: "X", y: "Y", z: "Z", l: "L", r: "R", start: "START"}, tell = (s, a, good) => { s.why = a; if (good) { s.ok = 0; s.bad = 999; } else { s.bad = 0; s.ok = 999; } };
function followTick() {
  const s = S.cal, o = (simTick(s.m), s.m.out), hit = b => o.b.has(b) && !s.was.has(b), asks = ASKS(s), top = o.a[0] > 120 && o.a[1] > 120 && o.c[0] > 120 && o.c[1] > 120; s.t++; s.hit++; s.bad++; s.ok++; s.out = o;
  if (top) {   // off takes 0.8 s of holding and on takes none, so the hold before the jump says which it was; the next command, given early, runs on from the first
    if (!s.jump) { s.turned = s.st === "safe" ? s.held < 30 : false; s.held = 0; s.jP = s.lastP; s.jdp = o.b.has("dup") ? 1 : o.b.has("ddown") ? -1 : 0; s.ans = null; } s.jump++; if (s.jump === (s.st === "safe" ? 300 : 180)) s.turned = true; }
  else {
    if (s.jump) { if (s.st === "set") setJumped(s, s.jump, o); else if (s.turned) { s.st = "safe"; PHX.open = false; tell(s, "Safe mode is on. Hold them once more."); } else if (s.st === "safe" && s.jump > 180) { s.st = "run"; s.step = 0; tell(s, "Your Phob is calibrating.", 1); } else if (s.st === "safe") { s.st = "start"; tell(s, "Safe mode is off.", 1); } else if (s.st === "start" || s.st === "wake") { s.st = "run"; s.step = 0; tell(s, "Your Phob is calibrating.", 1); } s.jump = 0; s.t = min(s.t, 20); s.was = new Set(); }
    if (s.st === "wake" && s.t > 16 && s.was.has("b") && !o.b.has("b") && s.leave < 30) { s.st = "safe"; tell(s, "It is awake.", 1); }
    else if (s.st === "safe" || s.st === "start") { s.held = asks.every(b => o.b.has(b)) ? s.held + 1 : max(0, s.held - 1); if (s.st === "safe" && hit("z")) { s.st = "start"; s.ok = s.bad = 999; } if (s.st === "start" && s.held > 60) { s.st = "safe"; s.held = 0; tell(s, "Nothing happened: safe mode is still on."); } if (s.st === "safe" && s.held > 110) { s.held = 0; tell(s, "No answer. Is this controller a Phob?"); } }
    else if (s.st === "run") {   // where it is, from the stick it points with; the buttons only say which way it went
      const [x, y] = o[s.w === "a" ? "c" : "a"], mid = Math.hypot(x, y) < 40, n = (round(Math.atan2(y, x) / (PI / 8)) + 16) % 16, was = s.step, go = ["a", "l", "r"].some(hit); if (go) s.hit = 0;
      if (s.step < 32) { if (hit("start") && !mid && !(s.step % 2 && PH.ORDER[s.step] >> 1 === n) || hit("start") && !mid && s.step % 2 === 0) s.step = 32 + max(0, PH.ADJ.indexOf(n)); else if (hit("z")) s.step = s.step % 2 ? max(s.step - 3, 0) : max(s.step - 2, 0); else if (go) { s.seen.add(s.step); s.step++; } if (s.step === 32 || hit("start") && !mid && n === 2 && was !== 9) s.step = 32; else if (s.step < 32 && !mid) s.step = 2 * PH.ORDER.filter((k, i) => i % 2).findIndex(k => k >> 1 === n) + 1; }
      else if (mid) { s.st = "saved"; s.t = 10; } else { const k = PH.ADJ.indexOf(n); if (k >= 0) s.step = 32 + k; }
    } else if (s.st === "saved" || s.st === "stopped") { if (s.t > 30 && hit("a")) return leaveReal(); }
    s.was = new Set(o.b);
    if (s.st === "start" || s.st === "run") PHX.open = true;
    if (s.kind === "set" && PHX.open) { const r = s.then; S.cal = null; S.at = 20; S.cool = 10; if (r && r.ph !== "safe") listen(r); else note("Safe mode is off.", "Your Phob takes its commands now."); return; }
  }
  s.leave = s.st !== "saved" && s.st !== "stopped" && !s.jump && o.b.has("b") && s.t > 20 && (s.st !== "set" || o.b.size === 1 && s.rmp < 0 && !s.ans) ? s.leave + 1 : 0; if (s.leave > 75) { if (s.st === "run") { s.st = "stopped"; s.t = 0; s.leave = 0; } else leaveReal(); }
}
function leaveReal() { const s = S.cal, w = s.w; S.cal = null; S.at = 20; S.cool = 14; S.row = s.kind0 === "set" ? s.then || R.p_safe : R[w + "cal"]; S.page = S.row.sec; if (s.st === "saved") note("Your Phob is calibrated.", "After plugging it in, press B on it first."); }
const STAGES = [["wake", "Wake it", "B"], ["safe", "Safe mode off", "HOLD"], ["start", "Start calibrating", "HOLD"], ["run", "Measure, 32 presses", "A"], ["turn", "Turn the notches", "X Y"], ["saved", "Saved in the Phob", ""]];
const stageOf = s => s.st === "run" ? s.step < 32 ? 3 : 4 : s.st === "saved" ? 5 : STAGES.findIndex(q => q[0] === s.st);
const lamps = (x, y, w, list, at) => list.forEach((n, i) => { sign((i + 1) + " " + n, x, y - .98 * i, w, .42, i === at ? 1 : i < at ? .55 : 1, i > at); });   // the way through: done dimmer, now bright, to come dark
function realPage() {
  const s = S.cal, t = s.t, w = s.w, o = s.out || s.m.out, at = stageOf(s), pre = at < 3 && s.st !== "stopped", L = w === "a" ? "L" : "R", col = w === "c" ? [1, .82, .25] : PORTC[R.port.v], asks = ASKS(s), beat = T % 80, jumped = s.jump > 0; panel(inner(50 + t), {hide: NOBAY, im: titles(S.page)}); const steps = s.kind === "set" ? 3 : 6;
  heading("YOUR PHOB", GX, 7.25, 3); heading(s.st === "run" ? s.step < 32 ? "MEASURE" : "NOTCHES" : s.st === "saved" ? "DONE" : s.st === "stopped" ? "STOP" : STAGES[at][0] === "wake" ? "WAKE" : STAGES[at][0] === "safe" ? "SAFE MODE" : "START", 8.45, 7.25, 3.2); frame(-13.3, 3, -7.2, 6.45, 20); frame(3.6, 13.3, -7.2, 6.45, 20);
  const st = {press: {}, lit: new Set(), stick: o.a.map(v => clamp(v / 100, -1, 1)), c: o.c.map(v => clamp(v / 100, -1, 1))}, key = w === "a" ? "stick" : "c", NAMES = {start: "Start"}; const light = b => { const n = NAMES[b] || BIG[b]; st.lit.add(n); st.press[n] = 1; };
  if (pre) {   // both sticks as they come in, the corner they jump to, and the steps
    for (const [k, x, word] of [["a", -9.3, "LEFT STICK"], ["c", -1, "C STICK"]]) { const r_ = 2.55, y = 3.05, [px, py] = o[k].map(v => v / 127); ngon(x, y, r_, [.8, .8, .86, 1], .05); if (s.st !== "wake" && T % 40 < 26 || jumped) { line(x, y, x + r_, y + r_, .04, jumped ? [.3, .9, .35, 1] : [1, .72, .16, 1]); dot(x + r_, y + r_, .34, jumped ? "80,230,90" : "255,184,41", .25, 17.74); } flat(capOn(k, k === "a" ? PORTC[R.port.v] : [1, .82, .25]), x + px * r_, y + py * r_, .62, .62, [1, 1, 1, 1], {rgb: 1, z: 17.76}); flat(side(word), x, -.1, 1.9, .34, [.62, .62, .62, 1]); }
    const h = .98; (steps === 3 ? [STAGES[0], STAGES[1], ["set", "Change its settings", ""]] : STAGES).forEach(([, name, b], i) => { const y = -7.2 + h * (6 - i) - h / 2; flat(-1, GX, y + h / 2, 8.15, .035, RIM); if (i === at) cursorAt(-13.25, 2.95, y - h / 2 + .04, y + h / 2 - .04); const v = i === at ? 1 : i < at ? .55 : .4; names((i + 1) + ".  " + name, -12.9, y, 10.5, [.9 * v, .9 * v, .9 * v, 1], .52); sign(i < at ? "DONE" : i === at ? jumped ? "HEARD" : "NOW" : "LATER", 1, y, 1.5, .33, 1, i > at); });
    if (!jumped && beat < 60) asks.forEach(light); o.b.forEach(light); held(paintPad(PORTC[R.port.v], st), 8.45, 3.15, 4.45);
    asks.forEach((b, i) => { const x = 8.45 + (i - (asks.length - 1) / 2) * 2.3; sign(BIG[b], x, -.75, 1.02, .52, 1, !(o.b.has(b) || jumped)); }); const need = s.st === "safe" ? 48 : s.st === "start" ? 6 : 1, k = jumped ? 1 : min(1, s.held / need); if (s.st !== "wake") { flat(-1, 8.45, -1.75, 4.4, .06, [.3, .3, .3, 1]); if (k) flat(-1, 4.05 + 4.4 * k, -1.75, 4.4 * k, .13, jumped ? [.3, .9, .35, 1] : [1, .8, .3, 1]); }
    const l = jumped ? ["Both sticks jumped to the", "corner: the Phob heard you.", "Let go of the buttons."] : s.st === "wake" ? ["A Phob keeps its sticks still", "until B is pressed."] : s.st === "safe" ? ["Hold all four until both sticks", "jump to the corner, then let go.", "Off already? Press Z."] : ["Hold all four, " + L + " all the way", "down, until both sticks jump", "to the corner, then let go."]; l.forEach((q, i) => names(q, 3.95, -2.75 - .82 * i, 9.2, GREY, .5));
    flat(-1, 8.45, -6.24, 4.85, .03, RIM); sign("B", 4.75, -6.72, .95, .36, 1, 0); names("Hold: Leave", 5.95, -6.72, 7.2, [.85, .85, .85, 1], .5);
    two(jumped ? s.turned ? "It was off: that turned safe mode on." : "It heard you. Let go now!" : s.bad < 170 ? s.why : s.ok < 90 ? s.why : s.st === "wake" ? "Tap B on your Phob." : "Hold A, X, Y and " + (s.st === "safe" ? "START." : L + "."), jumped ? s.turned ? "Let go, wait, then hold them once more." : "Held longer, it counts as a new press." : s.st === "wake" ? "Step 1 of " + steps + ": this starts its sticks." : s.st === "safe" ? "Step 2 of " + steps + ": it takes no commands before this." : "Step 3 of 6: this starts the calibration.");
    if (s.leave > 15) wait(75 - s.leave, 60); return;
  }
  // calibrating: its other stick says where to go
  const run = s.st === "run", meas = run && s.step < 32, adj = run && !meas, [tx, ty] = o[w === "a" ? "c" : "a"], mid = Math.hypot(tx, ty) < 40, n = (round(Math.atan2(ty, tx) / (PI / 8)) + 16) % 16, live_ = o[w], blink = T % 40 < 26, F = (x, y) => [GX + x * GR / 100, GY + y * GR / 100];
  gateLines(); lamps(-11.3, 5.65, 2.5, ["MEASURE", "TURN", "SAVED"], s.st === "saved" ? 2 : adj ? 1 : s.st === "stopped" ? -1 : 0);
  for (let i = 0; i < 16; i++) { if (run && !mid && n === i) continue; const k = 2 * PH.ORDER.filter((q, j) => j % 2).findIndex(q => q >> 1 === i) + 1, was = !meas || k < s.step; dot(...spot(i * PI / 8, GR), i % 2 ? .17 : .24, was ? "255,203,75" : "120,120,130", was ? 1 : .2); }
  if (run) { if (mid) { if (blink) dot(GX, GY, .62, "255,255,255", .2, 17.8); } else { const p = F(tx, ty); line(GX, GY, ...p, adj ? .04 : .09, adj ? [.6, .6, .66, 1] : [1, .86, .42, 1], 17.68); dot(...p, .36, "255,255,255", blink ? .5 : .1, 17.74); dot(...p, .2, "255,203,75", 1, 17.75); } }
  if (!meas) { flat(capOn(w, col), ...F(...live_), 1.05, 1.05, [1, 1, 1, .8], {rgb: 1, z: 17.7}); flat(-1, ...F(...live_), .09, .09, [1, 1, 1, 1], {z: 17.78}); }
  if (meas) { st.stick = [0, 0]; st.c = [0, 0]; if (!mid) st[key] = [tx / 100, ty / 100]; st.lit.add(key); if (beat > 46 && beat < 62) light("a"); } o.b.forEach(light); held(paintPad(PORTC[R.port.v], st), 8.45, 3.15, 4.45);
  if (run) { sign("STEP " + (s.step + 1) + " / 44", 8.45, -.5, 3.4, .44, 1, 0); const k = s.step / 44; flat(-1, 8.45, -1.2, 4.4, .05, [.3, .3, .3, 1]); flat(-1, 4.05 + 4.4 * k, -1.2, 4.4 * k, .1, [1, .8, .3, 1]); }
  if (adj) { exactTick(n); const a = angleOf(...live_), d = a === null || Math.hypot(...live_) < 70 ? null : offBy(a, n); toExact(d !== null && abs(d) < 25 ? d : null, .5); }   // the Phob tells its notch only through the stick held in it
  values([["Stick now", ...live_, WHITE], ...(adj ? [["Measured", tx, ty, GREY], ["Exact", ...PH.rim(n * PI / 8), BLUE]] : [])], meas ? ["This is still the calibration before this one.", "Follow the notch shown, not these numbers."] : null);
  if (s.st === "saved") ["Calibrating turned its auto", "start off: after plugging it", "in, press B on it first."].forEach((q, i) => names(q, 3.95, -1.2 - .82 * i, 9.2, GREY, .5)); if (s.st === "stopped") ["Unplug it to stop: nothing is", "saved, the old one stays.", "Or finish: press A to the end."].forEach((q, i) => names(q, 3.95, -1.2 - .82 * i, 9.2, GREY, .5));
  keyList(!run ? [["A", s.st === "saved" ? "Done" : "Leave this page"]] : adj ? [["X", "Turn it right"], ["Y", "Turn it left"], ["B", "As measured"], ["A", "Next notch"], ["Z", "The one before"]] : [["A", "Take this. L and R too"], ["Z", "Go back one"], ["B", "Hold: Leave"]]);
  if (s.hit < 24 && run) sign("TAKEN", 1, 5.65, 1.6, .42, 1, 0); const go = w === "a" ? "stick" : "C-stick";
  two(s.ok < 80 && s.step === 0 && run ? s.why : s.st === "saved" ? "Saved in your Phob. Try it: move the " + go + "." : s.st === "stopped" ? "Your Phob is still calibrating." : adj ? "Hold this notch, turn it with X and Y." : mid ? "Let go of the " + go + ", then press A." : n % 2 ? "Push " + between(n) + ", press A." : "Push the " + go + " " + WAY[n] + ", then press A.",
    s.st === "saved" ? "A: Done" : s.st === "stopped" ? "A: Leave this page" : adj ? "Go on to the last one: only then it saves." : !mid && n % 2 ? "No notch cut there? Let go, press A." : "It takes any press. A wrong one? Z goes back."); if (s.leave > 15) wait(75 - s.leave, 60);
}

// what its buttons mean, in the firmware's own order (the first that fits wins). d: the buttons held, as printed on it
function phobCommand(d) {
  const h = (...k) => k.every(b => d.has(b)), n = (...k) => k.every(b => !d.has(b)), U = d.has("dup"), D = d.has("ddown"), by = U ? 1 : -1, ud = U || D;
  if (h("a", "x", "y", "start") && n("l", "r")) return ["safe"]; if (h("a", "z") && U && n("x", "y", "l", "r")) return ["version"]; if (h("a", "b", "z", "start")) return ["soft"]; if (h("a", "b", "z") && D) return ["wait"];
  if (h("a", "x", "y", "z")) return ["auto"]; if (h("z", "start") && U && n("a", "b", "x", "y")) return ["tourn"]; if (h("a", "b") && ud) return ["rumble", by]; if (h("a", "b", "start")) return ["showr"];
  if (h("a", "x", "y", "l")) return ["cal", "a"]; if (h("a", "x", "y", "r")) return ["cal", "c"];
  for (const [k, a, b] of [["s", "a", ""], ["w", "l", ""], ["m", "r", ""]]) for (const ax of ["x", "y"]) if (h(a, ax) && n("z") && ud) return [k + ax, by];
  if (h("r", "a") && ud && n("z")) return ["card", by]; if (h("l", "a") && ud && n("z")) return ["scale", by]; if (h("l", "start") && n("a", "r", "x", "y")) return ["showa"];
  for (const [k, a] of [["cm", "a"], ["cw", "l"]]) for (const ax of ["x", "y"]) if (h(a, ax, "z") && ud) return [k + ax, by];
  if (h("r", "a", "z") && ud) return ["ccard", by]; if (h("l", "a", "z") && ud) return ["cscale", by]; if (h("r", "start") && n("a", "l", "x", "y")) return ["showc"];
  if (h("a", "b", "l")) return ["lm"]; if (h("a", "b", "r")) return ["rm"]; if (h("l", "b") && ud) return ["lo", by]; if (h("r", "b") && ud) return ["ro", by]; if (h("l", "r", "z")) return ["showt"];
  if (h("b", "x", "y") && n("a")) return ["remap"]; if (h("b", "r", "x") && n("a")) return ["unmap"]; if (h("l", "r") && ud) return ["raw", U ? 1 : 0]; return null;
}
const ORDER8 = ["a", "b", "dup", "l", "r", "x", "y", "z"], enc = w => w >= 0 ? w : 100 - w, dec = v => v <= 24 ? v : 100 - v, simDefaults = () => { const q = {}; for (const id in PSET) if (!PSET[id].act) q[id] = PSET[id].def; return q; };
// the stand-in does one command. True: it answers now (its sticks held still), nothing else this frame
function simDo(m, [id, by], freeze, show) {
  const v = m.set, p = PSET[id], pair = (a, b) => show(45, {c: [v[a], v[b]]});
  if (id === "wait") return false; if (id === "safe") { m.safe = true; v.raw = 0; return freeze(240); } if (id === "soft") { m.set = Object.assign(simDefaults(), {raw: v.raw}); m.rmap = null; return freeze(120); }
  if (id === "cal") { if (m.savedBy) { m.savedBy[m.w] = m.saved; m.w = by; m.saved = m.savedBy[by]; } m.which = by; m.c = PH.begin(m.saved, 100); return freeze(120); } if (id === "remap") { m.rm = {step: 0, map: {}}; m.rmap = m.rm.map; return freeze(120); } if (id === "unmap") { m.rmap = null; return freeze(120); }
  if (id === "raw") { v.raw = by; return freeze(30); } if (id === "auto") { v.auto = 1 - v.auto; const k = v.auto ? 50 : -50; return show(120, {a: [k, k], c: [k, k]}); }
  if (id === "version") return show(120, {a: [0, 0], c: [0, 31]}); if (id === "tourn") { v.tourn = v.tourn % 6 + 1; return show(45, {a: [0, 0], c: [0, v.tourn]}); } if (id === "showr") return show(120, {c: [0, v.rumble]});
  if (id === "showa") return show(120, {a: [v.sx, v.sy], c: [v.mx, v.my], la: enc(v.wx), ra: enc(v.wy)}); if (id === "showc") return show(120, {a: [v.cmx, v.cmy], c: [0, 0], la: enc(v.cwx), ra: enc(v.cwy)}); if (id === "showt") return show(120, {a: [v.lm, 0], c: [v.rm, 0], la: v.lo, ra: v.ro});
  if (id === "lm" || id === "rm") { v[id] = v[id] % 9 + 1; return show(60, {ax: v.lm, cx: v.rm}); }
  v[id] = clamp(v[id] + by, p.lo, p.hi);
  if (id === "rumble") return show(45, {c: [0, v.rumble]}); if (id === "lo" || id === "ro") { const q = {la: v.lo, ra: v.ro, cx: v.lo > 99 ? v.lo - 100 : v.lo, cy: v.ro > 99 ? v.ro - 100 : v.ro}; if (v.lo > 99) q.ax = 100; if (v.ro > 99) q.ay = 100; return show(6, q); }
  if (/card$/.test(id)) return show(45, {a: [v.card, v.card], c: [v.ccard, v.ccard]}); if (/scale$/.test(id)) return show(45, {a: [v.scale, v.scale], c: [v.cscale, v.cscale]});
  return /^s/.test(id) ? pair("sx", "sy") : /^w/.test(id) ? pair("wx", "wy") : /^m/.test(id) ? pair("mx", "my") : /^cm/.test(id) ? pair("cmx", "cmy") : pair("cwx", "cwy");
}
// a trigger as the Phob sends it in each of its nine modes
function simTrigger(m, t, down) { const raw = m.trg[t] ? 255 : round((t === "l" ? IN.lt : IN.rt) * 255) || 0, dig = down.has(t), off = m.set[t + "o"], k = m.set[t + "m"];
  return k === 2 ? [0, dig] : k === 3 ? [raw, false] : k === 4 ? [dig ? 255 : min(off, raw), dig] : k === 5 ? [dig ? off : 0, false] : k === 6 ? [dig ? off : 0, dig] : k === 7 ? [min(255, round(raw * (0.0112 * off + 0.4494))), dig] : k === 8 ? [min(off, raw), false] : k === 9 ? [dig ? 255 : min(off, round(2.5 * raw)), dig] : [raw, dig]; }
// the stand-in's stick: a spring brings it back with a bounce, and the Phob's own filters (PH.filter, a step a millisecond) work on that
function simFilter(m, w, v) { const f = m.filt[w] = m.filt[w] || {p: [0, 0], q: [0, 0], st: PH.rest()}, S_ = m.set, C = w === "c", cfg = C ? {snap: [0, 0], wave: [S_.cwx, S_.cwy], smooth: [S_.cmx, S_.cmy]} : {snap: [S_.sx, S_.sy], wave: [S_.wx, S_.wy], smooth: [S_.mx, S_.my]}; let out = [0, 0];
  for (let k = 0; k < 17; k++) { for (const i of [0, 1]) { f.q[i] += ((v[i] - f.p[i]) * .012 - f.q[i] * .035); f.p[i] += f.q[i]; } out = PH.filter(f.st, f.p, cfg, C); } return out.map(q => round(clamp(q, -125, 125))); }

// ---- the page beside it, for the settings. It knows a value only once the Phob has shown it
function setJumped(s, len, o) {   // both sticks sat in the corner: which command that was, by how long and by the buttons seen just before
  const P = s.jP, has = (...k) => k.filter(b => P.has(b)).length, v = s.val;
  if (len > 180) { s.st = "safe"; s.held = 0; return tell(s, "Safe mode is on: its commands are locked."); }
  if (s.rmp >= 0) { s.rmp = -1; v.remap = 1; s.flash = {id: "remap", t: 0}; return tell(s, "Its buttons are saved as you pressed them.", 1); }
  if (len < 60) { v.raw = s.jdp > 0 ? 1 : 0; s.flash = {id: "raw", t: 0}; s.cur = "raw"; return tell(s, v.raw ? "Raw sticks: on." : "Raw sticks: off.", 1); }
  if (has("a", "x", "y") >= 2 && !P.has("b")) { s.kind = "cal"; s.w = P.has("r") && !P.has("l") ? "c" : P.has("l") ? "a" : o.b.has("r") && !o.b.has("l") ? "c" : o.b.has("l") ? "a" : PSET[s.cur].g === 1 ? "c" : "a"; s.st = "run"; s.step = 0; s.seen = new Set(); return tell(s, "Your Phob is calibrating.", 1); }
  if (has("a", "b", "z") >= 2 && !P.has("x")) { const hard = s.jdp < 0; Object.assign(v, simDefaults(), {raw: v.raw, remap: 0}); delete v.version; s.cur = hard ? "hard" : "soft"; return tell(s, hard ? "Erased: settings and both calibrations." : "Every setting is back to a new Phob's.", 1); }
  if (P.has("r") || ["b", "x", "y", "r"].some(b => o.b.has(b))) { v.remap = 0; s.cur = "unmap"; s.flash = {id: "remap", t: 0}; return tell(s, "Every button is as printed again.", 1); }
  s.rmp = 0; s.rseen = new Set(); s.cur = "remap"; tell(s, "Now press the button that will be A.", 1);
}
function setTook(s, got) { let first = null; for (const id in got) { if (s.val[id] !== got[id] || !first) first = first && s.val[id] === got[id] ? first : id; s.val[id] = got[id]; } return first; }
function setAnswer(s, a, len) {   // the Phob held its sticks still with no button down: what it showed. len: how long, once it is over
  const P = a.P, ok = (v, id) => Number.isInteger(v) && v >= PSET[id].lo && v <= PSET[id].hi, both = (x, y, vx, vy) => ok(vx, x) && ok(vy, y) ? {[x]: vx, [y]: vy} : null, key = [...P].sort().join(""), near = n => abs(len - n) < 7; let got = null, at = null;
  if (a.dp) {
    const k = {ax: ["sx", "sy"], ay: ["sx", "sy"], lx: ["wx", "wy"], ly: ["wx", "wy"], rx: ["mx", "my"], ry: ["mx", "my"], axz: ["cmx", "cmy"], ayz: ["cmx", "cmy"], lxz: ["cwx", "cwy"], lyz: ["cwx", "cwy"]}[key];
    if (k) { got = both(k[0], k[1], a.c[0], a.c[1]); at = k[/y/.test(key) ? 1 : 0]; }
    else if (key === "ar" || key === "arz") { got = both("card", "ccard", a.a[0], a.c[0]); at = key === "ar" ? "card" : "ccard"; } else if (key === "al" || key === "alz") { got = both("scale", "cscale", a.a[0], a.c[0]); at = key === "al" ? "scale" : "cscale"; }
    else if (key === "bl" || key === "br") { got = both("lo", "ro", a.la, a.ra); at = key === "bl" ? "lo" : "ro"; } else if (key === "ab") { got = ok(a.c[1], "rumble") ? {rumble: a.c[1]} : null; at = "rumble"; }
    else if (key === "startz" && a.dp > 0) { got = ok(a.c[1], "tourn") ? {tourn: a.c[1]} : null; at = "tourn"; } else if (key === "az" && a.dp > 0) { got = {version: a.c[0] * 100 + a.c[1]}; at = "version"; }
  } else if (len !== undefined) {
    const fifty = [...a.a, ...a.c].every(v => abs(abs(v) - 50) < 3);
    if (near(60) && ok(a.a[0], "lm") && ok(a.c[0], "rm")) { got = {lm: a.a[0], rm: a.c[0]}; at = s.val.rm !== undefined && got.rm !== s.val.rm ? "rm" : s.val.lm !== undefined && got.lm !== s.val.lm ? "lm" : P.has("r") ? "rm" : P.has("l") ? "lm" : s.cur === "rm" ? "rm" : "lm"; }
    else if (near(120) && fifty) { got = {auto: a.a[0] > 0 ? 1 : 0}; at = "auto"; }
    else if (near(120) && key === "l") { got = Object.assign({}, both("sx", "sy", a.a[0], a.a[1]), both("mx", "my", a.c[0], a.c[1]), both("wx", "wy", dec(a.la), dec(a.ra))); at = "showa"; }
    else if (near(120) && key === "r") { got = Object.assign({}, both("cmx", "cmy", a.a[0], a.a[1]), both("cwx", "cwy", dec(a.la), dec(a.ra))); at = "showc"; }
    else if (near(120) && P.size === 2 && [...P].every(b => "lrz".includes(b))) { got = Object.assign({}, both("lm", "rm", a.a[0], a.c[0]), both("lo", "ro", a.la, a.ra)); at = "showt"; }
    else if (near(120) && P.size === 2 && [...P].every(b => ["a", "b", "start"].includes(b)) && ok(a.c[1], "rumble")) { got = {rumble: a.c[1]}; at = "rumble"; }
  }
  if (!got || !Object.keys(got).length) return false; setTook(s, got); s.cur = at; s.flash = {id: at, t: 0}; const p = PSET[at];
  tell(s, p.act ? "Read from your Phob." : p.name[0] + p.name.slice(1).toLowerCase() + ": " + setWord(at, s.val[at]) + ".", 1); if (at === "version" && s.val.version !== 31) tell(s, "Firmware " + setWord(at, s.val.version) + ": this page follows 0.31."); return true;
}
const setWord = (id, v) => v === undefined ? "--" : id === "auto" || id === "raw" ? (v ? "ON" : "OFF") : id === "version" ? (v / 100).toFixed(2) : id === "remap" ? (v ? "CHANGED" : "PRINTED") : /^(s|w|cw)[xy]$|card$/.test(id) ? signed(v) : "" + v;
function setTick(s, o) {
  const btn = new Set([...o.b].filter(b => !/^d(up|down)$/.test(b))), dp = o.b.has("dup") ? 1 : o.b.has("ddown") ? -1 : 0, same2 = (p, q) => p[0] === q[0] && p[1] === q[1]; s.curAt++; s.gAt++; if (s.flash) s.flash.t++;
  if (s.rmp >= 0 && s.rseen.size < 2 && btn.size > 1 + s.rseen.size) { s.rmp = -1; s.val.remap = 0; tell(s, "Every button is as printed again.", 1); }
  if (s.rmp >= 0) { for (const b of o.b) if (ORDER8.includes(b) && !s.rseen.has(b)) { s.rseen.add(b); s.rmp = s.rseen.size; if (s.rmp < 8) tell(s, "Now the button that will be " + NICE[ORDER8[s.rmp]] + ".", 1); } s.P = btn; s.Pd = 0; return; }
  if (s.ans) { const a = s.ans; a.t++; if (a.t === 3 && a.dp) { Object.assign(a, {a: o.a.slice(), c: o.c.slice(), la: o.la, ra: o.ra}); a.done = setAnswer(s, a); }
    if (a.t === 3 && !a.dp) Object.assign(a, {a: o.a.slice(), c: o.c.slice(), la: o.la, ra: o.ra});
    if (btn.size || a.t > 3 && a.a && (!same2(o.c, a.c) || !same2(o.a, a.a) || o.la !== a.la || o.ra !== a.ra) || a.t > 130) { if (!a.dp && a.t <= 130 && a.a) setAnswer(s, a, a.t - 1); s.ans = null; s.quiet = 0; } }
  else if (!btn.size && s.P.size && (s.P.size > 1 || s.P.has("l") || s.P.has("r")) && s.t > 20 && (s.Pd || o.la !== s.wasLa || o.ra !== s.wasRa)) s.ans = {P: s.P, dp, t: 0};
  else if (!btn.size && !dp) s.quiet++; else s.quiet = 0;
  // a trigger in a mode without its click still shows as pulled: that counts as held for telling the commands apart
  s.Pd = btn.size; s.wasLa = o.la; s.wasRa = o.ra; s.P = new Set(btn); if (!s.ans) { if (o.la >= 45) s.P.add("l"); if (o.ra >= 45) s.P.add("r"); } if (s.P.size) s.lastP = s.P;
}
const sign_ = v => v > 0 ? 1 : -1, NICE = {a: "A", b: "B", x: "X", y: "Y", z: "Z", l: "L", r: "R", start: "START", dup: "D-pad up", ddown: "D-pad down"}, LIT = {a: "A", b: "B", x: "X", y: "Y", z: "Z", l: "L", r: "R", start: "Start", dup: "DU", ddown: "DD"};
const poly = (pts, w, col, z) => { for (let i = 1; i < pts.length; i++) line(pts[i - 1][0], pts[i - 1][1], pts[i][0], pts[i][1], w, col, z || 17.72); };
// ---- the test: Rumble's four frames, each controller as the game reads it, live, all at once
const tester = () => S.testPort === undefined ? 0 : S.testPort;
function boxed(L, mx, my) {   // directions held, to box_melee.h's coordinates, for a keyboard; a box's firmware does this itself (without the shield, B and C angles)
  const x = L.reduce((q, a) => q + PUSH[a][0], 0), y = L.reduce((q, a) => q + PUSH[a][1], 0), [a, b] = my ? x && y ? [25, 59] : [27, 59] : mx ? x && y ? [59, 25] : [53, 43] : x && y ? [56, 56] : [80, 80]; return [x * a / 80, y * b / 80];
}
function reading(i) {   // from what is held on the device to what the game gets, through the port's own buttons
  const d = P4[i].d, t = table(d), st = {press: {}, lit: new Set(), stick: [0, 0], c: [0, 0]}, v = {l: 0, r: 0}; if (!d.k || i !== tester()) return {d, st, v, names: new Set(), acts: []};   // here the page has one controller; in the game each port reads its own
  if (pads(d)) return readPad(d, t, st, v);
  const names = d.k === 1 && IN.keys.size ? new Set(IN.keys) : new Set(); if (!names.size) { for (const b of ["a", "b", "x", "y", "z", "l", "r", "start"]) if (isDown(b)) names.add(rawName(d, b)); for (const b of ["dup", "ddown", "dleft", "dright"]) if (isDown(b)) names.add(rawName(d, b.slice(1))); if (d.k === 1) for (const b of ["up", "down", "left", "right"]) if (isDown(b)) names.add(rawName(d, b)); }
  let acts = Object.keys(t).filter(a => t[a] && names.has(t[a])); const trig = (b, i) => max(isDown(b) ? 1 : 0, IN.real ? [IN.lt, IN.rt][i] : 0);
  if (d.k === 1 && acts.includes("ModX") && acts.includes("ModY")) acts = [...new Set(acts.map(a => a[0] === "C" ? "D" + a[1] : a))];   // both mods: the C buttons are the D-pad (HayBox)
  if (d.k !== 1) { st.stick = [IN.axes[0], IN.axes[1]]; st.c = [IN.axes[2], IN.axes[3]]; }
  if (d.k !== 1) for (const [b, x, y] of [["up", 0, 1], ["down", 0, -1], ["left", -1, 0], ["right", 1, 0]]) if (isDown(b)) { st.stick = [st.stick[0] + x, st.stick[1] + y]; } const n = Math.hypot(...st.stick); if (n > 1) st.stick = st.stick.map(q => q / n);
  for (const a of acts) if (!PUSH[a]) { st.press[a] = 1; st.lit.add(a); }
  for (const [k, w] of [["S", "stick"], ["C", "c"]]) { const L = acts.filter(a => PUSH[a] && a[0] === k); if (L.length) st[w] = boxed(L, w === "stick" && acts.includes("ModX"), w === "stick" && acts.includes("ModY")); }
  v.l = t.LA ? trig("l", 0) : acts.includes("L") ? 1 : 0; v.r = t.RA ? trig("r", 1) : acts.includes("R") ? 1 : 0; for (const [a, q] of [["LA", v.l], ["RA", v.r]]) if (q > .05) { st.press[a] = max(st.press[a] || 0, q); st.lit.add(a); }
  if (d.k === 1) for (const [a, q] of [["Light", 49 / 140], ["Mid", 94 / 140]]) if (acts.includes(a)) v.r = max(v.r, q);
  if (Math.hypot(...st.stick) > .28) st.lit.add("stick"); if (Math.hypot(...st.c) > .28) st.lit.add("c"); return {d, st, v, names, acts};
}
const melee = v => { const n = Math.hypot(...v), k = n > 1 ? 1 / n : 1; return v.map(q => { const s = Math.trunc(q * k * 80); return abs(s) < 23 ? 0 : s / 80; }); };   // Melee's own steps: 80 to the edge, nothing under 23
function plot(x, y, r, v, trail, col) {   // a stick's place in its gate, with where it has just been
  const P = i => [x + r * sin(i * PI / 4), y + r * cos(i * PI / 4)], g = [.5, .5, .56, 1]; for (let i = 0; i < 8; i++) line(...P(i), ...P(i + 1), .04, g); line(x - r, y, x + r, y, .02, [.3, .3, .34, 1]); line(x, y - r, x, y + r, .02, [.3, .3, .34, 1]);
  trail.forEach((q, i) => flat(-1, x + q[0] * r, y + q[1] * r, .05, .05, [col[0], col[1], col[2], i / trail.length * .7])); flat(-1, x + v[0] * r, y + v[1] * r, .13, .13, [1, .86, .42, 1]);
  const m = melee(v), s = q => (q < 0 ? "-" : "") + abs(q).toFixed(4); names(s(m[0]), x - r - .1, y - r - .62, 2 * r + .3, GREY, .46, .5); names(s(m[1]), x - r - .1, y - r - 1.42, 2 * r + .3, GREY, .46, .5);
}
const TRAIL = {s: [], c: []}, testTex = {};
function testPage() {
  const t = S.at; panel(inner(50 + t), {hide: NOBAY, im: titles(S.page)}); heading("INPUT TEST", -8.6, 7.25, 3.4);
  for (const [id, x] of [["menu", 5.2], ["clip", 10.2]]) { const hot = T - (S[id + "At"] || -99) < 20; names(id === "menu" ? "Menu" : "Clip", x - 2.3, 7.25, 2.2, GREY, .54); sign(R[id].v ? "ON" : "OFF", x + .9, 7.25, 1.3, .42, hot ? 1 : .35, !hot); }
  for (let i = 0; i < 4; i++) {
    const x = -10.05 + 6.7 * i, q = reading(i), d = q.d, ok = d.k && (here(d) || i === tester() && IN.real), me = i === tester() && d.k, c = ok ? PORTC[i] : [.5, .5, .5], busy = q.names.size || Math.hypot(...q.st.stick) > .28 || Math.hypot(...q.st.c) > .28; frame(x - 3.2, x + 3.2, -7.2, 6.45, t, busy ? [1, .86, .42, 1] : RIM); if (t < 10 + i) continue;
    const y = 4.15, w = 2.95, key = JSON.stringify([c, [...q.st.lit], q.st.press, q.st.stick, q.st.c]), h = testTex[i] = testTex[i] || (() => { const c = mk(602, 392); return {c, t: HSD.addTex(602, 392, null)}; })(); if (h.k !== key) { h.k = key; const g = h.c.getContext("2d"); g.setTransform(1, 0, 0, 1, 0, 0); g.globalCompositeOperation = "source-over"; g.clearRect(0, 0, 602, 392); g.setTransform(.5, 0, 0, .5, 0, 0); gamecube(g, c, q.st); refresh(h.t, h.c); }
    cord(x, y + w * TALL - .08, x, 6.45); held(h.t, x, y, w); if (!ok) redX(x, y, 1.5); flat(numeral(i), x - 2.6, 1.55, .42, .46, [...PORTC[i], 1]); if (d.k) sign(lampOf(d), x + .55, 1.55, 2, .42, ok ? 1 : .6, !ok);
    if (!d.k) continue; plot(x - 1.62, -.75, 1.25, q.st.stick, me ? TRAIL.s : [], c); plot(x + 1.62, -.75, 1.25, q.st.c, me ? TRAIL.c : [], c);
    for (const [n, w, v] of [["L", -1, q.v.l], ["R", 1, q.v.r]]) { const full = q.acts.includes(n), W = 1.15, X = x + w * 1.62 + .22, y_ = -4.9; names(n, x + w * 1.62 - 1.5, y_, .8, GREY, .5); edge(X - W, X + W, y_ - .2, y_ + .2, [.4, .4, .45, 1], .025); if (v > 0) flat(-1, X - W + W * v, y_, W * v, .18, full ? [1, .86, .42, 1] : [...c, 1]); }
    const l = [...q.names].filter(n => q.acts.some(a => table(d)[a] === n)), one_ = l.slice(-1).map(n => n + ": " + q.acts.filter(a => table(d)[a] === n && !(a === "LA" && q.acts.includes("L")) && !(a === "RA" && q.acts.includes("R"))).map(a => label({act: a})).join(" and "))[0]; if (one_) names(one_, x - 3.05, -6.72, 6.1, WHITE, .5, .5);
  }
  if (S.leave > 0) wait(60 - S.leave, 60); two("Press the buttons, move the sticks.", "Hold B: Back   L, R and START: Next port");
}

// ---- Details, and the questions. id: [what it does, a line for each choice]
const ABOUT = {
  dead: ["A circle around the middle. While the stick is in it, the game gets a stick that is let go. Outside it, nothing changes. For a stick that drifts, or does not come back to its middle.", ["The game leaves out small pushes itself: under 0.2875 each way it does nothing. So most sticks need no dead zone here."]],
  range: ["How far the stick goes for the game when it is pushed all the way. The whole stick gets smaller with it, not only its edge. For a stick that is at its edge too early.", ["Calibrating is better for most sticks: it fits every direction by itself."]],
  push: ["How far the stick goes while the modifier is held, of a full push. To walk with a stick that is a button or a key.", ["It needs a button for the modifier, to the left of it."]],
  round_: ["Measures this controller's stick. First its middle, let go. Then roll it around its edge until the ring is closed. After that, all the way is all the way in every direction, and the ring fits the game's eight corners.", ["Our game does this, not the controller: it is saved here, for this controller only. Reset takes it away again.", "A Phob calibrates itself, on its own page."]],
  start: ["How far the trigger must go before it counts at all. For a trigger that is never quite let go.", ["The game's light shield begins at 43 of 140 by itself, about a third of the way."]],
  click: ["How far the trigger must go to be pressed all the way: a full shield, an air dodge, a tech. A GameCube trigger does it at the end, with a click. Most others have no click, so this is the place.", ["Lower: a short press is enough. Higher: more room for a light shield."]],
  top: ["The most the light press gives, however far the trigger goes.", ["Under 100%: it is a light shield only, and it does not press all the way. Put the click on another button then."]],
  dep: ["A button goes on or off, so it presses the trigger to one place. This is that place.", ["39% is 55 of 140, a light shield."]],
  p: ["The controller that plays as this port. Press A to pick it up, carry it to another port with the stick, and press A to plug it in. If there is one there already, the two change places.", ["A GameCube controller takes the lowest free port when it is plugged in, before any other kind. Any other takes one when a button is pressed on it.", "All four taken: press a button on a controller not in use, then choose the port it replaces.", "Unplug one, and its port is free. During a match it keeps its port."]],
  back: ["What controllers do when you click on another window while the game runs.", ["The game does not hear them until you go back to it.", "They keep working. For a second screen, or a chat beside the game."]],
  page: ["This controller has a lot to set, so its page has three lists.", ["What each button does, and the D-pad.", "Each direction of both sticks, the modifier, the dead zone, the range, and calibrating.", "The light press and the click of each trigger, and where they begin."]],
  reset: ["Puts every button of this controller back as it was at first. It asks before it does.", ["This controller: the one that pressed a button last. Press a button on another one, and the page is about that one."]],
  cal: ["Calibrates a real PhobGCC. The Phob does it itself and saves it in its own memory, and this page guides you: how to wake it, turn its safe mode off and start, then which way to push. It measures the stick's middle and each notch in turn, 16 times: let go and press A, push and press A. Then you turn each corner, and each added notch, to where you want it.", ["All in one go: it saves only after the last notch.", "No notch cut there: let go and press A. Calibrating never adds or takes away a notch."]],
  menu: ["Opens the settings menu while a match runs, when its buttons are pressed together on any controller. It does not open in an online match.", ["Nothing opens the menu during a match.", "The buttons above it open it."]],
  clip: ["Marks this moment in the match's replay when its buttons are let go, so you can find it later.", ["Nothing marks a clip.", "The buttons above it mark one."]],
  menukeys: ["The buttons that open the menu. Press A, hold the new ones together, then let go.", ["One button that the game uses is not enough: it would open the menu all the time. One D-pad direction is fine."]],
  clipkeys: ["The buttons that mark a clip. Press A, hold the new ones together, then let go.", ["One button is fine here."]],
};
const MORE = {L: "All the way down: a full shield, an air dodge, a tech, an L-cancel.", R: "All the way down: a full shield, an air dodge, a tech, an L-cancel.", LA: "The trigger's travel, before the click: a light shield. It can be on its own button.", RA: "The trigger's travel, before the click: a light shield. It can be on its own button.",
  ModX: "While it is held, the stick goes 0.6625 sideways, to walk, and a diagonal is flatter. With Mod Y, the C-stick's buttons are the D-pad.", ModY: "While it is held, the stick goes 0.3375 sideways, to walk slowly, and a diagonal is steeper. With Mod X, the C-stick's buttons are the D-pad.", Light: "The lightest shield, 49 of 140.", Mid: "A middle shield, 94 of 140."};
function details(r) {
  const [what, each] = r.go ? [r.say(r), ["Opens a page of its own. Every setting there is kept in the Phob itself."]] : r.ph ? [PSET[r.ph].say, ["The game changes nothing in your Phob. Press A, then hold " + PSET[r.ph].hold.map(b => NICE[b]).join(", ") + " and press " + (PSET[r.ph].last === UD ? "D-pad up or down" : NICE[PSET[r.ph].last]) + " on the Phob itself.", "The Phob answers by holding its sticks and triggers at the value for a moment. The page reads it there: a value shows -- until the Phob has shown it.", "Safe mode must be off. A Phob turns it on each time it is plugged in.", ...(PSET[r.ph].act ? [] : ["From " + setWord(r.ph, PSET[r.ph].lo) + " to " + setWord(r.ph, PSET[r.ph].hi) + ". A new Phob has " + setWord(r.ph, PSET[r.ph].def) + "."])]] : r.act ? [(MORE[r.act] || SAYS[r.act] + " In the game's own controls."), [PORT().k === 1 ? "Press A, then press the key to use. It waits 8 seconds, then leaves things as they were." : pads(PORT()) && PUSH[r.act] ? "Press A, then push a stick that way, or press a button. A button pushes it all the way." : "Press A, then press the button to use. It waits 8 seconds, then leaves things as they were.", "The controller ruleset: one button does one thing. If the button is used already, the two trade places.", PORT().k === 1 ? "The keys work as a box controller's buttons do with HayBox: of two opposite directions, the later one counts." : deep(r) ? "Z sets how deep the trigger or stick must go to count as pressed." : "A trigger on another job loses its light press."]] : ABOUT[r.abt ? r.abt : r.id === "spush" ? "push" : r.round ? "round_" : r.port !== undefined ? "p" : r.loose !== undefined ? "l" : r.cal ? r.id.slice(1) : r.id], sc = .5, L = [], put = (s, w, col, x) => wrap(s, w, sc).forEach(t => L.push([t, x === undefined ? -13 : x, col])), long = each.length > 5, named = r.words && each.length === r.n && r.n > 1; put(what, 26, WHITE); L.push(null);
  each.forEach((e, i) => { if (i) L.push(long ? "" : 0); if (!named) return put(e, 26, GREY); L.push([r.words[i][0] + r.words[i].slice(1).toLowerCase(), -13, i === r.v ? [1, .8, .3, 1] : GOLDEN, 1]); const at = L.length - 1; wrap(e, 19.4, sc).forEach((q, j) => j ? L.push([q, -6.6, GREY]) : L[at].push(q)); }); if (each.length) L.push(null); return L;
}
function aboutPage() {
  const r = S.row, L = details(r), y0 = 8.9; flat(slab(1420, 1060), 0, -.4, 14.2, 10.6, [1, 1, 1, 1], {rgb: 1});
  const pic_ = tex => held(tex, -11.1, 7.55, 1.95);
  if (r.cal) pic_(paintPad(PORTC[R.port.v], {press: {}, lit: new Set([r.cal === "a" ? "stick" : "c"])})); else if (r.d) r.d.k ? pic_(device(r.d.k, here(r.d) ? r.port !== undefined ? PORTC[r.port] : [.78, .78, .84] : [.5, .5, .5])) : flat(numeral(r.port), -11.2, 7.55, .9, 1, [...PORTC[r.port], 1]);
  else if (r.act) pic_(paintPad(PORTC[R.port.v], pressing(r.act, 1))); else if (r.keys) pic_(comboPad("about", [.86, .86, .92], r.keys, 1)); else sign(val(r), -11.1, 7.55, 1.9, .62, 1, val(r) === "OFF");
  flat(side(r.port !== undefined ? "PORT" : r.keys ? r.of.toUpperCase() + " " + r.side : r.side), -4.6, 8.6, 3.9, .46, [1, 1, 1, 1]); say2(r === R.page ? "Changes what this page shows." : r.port !== undefined ? "Given out again each time the game starts." : r.cal ? "Opens the calibration." : "Setting: changes at once, and is saved.", -8.4, 7.4, 21.4, r === R.page || r.cal ? [.6, .85, .95, 1] : GOLDEN, .5, 0);
  flat(-1, 0, 5.42, 13, .035, [.62, .62, .68, 1]); let y = 5.1; for (const q of L) { if (!q) { const p = q === null, gap = p ? .62 : q === "" ? .1 : .26; flat(-1, 0, y - gap / 2 - .02, 13, p ? .035 : .02, p ? [.62, .62, .68, 1] : [.27, .27, .31, 1]); y -= gap; continue; } say2(q[0], q[1], y, 27, q[2], .5, 0); if (q[4]) say2(q[4], -6.6, y, 20, GREY, .5, 0); y -= .9; }
  S.aboutEnd = y; flat(-1, 0, -7.72, 13, .035, [.62, .62, .68, 1]); say2("Stick: Next setting   B: Back", -13, -8.4, 26, GOLDEN, .54);
}
const slab = (w, h) => once("slab" + w + "," + h, () => { const c = mk(w, h), k = c.getContext("2d"); k.fillStyle = "rgba(0,0,0,.95)"; k.beginPath(); k.roundRect(5, 5, w - 10, h - 10, 34); k.fill(); k.lineWidth = 8; k.strokeStyle = "rgb(150,150,160)"; k.stroke(); return HSD.addTex(w, h, new Uint8Array(k.getImageData(0, 0, w, h).data.buffer)); });
const say2 = (t, x, yy, w, col, sc, al) => text(t, x, yy, w, {sc: sc || .56, col, z: 17.8, al}), say3 = (t, x, yy, w, col, sc) => say2(t, x, yy, w, col, sc, 0), GREY = [.8, .8, .8, 1], GOLDEN = [.86, .68, .3, 1], WHITE = [.95, .95, .95, 1];
const wrap = (s, w, sc) => { const out = []; let l = ""; for (const t of s.split(" ")) { const n = l ? l + " " + t : t; if (l && SIS.width(n, {sc: [sc, sc]}) * .0521 > w) { out.push(l); l = t; } else l = n; } return l ? [...out, l] : out; };
const LISTEN = 8 * 60;
function askPage() { flat(slab(960, 270), 0, -4.5, 9.6, 2.7, [1, 1, 1, 1], {rgb: 1}); say2(pads(PORT()) ? "Put everything of this controller back?" : "Put every button of this controller back?", -9, -2.7, 18, WHITE, .66); say2(NAME[PORT().k] + ", port " + (R.port.v + 1), -9, -4, 18, GREY, .56); say2("A: Yes   B: No", -9, -5.5, 18, GOLDEN, .6); }
const wait = (t, of) => { const k = max(0, 1 - t / of); flat(-1, 0, -7.55, 9, .05, [.3, .3, .3, 1]); flat(-1, -9 + 9 * k, -7.55, 9 * k, .1, [1, .8, .3, 1]); };   // how long it still listens

// ---- the page round them
const panel = (f, o) => KIT.model(M, "MenMainPanel_Top", Object.assign({f: 0, jf: Object.assign({4: T % 800, 41: f}, o && o.bay)}, o));
const two = (a, b) => { text(a, -9.45, -7.92, 18.9, {sc: .7}); text(b, -9.45, -9.03, 18.9, {sc: .7, col: [.86, .68, .3, 1]}); };
const does = r => S.hold ? (S.hold.ask ? (S.hold.at < 4 ? "Stick: Choose   A: Replace   B: Cancel" : "Stick: Choose a port   B: Cancel") : S.hold.at < 4 ? "Stick: Carry   A: Plug in   B: Put back" : "Stick: Carry   A: Leave here   B: Put back") : S.grab ? "Stick: Move   A: Done   B: Undo" : (r.port !== undefined && !r.d.k || (r.cal || r.ph || r.go) && needs() ? "" : r.go ? "A: Open" : r.ph ? (PSET[r.ph].act ? "A: Show the buttons" : "A: Change it on the Phob") : r.port !== undefined ? "A: Move" : r === R.reset ? "A: Reset" : r.cal ? "A: Calibrate" : r.act || r.keys ? "A: Record" + (deep(r) ? "   Z: Depth" : "") : r === R.page ? "A: Next list" : r.round ? "A: Calibrate" : r.n === 2 ? "A: " + (r.words[0] === "OFF" ? "On / Off" : "Change") : "A: Change") + (r.port !== undefined && !r.d.k || (r.cal || r.ph || r.go) && needs() ? "" : "   ") + "Y: Test   X: Details";
const inner = (t, base) => t < 50 ? (base || 3600) + t : loop(t - 50, (base || 3600) + 100, (base || 3600) + 199, (base || 3600) + 120), NOBAY = new Set([60, 65, 70, 71, 72, 73, 74, 75, 76]), titles = id => ({84: KIT.pictures.titleControllers, 85: id === "rumble" ? KIT.scenes[M].models.MenMainPanel_Top[85].d[0].tex[0].tb["10,0"] : KIT.pictures["title" + SECTIONS.find(s => s[0] === id.slice(0, 4) || s[0] === id)[1]]});
function sectionPage() {
  const id = S.page; panel(inner(S.at, id === "rumble" ? 3200 : 0), {hide: S.at < 10 && id !== "rumble" ? PAGEONLY : id === "rumble" ? RUMBLEON : NOBAY, bay: bay(S.at), im: titles(id)}); S.boxes = {};
  if (id === "rumble") { rumblePage(S.at); return say("Player name entry must precede Rumble setting."); }
  M_[id](S.at); const r = S.row;
  if (S.listen) { const s = S.listen, p = PSET[s.row.ph], v = s.val[p.id], last = p.last === UD ? "D-pad up or down" : NICE[p.last], L = v === undefined && !p.act && !/remap|version/.test(p.id) ? ["Not shown yet.", "From " + setWord(p.id, p.lo) + " to " + setWord(p.id, p.hi) + "."] : p.lines(v, s) || [];
    two(s.bad < 200 || s.ok < 110 ? s.why : s.rmp >= 0 ? "Press the button that will be " + NICE[ORDER8[s.rmp]] + "." : L.slice(0, 2).join(" "), s.rmp >= 0 ? "Button " + (s.rmp + 1) + " of 8. To stop, unplug the Phob." : "Hold " + p.hold.map(b => NICE[b]).join(", ") + ", then " + last + ".   A or B alone: Done"); }
  else if (S.cap) { two((PORT().k === 1 ? "Press the key" : pads(PORT()) && PUSH[S.cap.act] ? "Push a stick or press a button" : "Press the button to use") + " for " + spoken(r) + ".", "Wait: leave it as it was"); wait(S.capAt, LISTEN); }
  else if (S.rec) { two("Hold the buttons together, then let go.", "Wait: leave them as they were"); if (!S.rec.peak.size) wait(S.rec.t, LISTEN); }
  else if (S.round) two(...roundSays());
  else if (S.grab === level) two(level.say(), does(level));
  else if (S.errAt < 260) two(S.err[0], S.err[1]);
  else if (S.noteAt < 260) two(S.note[0], S.note[1]);
  else two(S.hold ? carrying() : r.say(r), does(r));
}
const carrying = () => { const h = S.hold, r = S.row, was = h.at < 4 && h.base[h.at], n = NAME[h.d.k]; return h.ask ? n + (h.at < 4 ? ": replace port " + (h.at + 1) + "?" : ": replace which port?") : h.at === 4 ? n + ": in no port." : was && was.k && !same(was, h.d) ? n + ": changes places." : n + ": port " + (h.at + 1) + "."; };
const spoken = r => ({L: "L, all the way", R: "R, all the way", LA: "L, a light press", RA: "R, a light press"})[r.act] || ({SU: "stick up", SD: "stick down", SL: "stick left", SR: "stick right"})[r.act] || (/^[A-Z]$/.test(r.act) ? r.act : r.act === "Start" ? "START" : r.side.replace("D ", "D-pad ").replace("C ", "C-stick ").toLowerCase().replace(/^([dc])-/, q => q.toUpperCase()).replace("mod ", "Mod ").replace(/ [xy]$/, q => q.toUpperCase()));
const PLATES = [0, 1, 2, 4, 5];
function plates(t, start, hover, since, pictures) {   // MenMainConTop_Top's plates (their frame is the number of rows), a MenMainCursor_Top on each
  const m = KIT.scenes[M].models.MenMainConTop_Top, own = !!pictures, n = 5, jf = {3: start + Math.min(19, t)}, gone = start === 340 || start === 380, disc_ = !own || SECTIONS[hover][0] === "rumble", at50 = own ? disc_ ? 1300 : 1400 : 1300 + 50 * PLATES[hover];
  for (let k = 4; k < 14; k++) jf[k] = n; jf[14] = loop(gone ? 60 : Math.min(t, since[hover]), at50, at50 + 49, at50 + 20);
  const o = {f: 0, jf, hide: new Set(gone ? [14] : []), im: disc_ ? undefined : {40: drawing(SECTIONS[hover][0])}}, X = HSD.pose(m, o).X; HSD.draw(m, o);
  const cur = KIT.scenes[M].models.MenMainCursor_Top, label = cur[3].d[0].tex[0], name = row => label.tb[(label.an.tr.filter(q => q.t === 1).map(q => HSD.ev(q.k, 80 + 2 * row) | 0)[0]) + ",0"];
  for (let k = 0; k < n; k++) {
    const on = k === hover, s = since[k], hide = new Set(on ? [11] : [11, 9]); if (!on || s > 10) hide.add(9);
    HSD.draw(cur, {f: 0, root: X[4 + k], hide, im: {3: own ? SECTIONS[k][0] === "rumble" ? name(0) : KIT.pictures["label" + SECTIONS[k][1]] : k === 0 ? KIT.pictures.labelControllers : k === 2 ? KIT.pictures.labelVideo : name(PLATES[k])}, jf: {2: (on ? 50 : 0) + T % 50, 3: on ? 1 : 0, 4: on ? loop(s, 50, 250, 50) : Math.min(49, s), 9: Math.min(10, s)}});
  }
}
// The window on the right is the panel's own (joints 60 and 74); in it the plates' joint 40, a white line drawing of the page to come. Rumble's is Melee's.
// Ours keep the frame and the row of icons of Screen Display's, off the disc; what is inside is drawn here, a pixel a line, dim where Melee dims.
function drawing(id) {
  return once("next" + id, () => {
    const [w, h, px] = KIT.pixels[KIT.scenes[M].models.MenMainConTop_Top[40].d[0].tex[0].tb["6,0"]], c = mk(w, h), g = c.getContext("2d"), d = g.createImageData(w, h); d.data.set(px); g.putImageData(d, 0, 0); g.clearRect(6, 18, w - 12, h - 24);
    const W = "#fff", D = "rgba(255,255,255,.42)", B = (x, y, a, b, col, t) => { g.strokeStyle = col || W; g.lineWidth = t || 1; const o = (t || 1) % 2 / 2; g.strokeRect(x + o, y + o, a - 2 * o, b - 2 * o); }, F = (x, y, a, b, col) => { g.fillStyle = col || W; g.fillRect(x, y, a, b); }, C = (x, y, r, col, t) => { g.strokeStyle = col || W; g.lineWidth = t || 1; g.beginPath(); g.arc(x, y, r, 0, 7); g.stroke(); };
    const plate = (word, x, y, a, col) => { g.fillStyle = col || W; g.beginPath(); g.roundRect(x, y, a, 9, 2); g.fill(); g.globalCompositeOperation = "destination-out"; g.drawImage(ink(word).c, x + 3, y + 2, a - 6, 5); g.globalCompositeOperation = "source-over"; };
    const pad_ = (x, y, a, dim) => { const q = mk(AW, AH); gamecube(q.getContext("2d"), [1, 1, 1], {}); g.save(); g.globalAlpha = dim || 1; g.imageSmoothingQuality = "high"; g.drawImage(q, x, y, a, a * AH / AW); g.restore(); };
    ({
      ports() { B(8, 22, 112, 11, W); for (let i = 0; i < 4; i++) { const x = 8 + i * 28.5 | 0, on = i < 2, col = on ? W : D; C(x + 13, 27.5, 3.5, col); if (on) F(x + 13, 30, 1, 16); B(x, 36, 27, 30, col); if (on) pad_(x + 1, 43, 25); g.drawImage(tinted(cvs(numeral(i)), on ? W : "#7a7a7a"), x + 18, 23, 7, 9); } B(8, 69, 112, 18, D); for (let i = 0; i < 3; i++) pad_(14 + i * 25, 71, 20, .6); B(8, 89, 112, 8, D); F(98, 91, 18, 4, D); },
      buttons() { B(41, 21, 46, 76, W, 2); pad_(43, 30, 42); F(63, 22, 1, 9); C(53, 76, 7, W); g.drawImage(ink("A").c, 50, 73, 6, 6); C(76, 76, 7, W); g.drawImage(ink("B").c, 73, 73, 6, 6); F(62, 76, 5, 1); for (const x of [7, 89]) { B(x, 26, 32, 71, W); for (let i = 1; i < 7; i++) F(x, 26 + i * 10, 32, 1, D); F(x + (x < 50 ? 11 : 20), 26, 1, 71, D); for (let i = 0; i < 7; i++) F(x < 50 ? x + 2 : x + 22, 29 + i * 10, 8, 4, i === 1 ? W : D); } },
      phob() { const P = (x, y, r, col, t) => { g.strokeStyle = col; g.lineWidth = t || 1; g.beginPath(); for (let i = 0; i < 9; i++) g.lineTo(x + r * cos(i * PI / 4), y - r * sin(i * PI / 4)); g.stroke(); }, F = (x, on) => { B(x - 17, 24, 34, 72, D); P(x, 48, 14, on ? W : D, 1.5); for (let i = 0; i < 16; i++) { const a = i * PI / 8; g.fillStyle = on ? W : D; g.beginPath(); g.arc(x + 14 * cos(a), 48 - 14 * sin(a), i % 2 ? .9 : 1.5, 0, 7); g.fill(); } C(x + (on ? 7 : 0), on ? 41 : 48, 4, on ? W : D, 1.5); B(x - 17, 74, 34, 11, on ? W : D); B(x - 17, 85, 34, 11, D); }; F(22, 1); F(98, 0); pad_(43, 34, 34); B(43, 74, 34, 22, D); },
      shortcuts() { for (const x of [8, 66]) { B(x, 23, 54, 73, W); pad_(x + 2, 40, 24); F(x + 14, 29, 1, 12); F(x + 14, 29, 26, 1); F(x + 40, 29, 1, x < 50 ? 10 : 12); F(x, 74, 54, 1, D); F(x, 85, 54, 1, D); F(x + 38, 85, 1, 11, D); plate("ON", x + 40, 86, 13, W); F(x + 4, 78, 40, 3, D); } B(35, 39, 24, 18, W); for (let i = 0; i < 2; i++) F(39, 43 + i * 6, 16, 4, i ? D : W); B(93, 45, 25, 12, W); F(108, 34, 1, 18); g.fillStyle = W; g.beginPath(); g.moveTo(109, 34); g.lineTo(117, 37); g.lineTo(109, 41); g.fill(); },
    })[id]();
    return HSD.addTex(w, h, new Uint8Array(g.getImageData(0, 0, w, h).data.buffer));
  });
}
const PAGEONLY = new Set([65, 70, 71, 72, 73, 75, 76]), RUMBLEON = new Set([60, 65, 71, 72, 74, 75, 76]), bay = t => { const f = t < 50 ? 850 + t : loop(t - 50, 900, 999, 920); return {60: f, 74: f}; };   // the window shuts in 10 frames and opens in 10 when the menu changes
const window_ = (from, t) => ({hide: from && t < 10 ? NOBAY : PAGEONLY, bay: bay(t)});
function list() { panel(inner(S.back ? 90 + S.at : S.at), Object.assign(window_(S.back, S.at), {im: {85: KIT.pictures.titleControllers}})); plates(S.at, S.back ? 360 : 320, S.sec, S.since, true); say(SECTIONS[S.sec][2]); }
function options() { const t = S.at; panel(t < 50 ? 3650 + t : loop(t - 50, 900, 999, 920), t < 50 ? Object.assign(window_(false, t), {im: {85: KIT.pictures.titleControllers}}) : {}); plates(t, 360, S.hover, S.since); say(OPTIONS[S.hover]); }
function leaving() {   // the page just left, for the frames its going takes
  const t = S.outAt, old = [999, 999, 999, 999, 999]; if (S.out === "options" && t < 20) plates(t, 340, 0, old); else if (S.out === "controllers" && t < 20) plates(t, S.page === "options" ? 380 : 340, S.sec, old, true);
  else if (S.out === "rumble" && t < 20) rumblePage(99, t); else if (M_[S.out] && t < 5) M_[S.out](9 - t);
}

// ---- what the buttons do
function open(page, back) { S.listen = null; S.out = S.page; S.outAt = 0; S.page = page; S.at = 0; S.cool = 5; S.back = !!back; S.on = 99; S.grab = S.cap = S.rec = S.hold = S.round = null; S.errAt = 999; S.since.fill(999); }
function set(r, v, d) { if (v === r.v) return; r.f = r.e; r.v = v; r.k = 0; r.way = d; }
const note = (a, b) => { S.note = [a, b]; S.noteAt = 0; };
const error = (a, b) => { S.err = [a, b]; S.errAt = 0; S.no = 0; };
// a controller carried from place to place: what stood where it is put goes to where it came from
function pick(r) { const d = Object.assign({}, r.d); S.hold = {d, base: P4.map(q => q.d), from: r.port !== undefined ? r.port : 4, at: r.port !== undefined ? r.port : 4}; r.k = 20; }
function carry(at) { const h = S.hold; if (at < 0 || at > 4) { S.no = 0; return; } h.at = at; if (at < 4) h.col = at; const a = h.base.slice(); if (h.from < 4) a[h.from] = at < 4 ? h.base[at] : {k: 0, i: 0}; if (at < 4) a[at] = h.d; P4.forEach((r, i) => r.d = a[i]); S.row = at < 4 ? P4[at] : R["l" + loose().findIndex(d => same(d, h.d))] || P4[h.from]; S.on = 0; }
function putBack() { const h = S.hold; P4.forEach((r, i) => r.d = h.base[i]); S.row = h.row || (h.from < 4 ? P4[h.from] : R["l" + loose().findIndex(d => same(d, h.d))]); S.hold = null; S.row.k = 5; }
const busy_ = () => S.hold || S.round || S.grab || S.full || S.cal || S.listen || S.cap || S.rec || S.about || S.ask;   // the mockup's own buttons
const OUTBYHAND = new Set();   // GameCube controllers someone put on the shelf: they wait there for a button
function seat() {   // a GameCube controller is known as soon as it is plugged in: it takes an empty port by itself, before any other kind
  let last = null; for (const d of loose()) if (d.k === 2 && !OUTBYHAND.has(devKey(d)) && nextPort()) { last = nextPort(); last.d = d; last.k = 0; } if (last) note(NAME[2] + ": port " + (last.port + 1) + ".", "It took the free port by itself."); return last;
}
function replace(d) { const l = R["l" + loose().findIndex(q => same(q, d))]; S.hold = {d, base: P4.map(q => q.d), from: 4, at: 4, ask: 1, row: S.row}; S.row = l; l.k = 20; S.on = 0; S.no = 99; S.errAt = S.noteAt = 999; }   // no port is free: whoever pressed chooses which one
function claim(d) { const at = P4.find(r => same(r.d, d)), to = at || nextPort(); if (to) to.k = 0; if (at) return; OUTBYHAND.delete(devKey(d)); if (!to) return S.page === "ports" ? replace(d) : note("All four ports are taken.", "Choose one to replace in Ports."); to.d = d; fresh(); note(NAME[d.k] + ": port " + (to.port + 1) + ".", nextPort() ? "The next one takes the next free port." : "All four ports are taken now."); }
const cancel = () => { S.cap = S.rec = null; S.no = 0; };
const tells = () => note(NAME[PORT().k] + ", port " + (R.port.v + 1) + ".", "For another one, press a button on it.");
function takes() {   // Mapping and Phob are about the controller that pressed a button last; Phob only takes a GameCube controller
  const p = myPort(); if (!/^(buttons|phob.?)$/.test(S.page) || p === R.port.v || /^phob/.test(S.page) && ME.d.k !== 2) return false; R.port.v = p; R.port.k = 0; fresh(); tells(); return true;
}
function heard(b, name) {   // a button pressed while the page listens for one; name: a key, or a stick's direction
  if (S.cap && S.capAt > 12) { const r = S.cap, d = PORT(), n = name || (pads(d) && PUSH[r.act] && /^(up|down|left|right)$/.test(b) ? "LS " + b.toUpperCase() : rawName(d, b)); if (!n) return; const o = place(d, r.act, n), its = a => label({act: a});
    if (o.no) { S.cap = null; S.cool = 8; return error(its(o.no) + " has that button already.", "A light press needs a button of its own."); } if (o.traded) { R["b" + o.traded].k = 0; note(its(r.act) + " and " + its(o.traded) + " traded places.", "One button does one thing."); } else S.noteAt = 999;
    if (r.act[1] === "A") R["b" + r.act[0]].k = 0;
    r.k = 0; S.cap = null; S.tap = 0; S.cool = 8; return; }
  if (S.rec && S.rec.t > 12) { S.rec.peak.add({a: "A", b: "B", x: "X", y: "Y", z: "Z", l: "L", r: "R", start: "START", up: "D-UP", down: "D-DOWN", left: "D-LEFT", right: "D-RIGHT", dup: "D-UP", ddown: "D-DOWN", dleft: "D-LEFT", dright: "D-RIGHT"}[b]); S.rec.last = S.rec.t; }
}
function recorded() {
  const {r, peak} = S.rec, l = ["L", "R", "Z", "A", "B", "X", "Y", "START", "D-UP", "D-DOWN", "D-LEFT", "D-RIGHT"].filter(k => peak.has(k)); S.rec = null; S.cool = 8;
  if (r.of === "menu" && l.length === 1 && !l[0].startsWith("D-")) return error("One button the game uses would open it always.", "Hold two, or use a D-pad direction."); r.keys = l; r.k = 0; S.tap = 0; set(R[r.of], 1, 1);
}
function press(b, who) {
  if (S.full) return; if (S.cal || S.listen) return; if (S.cap || S.rec) return heard(b); if (S.cool > 0) return; if (S.round) return roundPress(b); const ud = b === "up" || b === "down"; if (b === "z") { if (deep(S.row) && !S.grab && !S.ask && !S.about) { level.way = 0; S.from = level.v; S.grab = level; S.tap = 0; } return; }
  if (S.page === "options") { if (S.at < 20) return; if (ud) { S.since[S.hover] = 0; S.hover = (S.hover + (b === "up" ? 4 : 1)) % 5; S.since[S.hover] = 0; } if ((b === "a" || b === "start") && S.hover === 0) { S.sec = 0; open("controllers"); } return; }
  if (S.page === "controllers") {
    if (b === "b") { S.hover = 0; return open("options", 1); } if (S.at < 20) return; if (ud) { S.since[S.sec] = 0; S.sec = (S.sec + (b === "up" ? 4 : 1)) % 5; S.since[S.sec] = 0; }
    if (b === "a" || b === "start") { const id = SECTIONS[S.sec][0]; if (/^(buttons|phob)$/.test(id)) { if (myPort() < 0) return claim(ME.d); R.port.v = myPort(); } open(id); if (id === "buttons" || id === "phob" && !NOPHOB()) tells(); if (id !== "rumble") { S.row = id === "shortcuts" ? R.menukeys : id === "phob" ? R.goA : live(id)[0]; S.on = 0; S.no = 99; } } return;
  }
  if (S.page === "rumble") { if (b === "b") return open("controllers", 1); return rumblePress(b, who); }
  const r = S.row, dir = {left: [-1, 0], right: [1, 0], up: [0, 1], down: [0, -1]}[b]; if (S.at < 16) return;
  if (!S.hold && myPort() < 0) return void claim(ME.d);   // the controller in your hands, left out: its next press takes a port, like any other
  if (!S.ask && !S.about && takes()) return;   // the first press of another controller only makes the page about it

  if (S.ask) { if (b === "a") { delete TABLES[devKey(PORT())]; delete FINE[devKey(PORT())]; S.ask = null; R.reset.k = 0; for (const q of live()) if (q.act) q.k = 0; } else if (b === "b") S.ask = null; return; }
  if (S.about) { if (b === "b" || b === "x") S.about = false; else if (dir) { const L = live(); S.row = L[(L.indexOf(r) + (dir[0] || -dir[1]) + L.length) % L.length]; S.on = 0; } return; }
  if (S.hold) {
    if (b === "a" || b === "start") { const h = S.hold, was = h.ask && h.at < 4 && h.base[h.at]; if (h.ask && h.at === 4) { S.no = 0; return; } S.hold = null; if (h.ask) ME.d = h.d; h.at === 4 ? OUTBYHAND.add(devKey(h.d)) : OUTBYHAND.delete(devKey(h.d)); if (S.row.port !== undefined) S.row.k = 0; if (h.from < 4 && h.from !== h.at) P4[h.from].k = 0; if (S.row.loose !== undefined) S.row = P4[h.from]; if (!seat() && was) note(NAME[h.d.k] + ": port " + (h.at + 1) + ".", NAME[was.k] + ": not in use now."); return; }
    if (b === "b") return putBack(); if (!dir || S.did === T) return; S.did = T; const h = S.hold; if (h.at === 4) h.ask && dir[0] ? carry(dir[0] < 0 ? 0 : 3) : dir[1] > 0 ? carry(h.col === undefined ? max(0, P4.findIndex(q => !q.d.k)) : h.col) : S.no = 0; else if (dir[0]) h.at + dir[0] > 3 ? S.no = 0 : carry(h.at + dir[0]); else dir[1] < 0 ? carry(4) : S.no = 0; return;
  }
  if (S.grab) {
    const r = S.grab;
    if (b === "a" || b === "start") { S.grab = null; S.tap = 0; return; } if (b === "b") { set(r, S.from, -1); S.grab = null; return; } if (!dir || S.did === T) return; S.did = T;
    const by = dir[0] || (r.num ? dir[1] : -dir[1]), v = clamp(r.v + by, 0, r.n - 1); v === r.v ? S.no = 0 : set(r, v, by); return;
  }
  S.errAt = S.noteAt = 999; if (b === "b") { if (/^phob./.test(S.page)) { const from = S.page; open("phob", 1); S.row = {phoba: R.goA, phobc: R.goC, phobm: R.goM}[from] || S.rowWas || R.goL; S.no = 99; return; } return open("controllers", 1); } if (b === "x") { S.about = true; return; } if (b === "y") return test(true);
  if (dir) { const to = toward(r, dir); if (to && to !== r) { S.row = to; S.on = 0; S.no = 99; } return; } if (b !== "a") return;
  if (r.sec.startsWith("phob")) {
    const n = needs(); if (n) return error(...n); 
    if (r.go) { S.rowWas = r; open(r.go); S.row = {phoba: R.p_sx, phobc: R.p_cmx, phobm: R.p_raw}[r.go] || R[r === R.goR ? "p_rm" : "p_lm"]; S.on = 0; S.no = 99; return; }
    if (r.cal) return followPhob(r.cal); if (r.ph) return PHX.open ? listen(r) : followPhob("a", "set", r);
  }
  if (r.port !== undefined || r.loose !== undefined) { if (r.d.k) return pick(r); S.no = 0; return; } if (r === R.reset) { S.ask = {}; return; } if (r === R.page) { set(r, (r.v + 1) % 3, 1); S.tap = 0; return; } if (r.round) { S.round = {w: r.round, st: "mid", t: 0, c: [0, 0], data: Array(32).fill(0)}; return; } if (r.act) { S.cap = r; S.capAt = 0; return; } if (r.keys) { S.rec = {r, t: 0, last: 0, peak: new Set()}; return; }
  if (r.n === 2) { set(r, 1 - r.v, r.v ? -1 : 1); S.tap = 0; return; } S.from = r.v; S.grab = r; S.tap = 0; r.way = 0;
}
const fresh = () => { if (S.page === "buttons" && !live("buttons").includes(S.row)) S.row = live("buttons")[0]; };

function test(on) { S.full = on; S.at = on ? 0 : 20; S.leave = 0; S.cool = 10; if (on) S.testPort = /^(buttons|phob)/.test(S.page) ? myPort() : S.row.port !== undefined && S.row.d.k ? S.row.port : max(0, P4.findIndex(r => r.d.k)); }
// the part the stick points at: the nearest that way, straight ahead before off to the side; past the last one, round to the far side
function toward(r, [dx, dy]) {
  const L = live(), me = S.boxes[r.id]; if (!me) return L[0]; const mid = (b, k) => (b[2 * k] + b[2 * k + 1]) / 2, a = dx ? 0 : 1, o = 1 - a, s = dx || dy; let best = null, far = null;
  for (const q of L) { const b = S.boxes[q.id]; if (q === r || !b) continue; const along = (mid(b, a) - mid(me, a)) * s, side = max(0, max(b[2 * o], me[2 * o]) - min(b[2 * o + 1], me[2 * o + 1])), off = abs(mid(b, o) - mid(me, o)), beyond = s > 0 ? b[2 * a] - me[2 * a + 1] : me[2 * a] - b[2 * a + 1];
    if (beyond > -.6) { const w = along + side * 3 + off * .3; if (!best || w < best[0]) best = [w, q]; } else if (along < -1 && side < .2) { const w = along + off * .3; if (!far || w < far[0]) far = [w, q]; } }
  return (best || far || [])[1];
}
const combo = () => ["l", "r", "start"].every(isDown);
seat(); S.noteAt = 999;
return {
  S, R, ROWS, P4, RB, press, live, IN,
  key(code, on) {   // a key of the real keyboard, by its place. True: the page took it for the button it listens for
    const n = keyName(code); if (!n) return false; on ? IN.keys.add(n) : IN.keys.delete(n); if (!on || !S.cap || PORT().k !== 1) return false; if (code === "Escape") { cancel(); S.cool = 8; } else heard("", n); return true; },
  blur() { IN.keys.clear(); },
  combo_() { const s = S.cal; if (s) for (const b of ASKS(s)) IN.pulse[b] = T + (s.st === "wake" ? 10 : 80); const l = S.listen; if (l && l.rmp < 0) for (const b of PSET[l.row.ph].hold) IN.pulse[b] = T + 170; return !!s || !!l; }, aim(x, y) { IN.mouse = x === null ? null : [x * 17.2, y * 12.9]; if (!S.cal || x === null) { IN.aim = null; return; } const v = [(x * 17.2 - GX) / GR, (y * 12.9 - GY) / GR]; IN.aim = v; }, hold(b, on) { on ? IN.down.add(b) : IN.down.delete(b); }, tap(b) { IN.pulse[b] = T + 14; },
other() { if (busy_()) return; if (/^(buttons|phob.?)$/.test(S.page)) { const n = HERE.length, i = HERE.findIndex(q => same(q, ME.d)); for (let j = 1; j < n; j++) { const d = HERE[(i + j) % n], has = P4.some(r => same(r.d, d)); if (!has && !nextPort()) continue; ME.d = d; if (!has) claim(d); if (!takes() && /^phob/.test(S.page) && d.k !== 2) note(NAME[d.k] + ", port " + (myPort() + 1) + ".", NOTGC); return; } return; }
     const d = loose()[0]; if (d) claim(d); else note("Nothing is waiting.", "Every controller plugged in has a port."); },   // a button on the controller that waits first
  plug_() { if (busy_()) return; const r = S.row, d = r.port ? r.d : null; if (d && d.k > 1 && !same(d, ME.d)) { HERE.splice(HERE.findIndex(q => same(q, d)), 1); OUT.push(d); OUTBYHAND.delete(devKey(d)); r.d = {k: 0, i: 0}; r.k = 0; seat() || note(NAME[d.k] + ": unplugged.", "Port " + (r.port + 1) + " is free again."); } else if (OUT.length) { const q = OUT.pop(); HERE.push(q); seat() || note(NAME[q.k] + ": plugged in.", "It waits for a button."); } fresh(); },
  tick() {
    T++; S.at++; S.outAt++; S.no++; S.tap++; S.on++; S.errAt++; S.noteAt++; if (S.cool) S.cool--; for (let k = 0; k < 5; k++) S.since[k]++; for (const r of ROWS) { r.k++; const a = min(1, MO.rise(r.k)); r.e = a >= 1 || r.f === undefined ? r.v : lerp(r.f, r.v, a); }
    for (const p of navigator.getGamepads ? navigator.getGamepads() : []) if (p && p.buttons.length > 9) { const on = i => p.buttons[i] && p.buttons[i].pressed, x = p.axes.map(v => abs(v) < .06 ? 0 : v), now = {a: on(0), b: on(1), x: on(2), y: on(3), z: on(5), l: on(6), r: on(7), start: on(9), dup: on(12), ddown: on(13), dleft: on(14), dright: on(15), lb: on(4), ls: on(10), rs: on(11)}; if (p.buttons.some(q => q.pressed) || x.some(v => v)) IN.real = true;
      IN.was = IN.was || {}; for (const n in now) { if (now[n] && !IN.was[n]) { IN.down.add(n); if ((S.cap || S.rec || S.cal && /^[lrz]$/.test(n)) && !/^(a|b|x|y|start)$/.test(n)) (S.cal ? press : heard)(n.replace(/^d(?=up|down|left|right)/, "")); } if (!now[n] && IN.was[n]) IN.down.delete(n); IN.was[n] = now[n]; } if (IN.real) { IN.raw = [p.axes[0] || 0, -(p.axes[1] || 0), p.axes[2] || 0, -(p.axes[3] || 0)]; IN.axes = [x[0] || 0, -(x[1] || 0), x[2] || 0, -(x[3] || 0)]; IN.lt = p.buttons[6].value; IN.rt = p.buttons[7].value; } break; }
    if (S.grab) { const d = ["left", "right", "up", "down"].find(b => IN.down.has(b)), n = S.grab.n; S.rep = d ? (S.rep || 0) + 1 : 0; if (S.rep > 24 && S.rep % 3 === 0 && n > 6) { const s = d === "right" || d === "up" ? 1 : -1, v = clamp(S.grab.v + s * (n > 60 && S.rep > 70 ? 5 : 1), 0, n - 1); if (v !== S.grab.v) { set(S.grab, v, s); S.grab.k = 9; } } } else S.rep = 0;
    if (S.cal) followTick(); else if (S.listen) listenTick(); if (S.round) roundTick();
    if (S.cap && S.capAt > 12 && IN.real && pads(PORT())) for (const [k, n] of Object.entries(strengths(PORT()))) if (/^[LR]S .*(UP|DOWN|LEFT|RIGHT)$/.test(k) && n > .6) { heard("", k); break; }
    if (S.cap && ++S.capAt >= LISTEN) cancel(); if (S.rec) { S.rec.t++; if (S.rec.peak.size && !["a", "b", "x", "y", "z", "l", "r", "start", "up", "down", "left", "right", "dup", "ddown", "dleft", "dright"].some(isDown) && S.rec.t - S.rec.last > 30) recorded(); else if (S.rec.t >= LISTEN) cancel(); }
    if (S.full) { const q = reading(tester()); for (const id of ["menu", "clip"]) if (R[id].v && R[id + "keys"].keys.every(k => q.acts.some(a => (DPAD[a] || ACTS[a].replace(" CLICK", "")) === k))) S[id + "At"] = T; for (const [k, v] of [["s", q.st.stick], ["c", q.st.c]]) { TRAIL[k].push(v); if (TRAIL[k].length > 40) TRAIL[k].shift(); } S.leave = isDown("b") && S.at > 20 ? S.leave + 1 : 0; if (S.leave > 60) test(false); if (combo() && !S.swap) { let n = tester(); do n = (n + 1) % 4; while (!P4[n].d.k && n !== tester()); S.testPort = n; }; S.swap = combo(); }
  },
  draw() {
    if (!KIT.scenes[M].full) setup(); gl.clearColor(0, 0, 25 / 255, 1); gl.clear(gl.COLOR_BUFFER_BIT); KIT.model(M, "MenMainBack_Top", {f: T % 800});
    if (S.page === "options") options(); else if (S.page === "controllers") list(); else if (S.full) testPage(); else if (S.cal) realPage(); else { sectionPage(); if (S.about) aboutPage(); if (S.ask) askPage(); }
    if (S.outAt < 20) leaving();
  },
};
})();
