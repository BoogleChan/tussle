// SPDX-License-Identifier: GPL-2.0-or-later
// 1-P Mode > Training: Training CE's event menu with its events in tabs (L and R), and at the right Screen Display's
// television showing the event played by the disc's fighters, over Rumble's controller and table. MnMaAll's panel, back, camera, lights and fog; numbers are its frames.
"use strict";
const MOCKUP = (() => {
const M = "menu", PANEL = "MenMainPanel_Top", Z = 17.2;
const UZ = z => 2 * (51 - z) * Math.tan(41.539 * Math.PI / 360) / 480, U = UZ(Z), X = x => (x - 320) * U, Y = y => (240 - y) * U;
const loop = (t, a, b, l) => t <= b - a ? a + t : l + (t - (b - a)) % (b - l);   // AnimLoopSettings: start, end, loop
const LINE = [130 / 255, 168 / 255, 214 / 255], GREY = [.72, .72, .72], WHITE = [1, 1, 1], GOLD = [128 / 255, 84 / 255, 0];
const S = {tab: 1, row: 0, at: 0, tabAt: 99, oldTab: 1, dir: 1, rowAt: 99, shown: "wavedash", showAt: 0, demo: 0, win: 0, page: "list", pageAt: 0, press: {l: 99, r: 99}, note: "", noteAt: 999, T: 0, rows: [0, 0, 0, 0, 0, 0], fig: 10, figAt: 99, into: 0};
const best = {wavedash: "14", lcancel: "31", ledgedash: "9", eggs: "27", sdi: "6", underfire: "01:12:43", shined: "38", techchase: "5"};
const rowsOf = t => TABS[t].rows || has(WHO[S.fig][0]);
const icons = () => !TABS[S.tab].rows && !S.into;   // choosing a fighter, not yet one of their events
const id = () => rowsOf(S.tab)[S.row], ev = () => EV[id()], sid = () => id() + (TABS[S.tab].rows ? "" : ":" + WHO[S.fig][0]);   // sid: with its fighter, in the Characters tab

// ---- flat shapes and text on the page, in 640x480
const poly = (p, col, a, o) => { const q = []; for (let i = 1; i < p.length - 1; i++) for (const [x, y] of [p[0], p[i], p[i + 1]]) q.push(X(x), Y(y), Z, 0, 0); HSD.quads(-1, q, [...col, a === undefined ? 1 : a], o); };
const box = (x0, y0, x1, y1, col, a) => poly([[x0, y0], [x1, y0], [x1, y1], [x0, y1]], col, a);
const line = (p, w, col, a) => { for (let i = 0; i < p.length - 1; i++) { const [x0, y0] = p[i], [x1, y1] = p[i + 1], d = Math.hypot(x1 - x0, y1 - y0) || 1, nx = -(y1 - y0) / d * w / 2, ny = (x1 - x0) / d * w / 2, ex = (x1 - x0) / d * w / 2, ey = (y1 - y0) / d * w / 2; poly([[x0 + nx - ex, y0 + ny - ey], [x1 + nx + ex, y1 + ny + ey], [x1 - nx + ex, y1 - ny + ey], [x0 - nx - ex, y0 - ny - ey]], col, a); } };
const pic = (t, x0, y0, x1, y1, col, a, o) => { o = o || {}; const v0 = o.flip ? 1 - (o.v0 || 0) : 0, v1 = o.flip ? 0 : 1, z = Z; HSD.quads(t, [X(x0), Y(y0), z, 0, v0, X(x1), Y(y0), z, 1, v0, X(x1), Y(y1), z, 1, v1, X(x0), Y(y0), z, 0, v0, X(x1), Y(y1), z, 1, v1, X(x0), Y(y1), z, 0, v1], [...(col || WHITE), a === undefined ? 1 : a], o); };
function text(s, x, y, o) {   // x: left, middle or right by o.al (0, 1, 2); y: the middle of its capitals; o.w: no wider than
  o = o || {}; const k = o.k || .6, w0 = SIS.width(s, {sc: [k, k]}), fx = o.w && w0 > o.w ? o.w / w0 : 1, w = w0 * fx, x0 = x - (o.al === 1 ? w / 2 : o.al === 2 ? w : 0), a = [];
  for (const [p, q, r, t, u0, v0, u1, v1] of SIS.quads(s, {x: 0, y: 0, sc: [k, k]})) { const A = [X(x0 + p * fx), Y(y + q - 16 * k), Z, u0, v0], B = [X(x0 + r * fx), Y(y + q - 16 * k), Z, u1, v0], C = [X(x0 + r * fx), Y(y + t - 16 * k), Z, u1, v1], D = [X(x0 + p * fx), Y(y + t - 16 * k), Z, u0, v1]; a.push(...A, ...B, ...C, ...A, ...C, ...D); }
  HSD.quads(FONT, a, [...(o.col || [.9, .9, .9]), o.a === undefined ? 1 : o.a]); return w;
}

// ---- the panel: 1-P Mode > Training's own frames (mn_803EAE8C), with Event Match's score bar and character button
const EVENT_JOINTS = [77, 89, 91, 101, 104, 105];
let hd, conHide;
function setup() {
  KIT.scenes[M].full = true; KIT.scenes[M].lights.forEach(l => { if ((l.fl & 3) === 2) l.k = .000337; }); KIT.scenes[M].lights[1].c = [0x5A, 0x73, 0xFF, 255];   // 1-P Mode's color (mn_804D4B50)
 
  hd = new Set(); KIT.scenes[M].models[PANEL].forEach((j, i) => { if (i === 88) j.d.forEach((_, d) => hd.add(i + "," + d)); });
  conHide = new Set([2, 3, 11]);
  for (const f of Object.values(KIT.fighters)) for (const n in f.anims) { const A = f.anims[n]; if (A.tr[1]) A.tr[1] = A.tr[1].filter(q => q.t !== 7); }   // where it stands is the scene's
  glow = soft(128, d => Math.max(0, 1 - d) ** 1.5); disc = soft(128, d => d < .92 ? .35 + .5 * d ** 3 : d < 1 ? .95 * (1 - (d - .92) / .08) : 0);
  hexa = shape(128, g => { for (const [r, w] of [[58, 5], [40, 3]]) { g.beginPath(); for (let i = 0; i <= 6; i++) { const a = i * Math.PI / 3 + Math.PI / 6; g.lineTo(64 + r * Math.cos(a), 64 + r * Math.sin(a)); } g.lineWidth = w; g.stroke(); } });
}
let glow, disc, hexa;
const soft = (n, f) => { const b = new Uint8Array(n * n * 4); for (let y = 0; y < n; y++) for (let x = 0; x < n; x++) b.set([255, 255, 255, 255 * Math.min(1, f(Math.hypot(x - n / 2 + .5, y - n / 2 + .5) / (n / 2)))], (y * n + x) * 4); return HSD.addTex(n, n, b); };
const shape = (n, f) => { const c = document.createElement("canvas"); c.width = c.height = n; const g = c.getContext("2d"); g.strokeStyle = g.fillStyle = "#fff"; f(g); return HSD.addTex(n, n, new Uint8Array(g.getImageData(0, 0, n, n).data.buffer)); };
function panel() {
  const f = loop(S.at, 2000, 2049, 2049), g = S.at < 50 ? f : loop(S.at - 50, 2100, 2199, 2120), e = Math.min(1449, 1400 + S.at), jf = {4: S.T % 800, 41: g};
  for (const j of EVENT_JOINTS) jf[j] = e;
  const wf = S.at < 50 ? f : 2100; jf[60] = jf[74] = wf;
  KIT.model(M, PANEL, {f: 0, jf, hd, jt: {59: [WX, null, null], 63: [wide(63, wf), null, null], 64: [wide(64, wf), null, null]}});
  if (S.at >= 10) KIT.model(M, "MenMainConEv_Top", {f: S.T % 200, hide: conHide, jf: {4: 25, 9: ev().time ? 1 : 0}});
}
const wide = (j, f) => { const q = KIT.scenes[M].models[PANEL][j], k = q.an && q.an.tr.find(x => x.t === 5), v = k ? HSD.ev(k.k, f) : q.t[0]; return v * (1 - WX * 1.06 / 4.4); };   // its right side stays where it is
const WX = -1.42;   // the window's left side, moved out by this much for a wider picture

// ---- the tabs, in the shape of the panel's own title tab
const TY0 = 85, TY1 = 106, TW = [52, 90, 72, 80, 104, 98], TX = (() => { let x = 92; return TW.map(w => { const a = x; x += w - 7; return a; }); })();
function tabs() {
  const on = Math.min(1, S.at / 10), slant = 11, end = 556;
  const draw = i => {
    const x0 = TX[i], x1 = x0 + TW[i], sel = i === S.tab, g = sel ? Math.min(1, S.tabAt / 5) : i === S.oldTab ? Math.max(0, 1 - S.tabAt / 5) : 0;
    const p = [[x0, TY1], [x0 + slant, TY0], [x1, TY0], [x1 - slant, TY1]];
    poly(p, [.10 + .10 * g, .11 + .13 * g, .36 + .30 * g], (.72 + .2 * g) * on);
    if (g > 0) for (let k = 0; k < 3; k++) { const x = x1 - 5 - k * 4.2; line([[x - slant + 1, TY1 - 1], [x - 1, TY0 + 1]], 1.2, [.36, .42, .95], .8 * g * on); }   // the title tab's three strokes
    const c = [.30 + .22 * g, .36 + .28 * g, .80 + .2 * g]; line([[x0, TY1], [x0 + slant, TY0], [x1, TY0], [x1 - slant, TY1]], 1.3 + .5 * g, c, on);
    const t = KIT.pictures["tab_" + TABS[i].k], h = 13.6, w = Math.min(KIT.pixels[t][0] * h / 28 * 1.02, TW[i] - 22), m = (x0 + x1) / 2 - (sel ? 4 : 0), v = .5 + .5 * g;
    pic(t, m - w / 2, 96 - h / 2 + .6, m + w / 2, 96 + h / 2 + .6, [v, v, v], on, {});
  };
  for (let i = TABS.length - 1; i >= 0; i--) if (i !== S.tab) draw(i);
  const a = TX[S.tab], b = a + TW[S.tab] - slant; line([[66, TY1], [a, TY1]], 1.8, [.42, .5, .96], on); line([[b, TY1], [584, TY1]], 1.8, [.42, .5, .96], on); draw(S.tab);
  for (const [c, x, d] of [["L", 77, "l"], ["R", 566, "r"]]) {   // the triggers: pressed, they light and go down
    const k = S.press[d], g = k < 8 ? 1 - k / 8 : 0, y = 95.5 + (k < 4 ? 1.5 : 0);
    poly(c === "L" ? [[x - 11, y + 8], [x - 11, y - 3], [x - 6, y - 8], [x + 11, y - 8], [x + 11, y + 8]] : [[x - 11, y + 8], [x - 11, y - 8], [x + 6, y - 8], [x + 11, y - 3], [x + 11, y + 8]], [.42 + .5 * g, .42 + .5 * g, .46 + .46 * g], on);
    text(c, x, y, {al: 1, k: .56, col: g > .5 ? [.1, .1, .1] : WHITE, a: on});
  }
}

// ---- the list: the event table's lines, one row an event
const LX0 = 74, LX1 = 354, LY0 = 116, GH = 25, FY = LY0 + 3 * GH + 25, RH = 28;
function list(tab, age, shut) {   // rows open one after another, 5 frames each, along their height
  const chars = TABS[tab].k === "chars", rows = rowsOf(tab), LY = chars ? FY : LY0, open = i => shut ? Math.max(0, 1 - age / 5) : Math.max(0, Math.min(1, (age - 5 - i * 1.5) / 5));
  if (chars) fighters(age, shut);
  rows.forEach((k, i) => {
    const o = open(i); if (o <= 0) return;
    const e = EV[k], y0 = LY + i * RH, m = y0 + RH / 2 + (chars && i >= (OWN[WHO[S.fig][0]] || []).length ? 26 : 0), h = RH / 2 * o, sel = !shut && i === S.row && !icons();
    box(LX0, m - h, LX1, m + h, [.012, .012, .05], .78);
    if (sel) { const f = S.rowAt < 10 ? S.rowAt / 10 : 1, p = .88 + .12 * Math.cos((S.rowAt % 100) / 100 * 2 * Math.PI); poly([[LX0, m - h], [LX1, m - h], [LX1, m + h], [LX0, m + h]], GOLD.map(v => v * p + (1 - f) * .5), 1); }
    line([[LX0, m - h], [LX1, m - h]], 1.6, LINE); line([[LX0, m + h], [LX1, m + h]], 1.6, LINE); line([[LX0, m - h], [LX0, m + h]], 2.6, LINE); line([[LX1, m - h], [LX1, m + h]], 2.6, LINE);
    if (o < 1) return;
    text(e.n, LX0 + 12, m, {k: .62, w: e.p === "1" ? 260 : 212, col: sel ? WHITE : [.84, .84, .84]});
    if (e.p !== "1") text("1-4P", LX1 - 8, m, {k: .44, al: 2, col: sel ? WHITE : [.62, .72, .88]});
  });
  if (TABS[tab].k === "lab" && !shut && age > 12) {   // one event, with everything in it: what its own menu offers
    const y = LY + RH + 22, n = Math.min(1, (age - 12) / 5); text("In the Lab", LX0 + 4, y, {k: .54, col: LINE, a: n}); line([[LX0 + 84, y + 1], [LX1, y + 1]], 1, LINE, .5 * n);
    IN_LAB.forEach((s, i) => { const a = Math.max(0, Math.min(1, (age - 13 - i * 1.5) / 5)); poly([[LX0 + 8, y + 19 + i * 24], [LX0 + 14, y + 23 + i * 24], [LX0 + 8, y + 27 + i * 24]], LINE, a); text(s, LX0 + 24, y + 23 + i * 24, {k: .52, w: 276, a}); });
  }
}
// the Characters tab: the whole roster's stock icons in the select's order, those with nothing of their own grey and passed over.
// The stick moves over the others; under them that fighter's own events, then apart from them the ones against that fighter. A goes
// into the events, B back to the icons. The cursor is gold where it is, as in every list
function fighters(age, shut) {
  const n = 9, w = (LX1 - LX0) / n, o = shut ? Math.max(0, 1 - age / 5) : Math.max(0, Math.min(1, (age - 5) / 5)); if (o <= 0) return;
  const cell = i => { const c = i % n, r = Math.floor(i / n), m = LY0 + r * GH + GH / 2; return [LX0 + c * w, m - GH / 2 * o, LX0 + (c + 1) * w, m + GH / 2 * o]; };
  WHO.forEach(([c], i) => {
    const [x0, y0, x1, y1] = cell(i), sel = i === S.fig, on = has(c).length > 0, m = (x0 + x1) / 2, y = (y0 + y1) / 2, k = sel ? 11.5 : 10; box(x0, y0, x1, y1, !sel ? [.012, .012, .05] : S.into ? [.20, .27, .72] : GOLD.map(v => v * (1.25 + .15 * Math.cos(S.figAt % 100 / 50 * Math.PI)) + Math.max(0, 1 - S.figAt / 10) * .4), sel ? 1 : .78);
    line([[x0, y0], [x1, y0], [x1, y1], [x0, y1], [x0, y0]], 1.4, LINE.map(v => v * .55)); const im = KIT.character("s", c, 0, !on); if (im >= 0) pic(im, m - k, y - k * o, m + k, y + k * o, on ? WHITE : [.42, .42, .44], 1, {rgb: 1});
  });
  if (o < 1) return;
  const [x0, y0, x1, y1] = cell(S.fig); line([[x0, y0], [x1, y0], [x1, y1], [x0, y1], [x0, y0]], S.into ? 1.6 : 2.6, S.into ? LINE : WHITE);
  const y = LY0 + 3 * GH + 13;
  const name = WHO[S.fig][1], c = WHO[S.fig][0], own = (OWN[c] || []).length; const e = LX0 + 4 + text(name, LX0 + 4, y, {k: .6}); line([[e + 12, y + 1], [LX1, y + 1]], 1, LINE, .5);
  if (AGAINST[c]) { const v = FY + own * RH + 13, z = LX0 + 4 + text("Against " + name, LX0 + 4, v, {k: .54, col: LINE}); line([[z + 10, v + 1], [LX1, v + 1]], 1, LINE, .5); }
}

// ---- the window: the demonstration, what is being done, the controller, who plays
const LOOPS = /^(Wait\d?|Run|Fall|Guard|CatchWait|CliffWait|SpecialLwLoop|CaptureWaitHi|Fuwafuwa|SpecialAirS|FallSpecial)$/;
const ease = {l: t => t, o: t => 1 - (1 - t) * (1 - t), d: t => t * t};
function where(path, t) { let i = 0; while (i + 1 < path.length && path[i + 1][0] <= t) i++; const [t0, x0, y0] = path[i], n = path[i + 1]; if (!n || n[3] === "j" || !n[3] || t <= t0) return [x0, y0]; const k = (t - t0) / (n[0] - t0); return n[3] === "l" ? [x0 + (n[1] - x0) * k, y0 + (n[2] - y0) * k] : n[2] === y0 ? [x0 + (n[1] - x0) * ease[n[3]](k), y0] : [x0 + (n[1] - x0) * k, y0 + (n[2] - y0) * ease[n[3]](k)]; }
const last = (l, t) => { let q = l[0]; for (const e of l) if (e[0] <= t) q = e; return q; };
const ZOOM = .93;
const total = d => d.len + (d.rest === undefined ? 40 : d.rest);
function clock(d) { const t = S.demo * (d.rate || 1) % total(d); return Math.min(t, d.len - .01); }
function stage(key) {   // drawn into a picture 480 by 360 of the page's 640 by 480, with depth
  const e = look(key), d = e.demo, t = clock(d), s = 640 / (d.w * ZOOM), cx = d.cx || 0, cy = d.cy || 0, px = x => 320 + (x - cx) * s, py = y => 400 - (y - cy) * s;
  return HSD.target("demo", 480, 360, [.015, .02, .075], () => {
    const cam = {eye: [0, 0, 106], near: 40, far: 300, p: [25, 4 / 3, 0, 0]}; HSD.setFog(false); HSD.scene({cam, lights: KIT.fighterLights, fog: null}); gl.disable(gl.DEPTH_TEST);
    const q = (x0, y0, x1, y1, col, a, tex, o) => { const A = [KIT.x(x0), KIT.y(y0)], B = [KIT.x(x1), KIT.y(y1)]; HSD.quads(tex === undefined ? -1 : tex, [A[0], A[1], 0, 0, 0, B[0], A[1], 0, 1, 0, B[0], B[1], 0, 1, 1, A[0], A[1], 0, 0, 0, B[0], B[1], 0, 1, 1, A[0], B[1], 0, 0, 1], [...col, a === undefined ? 1 : a], o); };
    q(-9, -9, -8, -8, WHITE, 0, glow);   // lets go of this very picture, still bound from the last frame
    for (let x = Math.ceil((cx - d.w / 2) / 10) * 10; x < cx + d.w / 2; x += 10) q(px(x) - 1, 0, px(x) + 1, 480, [.2, .26, .6], .28);
    for (let y = -40; y < 70; y += 10) q(0, py(y) - 1, 640, py(y) + 1, [.2, .26, .6], .28);
    for (const [a, b, y, k] of d.stage) { const A = Math.max(-10, px(a)), B = Math.min(650, px(b)); if (k === "plat") q(A, py(y), B, py(y) + 9, [.22, .28, .62]); else q(A, py(y), B, 490, [.075, .09, .25]); if (k === "ledge") q(A, py(y), B, py(y) + 10, [.16, .2, .48]); q(A, py(y) - 1.5, B, py(y) + 2.5, LINE); }
    for (const [f, k, x, y, until, who] of d.fx || []) if (k === "pole") q(px(x) - 4, py(20), px(x) + 4, py(0), [.92, .72, .2]); else if (k === "lava") { const yy = x + (y - x) * t / d.len; q(0, py(yy), 640, 490, [.95, .28, .05], .9); q(0, py(yy) - 3, 640, py(yy) + 4, [1, .8, .3]); }
    gl.clearDepth(1); gl.clear(gl.DEPTH_BUFFER_BIT); gl.enable(gl.DEPTH_TEST); gl.depthFunc(gl.LEQUAL);
    const at = {};
    for (const n of ["b", "a"]) { const A = d[n]; if (!A) continue;
      const [t0, anim, o] = last(A.seq, t), end = KIT.fighters[A.who].anims[anim], [x, y] = where(A.path, t), face = Array.isArray(A.face) ? last(A.face, t)[1] : A.face || 1; at[n] = [x, y]; if (!end) { MOCKUP.missing = (MOCKUP.missing || new Set()).add(A.who + " " + anim); continue; }
      let f = ((o && o.f) || 0) + (t - t0) * ((o && o.r) || 1); f = LOOPS.test(anim) && !(o && o.hold) ? f % end.end : Math.min(f, end.end - 1);
      KIT.actor(A.who, anim, f, px(x), py(y), s, face * Math.PI / 2); }
    for (const [f, k, x, y, until] of d.fx || []) if (k === "egg" && t >= f && t < until) KIT.item("egg", px(x), py(y), s * 1.3, 0);
    for (const [f, k, x, y] of d.fx || []) if (k === "hit" && t >= f) KIT.effect("spark12", px(x), py(y), s * .5, Math.floor(t - f), {});
    gl.disable(gl.DEPTH_TEST);
    for (const [f, k, a, b, c, col, until] of d.fx || []) { if (t < f) continue; const u = t - f;
      if (k === "shield" && t < b) { const [x, y] = at[c], r = 8.5 * Math.min(1, u / 3) * (1 - .1 * t / d.len) * (a < 1 && u < 4 ? 1.1 : 1); q(px(x - r), py(y + 7 + r), px(x + r), py(y + 7 - r), c === "a" ? [1, .35, .35] : [.4, .55, 1], .62, disc); }
      if (k === "shine" && t < b) { const [x, y] = c ? at[c] : [a, 0], r = 9.5 + 1.2 * Math.sin(t * 1.3); q(px(x - r), py(y + 6.5 + r), px(x + r), py(y + 6.5 - r), [.45, .8, 1], .95, hexa, {add: 1}); q(px(x - r), py(y + 6.5 + r), px(x + r), py(y + 6.5 - r), [.2, .45, 1], .55, glow, {add: 1}); }
      if (k === "flash" && u < 8) { const r = 4 + u * 1.6; q(px(a - r), py(b + r), px(a + r), py(b - r), [1, 1, 1], 1 - u / 8, glow, {add: 1}); }
      if (k === "ring" && u < 10) { const [x, y] = at.a, r = 4 + u * 1.1; q(px(x - r), py(y + 2 + r * .6), px(x + r), py(y + 2 - r * .6), [1, .95, .6], .9 * (1 - u / 10), glow, {add: 1}); }
      if (k === "load" && u < 9) q(0, 0, 640, 480, [1, 1, 1], .55 * (1 - u / 9));
      if (k === "laser" && (until === undefined || t < until)) { const x = a + c * u, w = 5; q(px(x - w), py(b + .45), px(x + w), py(b - .45), col === "red" ? [1, .25, .2] : [.35, .6, 1], 1); q(px(x - w), py(b + .15), px(x + w), py(b - .15), [1, 1, 1], .9); }
    }
    const T = total(d), r = S.demo * (d.rate || 1) % T / (d.rate || 1), out = Math.max(0, 1 - r / 6, 1 - (T / (d.rate || 1) - r) / 6);   // it darkens over 6 frames where it starts again
    if (out > 0 && (d.rest !== 0) && !S.still) q(0, 0, 640, 480, [.015, .02, .075], Math.min(1, out));
  });
}
const LIT = {a: "A", b: "B", x: "X", y: "Y", start: "Start", l: "L", r: "R", z: "Z", du: "DU", dd: "DD", dl: "DL", dr: "DR"}, P1 = [1, .4, .4];   // Rumble's color for port 1
function pad(key) {   // Rumble's controller, with what is pressed lit and the sticks where they are held
  const d = look(key).demo, t = clock(d), lit = new Set(); let st = [0, 0], cs = [0, 0];
  for (const [a, b, w] of d.pad) if (t >= a && t < b) { if (w === "mash") { const n = Math.floor(t / 3); lit.add(["A", "X", "B", "Y", "Z", "L"][n % 6]); st = [n % 2 ? .9 : -.9, 0]; cs = [0, n % 2 ? .9 : -.9]; } else if (w === "cd") cs = [0, -1]; else if (Array.isArray(w)) st = w; else lit.add(LIT[w]); }
  if (st[0] || st[1]) lit.add("stick"); if (cs[0] || cs[1]) lit.add("c");
  return PARTS.controller(P1, {stick: st, c: cs, lit});
}
// The right side is made as Melee's two pages that show a picture and a controller are: Screen Display's television in its cream
// frame with the black strip under it (MenMainConDf_Top), and Rumble's cream box with the controller, its P1 to P4 and its ruled
// table (MenMainConVi_Top), here with the character select's HMN, CPU and N/A tags
const CREAM = [1, 1, 204 / 255], TV = {x0: 394, x1: 586, y0: 113, y1: 271}, BOX = {y0: 276, y1: 356, mid: 487, tab: 493};
const part = (t, x0, y0, x1, y1, u0, v0, u1, v1, col, a) => HSD.quads(t, [X(x0), Y(y0), Z, u0, v0, X(x1), Y(y0), Z, u1, v0, X(x1), Y(y1), Z, u1, v1, X(x0), Y(y0), Z, u0, v0, X(x1), Y(y1), Z, u1, v1, X(x0), Y(y1), Z, u0, v1], [...(col || WHITE), a === undefined ? 1 : a], {rgb: 1});
const frame = (x0, y0, x1, y1) => line([[x0, y0], [x1, y0], [x1, y1], [x0, y1], [x0, y0]], 1.5, CREAM);
const BEZEL = [.76, .83, .83]; let strip;
function television(key, e) {
  const o = Math.max(0, Math.min(1, (S.at - 10) / 5)); if (o <= 0) return;   // it opens to its width in frames 10 to 15, as there
  const D = stage(key); HSD.scene(KIT.camera); HSD.setFog(true);
  const df = KIT.scenes[M].models.MenMainConDf_Top[4].d, im = k => df[k].tex[0].im, mx = x => TV.x1 - (TV.x1 - x) * o, s = 9.6, x0 = TV.x0 + 4, x1 = TV.x1 - 4, y0 = TV.y0 + 4, y1 = y0 + 128;
  const a = x0 + .42 * s, b = x1 - .42 * s, c = y0 + .78 * s, d = y1 - .78 * s; box(mx(x0 + 3), y0 + 3, mx(x1 - 3), y1 - 3, [0, 0, 0], 1);
  pic(D, mx(a), c, mx(b), d, WHITE, 1, {rgb: 1, flip: 1, v0: 1 - (d - c) / ((b - a) * .75)}); if (S.win < 5) box(mx(a), c, mx(b), d, [0, 0, 0], 1 - S.win / 5);
  const w = 1.51 * s, h = 3.38 * s, m = (x0 + x1) / 2;   // its left side is the disc's; the right is the same, turned round (Melee's runs off the screen)
  for (const f of [q => mx(q), q => mx(x0 + x1 - q)]) for (const [ya, yb, va, vb] of [[y0, y0 + h, 1, .06], [y0 + h, y1 - h, .06, .06], [y1 - h, y1, .06, 1]]) { part(im(1), f(x0), ya, f(x0 + w), yb, 0, va, .89, vb, BEZEL); if (va !== vb) part(im(1), f(x0 + w), ya, f(m), yb, .89, va, .89, vb, BEZEL); }
  part(im(3), mx(x0 + 1.89 * s), y0 + .21 * s, mx(x0 + 7.89 * s), y0 + .85 * s, 0, 0, 1, 1, [.1, .13, .13], 1);   // SAMPLE, where Melee has it
  if (e.demo.rate && e.demo.rate < 1) { const q = PARTS.word("SLOWED"), t = 5.4; part(q.t, mx(x1 - 1.9 * s - q.w * t), y0 + 1.7, mx(x1 - 1.9 * s), y0 + 1.7 + t, 0, 0, 1, 1, [.1, .13, .13], 1); }
  if (strip === undefined) strip = (() => { const c = document.createElement("canvas"); c.width = 736; c.height = 72; const g = c.getContext("2d"); g.beginPath(); g.roundRect(3, 3, 730, 66, 30); g.fillStyle = "#000"; g.fill(); g.lineWidth = 5; g.strokeStyle = "#ccc"; g.stroke(); return HSD.addTex(736, 72, new Uint8Array(g.getImageData(0, 0, 736, 72).data.buffer)); })();
  part(strip, mx(x0), y1 + 3.5, mx(x1), y1 + 21.5, 0, 0, 1, 1); frame(mx(TV.x0), TV.y0, mx(TV.x1), TV.y1);
  if (o === 1) text(last(e.demo.say, clock(e.demo))[1], m, y1 + 12.5, {al: 1, k: .46, w: 166, col: [.8, .8, .8]});
}
function under(key, e) {   // the boxes come up out of the floor in 5 frames, as Rumble's do; what is in them is there from then on
  const o = Math.max(0, Math.min(1, (S.at - 5) / 5)); if (o <= 0) return;
  const y0 = BOX.y1 - (BOX.y1 - BOX.y0) * o, vi = KIT.scenes[M].models.MenMainConVi_Top, l = TV.x0, r = TV.x1, t = BOX.tab, y1 = BOX.y1;
  const C = S.at >= 10 ? pad(key) : -1; box(l, y0, BOX.mid, y1, [0, 0, 0], .55); box(t, y0, r, y1, [0, 0, 0], .55); frame(l, y0, BOX.mid, y1); frame(t, y0, r, y1); if (o < 1) return;
  const cw = 86, cx = (l + BOX.mid) / 2; part(C, cx - cw / 2, y0 + 7, cx + cw / 2, y0 + 7 + cw * 112 / 172, 0, 0, 1, 1);
  const n = e.p === "1" ? 1 : 4, ph = 10, W = i => (i ? 20 : 31), all = n === 1 ? 31 : 91; let x = cx - all / 2;   // Rumble's arrow and P1 to P4: who can play at once
  for (let i = 0; i < n; i++) { part(vi[22 - i].d[0].tex[0].im, x, y1 - ph / 2, x + W(i), y1 + ph / 2, i ? .36 : 0, 0, 1, 1); x += W(i); }
  const mid = y0 + 47, tag = (k, y) => part(KIT.scenes.css.models.menu[166].d[1].tex[0].tb[{cpu: "0,0", hmn: "1,0", na: "2,0"}[k]], t + 2, y, t + 2 + 34, y + 13.2, 0, 0, 1, 1), icons = (l, y) => l.forEach((c, i) => { const im = KIT.character("s", c, 0), X0 = t + 4 + i % 6 * 14.2, Y0 = y + Math.floor(i / 6) * 14.4; if (im >= 0) part(im, X0, Y0, X0 + 13.6, Y0 + 13.6, 0, 0, 1, 1); });
  line([[t, mid], [r, mid]], 1.5, CREAM); const any = y => text("Any fighter", (t + r) / 2, y, {al: 1, k: .46, w: 84, col: [.8, .8, .8]});
  tag("hmn", y0 + 2); if (e.who) icons(e.who, y0 + 17 + (e.who.length > 6 ? 0 : 6)); else any(y0 + 30);
  const cpu = Array.isArray(e.vs) ? e.vs : null, some = cpu || e.vs === 1 || key === "lab" || key === "lcancel"; tag(some ? "cpu" : "na", mid + 2); if (cpu) icons(cpu, mid + 16.5); else if (some) any(mid + 23);
}
function windowIn() { const key = S.shown, e = look(key); television(key, e); HSD.scene(KIT.camera); HSD.setFog(true); under(key, e); }

// ---- the bottom: what it is, the best score, Y and X
function bottom() {
  const e = ev(), a = Math.min(1, Math.max(0, (S.at - 12) / 6)); if (!a) return;
  (icons() ? ["Press A to choose one of", WHO[S.fig][1] + "'s events."] : e.d).forEach((s, i) => text(s, 147, 401 + i * 19, {k: .58, w: 348, col: [.8, .8, .8], a}));
  text(!icons() && best[id()] || "-", 402, 377.5, {al: 2, k: .56, col: [.06, .06, .06], a});
  for (const [b, s, y, c] of [["Y", "Displays", 397, [.55, .55, .6]], ["X", "Help", 417, [.55, .55, .6]]]) { dotAt(65, y, 8, c, a); text(b, 65, y, {al: 1, k: .44, a}); text(s, 77, y, {k: .42, w: 50, a}); }
  text("TM Community Edition v1.4 d4", 580, 66, {al: 2, k: .42, w: 122, col: [.55, 1, .45], a});
}
const dotAt = (x, y, r, col, a) => { const p = []; for (let i = 0; i < 20; i++) p.push([x + r * Math.cos(i * Math.PI / 10), y + r * Math.sin(i * Math.PI / 10)]); poly(p, col, a); };
function note() { if (S.noteAt > 170) return; const a = Math.min(1, S.noteAt / 5, (170 - S.noteAt) / 10); box(150, 214, 490, 262, [.02, .02, .08], .95 * a); line([[150, 214], [490, 214], [490, 262], [150, 262], [150, 214]], 2, LINE, a); S.note.split("\n").forEach((s, i, l) => text(s, 320, 238 + (i - (l.length - 1) / 2) * 18, {al: 1, k: .54, w: 320, a})); }

// ---- the buttons
const say = s => { S.note = s; S.noteAt = 0; };
function show() { S.showAt = 0; }
function toTab(d) { S.press[d < 0 ? "l" : "r"] = 0; S.rows[S.tab] = S.row; S.oldTab = S.tab; S.tab = (S.tab + d + TABS.length) % TABS.length; S.into = 0; S.row = TABS[S.tab].rows ? S.rows[S.tab] : 0; S.tabAt = 0; S.rowAt = 0; S.dir = d; show(); }
// the stick over the stock icons, by where they are: the nearest fighter with events that way, the same line first; past the edge, round
// to the far side
function toFighter(dx, dy) {
  const at = i => [i % 9, Math.floor(i / 9)], [cx, cy] = at(S.fig); let best = -1, least = 1e9;
  WHO.forEach(([c], i) => {
    if (i === S.fig || !has(c).length) return; const [x, y] = at(i), on = dx ? (x - cx) * dx : (y - cy) * dy, off = Math.abs(dx ? y - cy : x - cx);
    const far = on > 0 ? (dx ? on + (off ? 20 + 2 * off : 0) : 2 * on + off) : 1000 + on + (dx ? 50 : 10) * off; if (on === 0 && off) return; if (far < least) { least = far; best = i; }
  });
  if (best >= 0) { S.fig = best; S.figAt = 0; S.row = 0; show(); }
}
const MOVES = {left: [-1, 0], right: [1, 0], up: [0, -1], down: [0, 1]};
function press(b) {
  if (S.at < 20) return;
  if (S.noteAt < 160) { S.noteAt = 160; if (b === "b") return; }
  const n = rowsOf(S.tab).length, chars = TABS[S.tab].k === "chars";
  if (b === "l") toTab(-1); else if (b === "r") toTab(1); else if (icons() && MOVES[b]) toFighter(...MOVES[b]);
  else if (icons() && (b === "a" || b === "start")) { S.into = 1; S.row = 0; S.rowAt = 0; }
  else if (chars && S.into && b === "b") { S.into = 0; S.figAt = 0; S.row = 0; show(); }
  else if ((b === "up" || b === "down") && n > 1) { S.row = (S.row + (b === "up" ? n - 1 : 1)) % n; S.rowAt = 0; show(); }
  else if (b === "a" || b === "start") say(ev().n + (chars && look(sid()) !== ev() ? "\nThe character select opens with " + WHO[S.fig][1] + " chosen." : "\nThe character select opens, as it does now."));
  else if (b === "y") say("Displays\nThe on-screen displays page opens, as L does now.");
  else if (b === "x") say("Help\nThe tutorial videos' code opens, as R does now.");
  else if (b === "b") { S.at = 0; S.into = 0; S.tabAt = 99; S.win = 0; S.demo = 0; }
}
return {
  S, press, shot(k, t) { const d = look(k).demo; S.demo = t / (d.rate || 1); return stage(k); }, go(s) { const [k, c] = s.split(":"); if (c !== undefined) S.fig = WHO.findIndex(w => w[0] === +c); TABS.forEach((t, i) => { const r = c === undefined && !t.rows ? -1 : rowsOf(i).indexOf(k); if (r >= 0) { S.oldTab = S.tab = i; S.row = S.rows[i] = r; } }); S.figAt = 99; S.into = c === undefined ? 0 : 1; S.shown = sid(); S.at = 200; S.tabAt = 99; S.rowAt = 99; S.showAt = 99; S.win = 9; S.demo = 0; S.noteAt = 999; },
  tick() {
    S.T++; S.at++; S.tabAt++; S.rowAt++; S.figAt++; S.showAt++; S.noteAt++; S.press.l++; S.press.r++;
    if (S.shown !== sid()) { if (S.win > 5) S.win = 5; if (--S.win <= 0) { S.win = 0; if (S.showAt >= 8) { S.shown = sid(); S.demo = 0; } } }   // the window shuts, and opens on the next once the cursor rests
    else if (S.at >= 16) { S.win++; if (S.win > 5) S.demo++; }
  },
  draw() {
    if (!KIT.scenes[M].full) setup();
    gl.clearColor(0, 0, 25 / 255, 1); gl.clear(gl.COLOR_BUFFER_BIT);
    KIT.model(M, "MenMainBack_Top", {f: S.T % 800}); panel(); tabs();
    const age = S.at < 60 && S.tabAt > 60 ? S.at - 12 : S.tabAt;
    if (S.tabAt < 5 && S.oldTab !== S.tab) list(S.oldTab, S.tabAt, 1); else list(S.tab, age);
    windowIn(); bottom(); note();
  },
};
})();
