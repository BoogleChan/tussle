// SPDX-License-Identifier: GPL-2.0-or-later
// A mockup page's engine on top of hsd.js: opens pack.js, runs 60 ticks a second (frames are the game's), takes the
// keyboard and controllers, and draws text, rectangles, pictures and Tournament mode's plates, windows and hints at any
// size. Positions are the game's 640x480, y down. Guide: docs/melee-mockup-tool.md. Load after pack.js and hsd.js.
"use strict";
const KIT = (() => {
const K = {t: 0, pixels: [], fighters: {}, items: {}, effects: {}, scenes: {}, pictures: {}, paused: false, ready: null};
let canvas, page, held = {}, first = null, pics = {}, picBytes = null, parts = {};
const white = [1, 1, 1, 1];
K.colour = {white, gold: [1, 203/255, 75/255, 1], grey: [170/255, 170/255, 170/255, 1], dim: [.5, .5, .5, 1], green: [70/255, 220/255, 70/255, 1]};
const inflate = async s => new Uint8Array(await new Response(new Blob([Uint8Array.from(atob(s), c => c.charCodeAt(0))]).stream().pipeThrough(new DecompressionStream("deflate"))).arrayBuffer());
const open = b => { const n = new DataView(b.buffer).getUint32(0, true); return [JSON.parse(new TextDecoder().decode(b.subarray(4, 4 + n))), b.subarray(4 + n)]; };

// ---- start: {canvas, tick(), draw(), press(button, controller), scene: the pack's scene whose camera is used}
K.start = o => K.ready = (async () => {
  page = o; canvas = o.canvas;
  const [d, bytes] = open(await inflate(PACK));
  const g = window.gl = canvas.getContext("webgl", {alpha: false, antialias: true, preserveDrawingBuffer: true});
  if (!g) throw Error("WebGL is off in this browser, and the mockup draws with it.");
  HSD.init(g);
  for (const [w, h, k, at] of d.tex) {
    let p = bytes.slice(at, at + w * h * k);
    if (k === 1) { const q = new Uint8Array(w * h * 4); for (let i = 0; i < w * h; i++) q.fill(p[i], i * 4, i * 4 + 4); p = q; }
    HSD.addTex(w, h, p); K.pixels.push([w, h, p]);
  }
  K.scenes = d.scenes; K.pictures = d.w || {}; K.fighters = d.fighters || {}; K.items = d.items || {}; K.effects = d.effects || {};
  // a costume packed as what differs from another of the fighter's (recipe "of")
  for (const k in K.fighters) { const F = K.fighters[k], B = F.of && K.fighters[F.of]; if (!B) continue;
    if (Array.isArray(F.joints[0]) || !F.joints.length) { const own = new Map(F.joints);
      F.joints = B.joints.map((j, i) => { const q = own.get(i); return !q ? j : Object.assign({}, j, q, {d: q.whole || (q.d ? j.d.map((d, n) => Object.assign({}, d, q.d[n])) : j.d)}); }); }
    F.anims = B.anims; F.hands = B.hands; F.held = B.held; F.bones = F.bones || B.bones; }
  if (d.font) { FONT = d.font.tex; d_font = d.font.g; SIS.init({g: d.font.g, tex: HSD.tex[FONT]}); }
  // Tournament mode's parts, wherever the pack keeps those files (recipe scenes "tour1", "tour2", "tour4")
  parts = {one: d.scenes.tour1, two: d.scenes.tour2, four: d.scenes.tour4};
  K.camera = Object.values(d.scenes).find(s => s.cam && s === d.scenes[o.scene]) || Object.values(d.scenes).find(s => s.cam) || {cam: {eye: [0, 0, 106], at: [0, 0, 0], near: .1, far: 32768, p: [25, 1.2173, 0, 0]}, lights: [], fog: null};
  if (typeof PICS !== "undefined") await K.loadPictures();
  if (o.ready) o.ready();
  let last = performance.now(), acc = 0; const F = 1000 / 60;
  const loop = t => {
    acc = Math.min(acc + t - last, 100); last = t; let ran = false;
    while (acc >= F - .5) { acc -= F; if (!K.paused) { pads(); step(); ran = true; } }
    if (ran) K.redraw();
    requestAnimationFrame(loop);
  };
  if (!o.still) requestAnimationFrame(loop);
  K.redraw();
})();
const step = () => { K.t++; if (page.tick) page.tick(); };
K.redraw = () => { gl.viewport(0, 0, canvas.width, canvas.height); gl.clearColor(0, 0, 0, 1); gl.clear(gl.COLOR_BUFFER_BIT); HSD.scene(K.camera); HSD.setFog(true); page.draw(); };
// for checks and shot.py: K.play(30, "down", 10, "a", 60) ticks and presses, then draws once
K.play = (...steps) => { K.paused = true; for (const s of steps) if (typeof s === "number") for (let i = 0; i < s; i++) step(); else page.press(s, 1); K.redraw(); };

// ---- input: buttons a b x y start l r up down left right; page.press(button, controller 1-4)
const keys = {ArrowUp: "up", ArrowDown: "down", ArrowLeft: "left", ArrowRight: "right", Enter: "a", Escape: "b", Backspace: "b", x: "x", y: "y", s: "start", q: "l", w: "r"};
addEventListener("keydown", e => {
  if (e.ctrlKey || e.metaKey || e.altKey || (/^(BUTTON|INPUT|SELECT|TEXTAREA)$/.test(e.target.tagName))) return;
  const b = keys[e.key.length === 1 ? e.key.toLowerCase() : e.key];
  if (b && page && page.press) { e.preventDefault(); page.press(b, 1); }
});
function pads() {
  let nth = 1;
  for (const p of (navigator.getGamepads ? navigator.getGamepads() : [])) {
    if (!p) continue;
    if (first === null && p.buttons.some(b => b.pressed)) first = p.index;
    const who = p.index === first ? 1 : ++nth, on = i => p.buttons[i] && p.buttons[i].pressed, x = p.axes[0] || 0, y = p.axes[1] || 0;
    const now = {a: on(0), b: on(1), x: on(2), y: on(3), l: on(4) || on(6), r: on(5) || on(7), start: on(9), up: on(12) || y < -.5, down: on(13) || y > .5, left: on(14) || x < -.5, right: on(15) || x > .5};
    for (const b in now) {
      const k = p.index + b;
      held[k] = now[b] ? (held[k] || 0) + 1 : 0;
      const repeats = b === "up" || b === "down" || b === "left" || b === "right";
      if (held[k] === 1 || (repeats && held[k] > 18 && held[k] % 5 === 0)) page.press && page.press(b, who);
    }
  }
}

// ---- drawing
// a model: K.model("tour1", 3, {f: frame, t: [x, y, z], s: [..], jf: {joint: frame}, hide: Set of joints, hd: Set of "joint,draw", tint: [r, g, b, a]})
K.model = (scene, which, o) => HSD.draw(K.scenes[scene].models[which], o || {f: 0});
K.x = wx; K.y = wy;                           // 640x480 to the scene's units (its z=0 plane, the menus' camera)
K.unit = PX;                                  // one pixel in those units
// text, its capitals centred on y. o: w box, align 0 left | 1 middle | 2 right, fit (narrow it to the box), size [x, y], col
K.text = (s, x, y, o) => { o = o || {}; const sz = o.size || [.6, .64]; text(s, {x, y: y - 16 * sz[1] + .9 * sz[1], sc: sz, bw: o.w, al: o.align || 0, fit: o.fit === false ? 0 : o.w ? 1 : 0, col: o.col || white, z: o.z}); };
K.width = (s, size) => SIS.width(s, {sc: size || [.6, .64]});
K.rect = (x0, y0, x1, y1, col, o) => rects(-1, [[x0, y0, x1, y1]], col, o);
K.picture = (tex, x0, y0, x1, y1, o) => { o = o || {}; rects(typeof tex === "string" ? K.pictures[tex] : tex, [o.flip ? [x0, y0, x1, y1, 0, 1, 1, 0] : [x0, y0, x1, y1]], o.col || white, {rgb: 1, add: o.add, z: o.z}); };
// a small picture stretched as a frame: its corner c px, u of the picture, drawn four ways round
function frame9(tex, x0, y0, x1, y1, c, u, col, z) {
  const xs = [x0, x0 + c, x1 - c, x1], ys = [y0, y0 + c, y1 - c, y1], U = [0, u, u, 0], V = [1, 1 - u, 1 - u, 1], q = [];
  for (let i = 0; i < 3; i++) for (let j = 0; j < 3; j++) q.push([xs[i], ys[j], xs[i + 1], ys[j + 1], U[i], V[j], U[i + 1], V[j + 1]]);
  rects(tex, q, col, {rgb: 1, z: z || 0});
}
K.frame9 = frame9;
// ---- big letters with clean edges. The disc's digits and letters are 24 to 36 pixels high and blur when they are drawn large;
// these are drawn again from them at six times the size, by their outline (a distance from the edge), once each.
// K.sharp.digits = {"0": picture, ...} sets pictures to use in place of the font's (the damage display's digits).
const glyphs = new Map(), SS = 6, PAD = 5;
function edge(on, W, H) {   // distance of each pixel from the nearest one that is on (Felzenszwalb and Huttenlocher)
  const f = new Float32Array(W * H), big = 1e9, line = (n, get, set) => {
    const v = new Int32Array(n), z = new Float32Array(n + 1), q = new Float32Array(n); let k = 0; z[0] = -big; z[1] = big;
    for (let i = 0; i < n; i++) q[i] = get(i);
    for (let i = 1; i < n; i++) { let s; do s = ((q[i] + i * i) - (q[v[k]] + v[k] * v[k])) / (2 * i - 2 * v[k]); while (s <= z[k] && --k >= 0); k++; v[k] = i; z[k] = s; z[k + 1] = big; }
    for (let i = 0, k2 = 0; i < n; i++) { while (z[k2 + 1] < i) k2++; set(i, (i - v[k2]) ** 2 + q[v[k2]]); }
  };
  for (let i = 0; i < W * H; i++) f[i] = on(i) ? 0 : big;
  for (let x = 0; x < W; x++) line(H, y => f[y * W + x], (y, d) => f[y * W + x] = d);
  for (let y = 0; y < H; y++) line(W, x => f[y * W + x], (x, d) => f[y * W + x] = d);
  return f.map(Math.sqrt);
}
function sharp(ch) {
  if (glyphs.has(ch)) return glyphs.get(ch);
  let w, h, at, thick = 0;   // at(x, y): how much of a pixel the letter covers
  if (K.sharp.digits && K.sharp.digits[ch] !== undefined) { const [pw, ph, p] = K.pixels[K.sharp.digits[ch]]; w = pw; h = ph; at = (x, y) => p[(y * pw + x) * 4] * p[(y * pw + x) * 4 + 3] / 65025; }
  else { const [pw, , p] = K.pixels[FONT], g = d_font[ch][0], ox = g % 32 * 32, oy = (g >> 5) * 32; w = h = 32; thick = K.sharp.thick; at = (x, y) => p[((oy + y) * pw + ox + x) * 4] / 255; }
  const W = (w + 2 * PAD) * SS, H = (h + 2 * PAD) * SS, big = new Float32Array(W * H), c = (x, y) => x < 0 || y < 0 || x >= w || y >= h ? 0 : at(x, y);
  const cub = t => [((-t + 2) * t - 1) * t / 2, ((3 * t - 5) * t * t + 2) / 2, ((-3 * t + 4) * t + 1) * t / 2, (t - 1) * t * t / 2];
  for (let y = 0; y < H; y++) { const sy = (y + .5) / SS - PAD - .5, y0 = Math.floor(sy), wy = cub(sy - y0);
    for (let x = 0; x < W; x++) { const sx = (x + .5) / SS - PAD - .5, x0 = Math.floor(sx), wx_ = cub(sx - x0); let v = 0; for (let j = 0; j < 4; j++) for (let i = 0; i < 4; i++) v += wy[j] * wx_[i] * c(x0 + i - 1, y0 + j - 1); big[y * W + x] = v; } }
  // the pixels' own steps go in a small blur; the edge is where half is left of it
  const blur = K.sharp.soft * SS, R = Math.ceil(blur * 2.5), ker = [...Array(2 * R + 1).keys()].map(i => Math.exp(-((i - R) ** 2) / (2 * blur * blur))), sum = ker.reduce((p, q) => p + q, 0), tmp = new Float32Array(W * H);
  for (let y = 0; y < H; y++) for (let x = 0; x < W; x++) { let v = 0; for (let i = -R; i <= R; i++) if (x + i >= 0 && x + i < W) v += ker[i + R] * big[y * W + x + i]; tmp[y * W + x] = v / sum; }
  for (let x = 0; x < W; x++) for (let y = 0; y < H; y++) { let v = 0; for (let i = -R; i <= R; i++) if (y + i >= 0 && y + i < H) v += ker[i + R] * tmp[(y + i) * W + x]; big[y * W + x] = v / sum; }
  const out = edge(i => big[i] > .5, W, H), inn = edge(i => big[i] <= .5, W, H), white = new Uint8Array(W * H * 4), gold = new Uint8Array(W * H * 4), mask = new Uint8Array(W * H * 4), plain = new Uint8Array(W * H * 4), ring = new Uint8Array(W * H * 4);
  let x0 = W, x1 = 0, y0 = H, y1 = 0; const cl = v => v < 0 ? 0 : v > 1 ? 1 : v;
  const fill = i => cl(.5 + thick * SS - (out[i] - inn[i]));
  for (let i = 0; i < W * H; i++) if (fill(i) > .5) { const x = i % W, y = i / W | 0; if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y; }
  for (let i = 0; i < W * H; i++) {
    const f = fill(i), s = cl(.5 + (thick + K.sharp.line) * SS - (out[i] - inn[i])), u = cl(((i / W | 0) - y0) / (y1 - y0));
    const lo = u < .5 ? u * 2 : 1, hi = u < .5 ? 0 : u * 2 - 1;
    white.set([255 * f * (1 - .02 * lo - .22 * hi), 255 * f * (1 - .02 * lo - .19 * hi), 255 * f * (1 - .1 * hi), 255 * s], i * 4);
    gold.set([255 * f, 255 * f * (.98 - .12 * lo - .3 * hi), 255 * f * (.72 - .42 * lo - .24 * hi), 255 * s], i * 4);
    mask.set([255, 255, 255, 255 * f], i * 4); const e = inn[i] - out[i], p = cl(.5 + (thick && .15) * SS + e), b = cl(.5 + ((thick && .15) + 2) * SS + e);   // the letter as the game draws it, not thickened
    plain.set([255 * p, 255 * p, 255 * p, 255 * b], i * 4); ring.set([204, 204, 204, 255 * b * (1 - p)], i * 4);
  }
  const g = {W, H, x0, x1, y0, y1, white: HSD.addTex(W, H, white), gold: HSD.addTex(W, H, gold), mask: HSD.addTex(W, H, mask), plain: HSD.addTex(W, H, plain), ring: HSD.addTex(W, H, ring)};
  glyphs.set(ch, g); return g;
}
let d_font = {};
// text centred on x, y; size: a capital's height in px. {w: no wider than, sx, sy: stretch, alpha, gold 0-1, flash 0-1: white over it, gleam 0-1: where a band of light is,
// plain: the text font's own flat white, col: its colour, enter: frames since it came in, letter by letter, as Tournament mode's "Round One" (GmTou3p model 3): each
// letter 5 frames after the one before it, its outline from 1.856 times its size down onto it over 10 frames, added to what is behind}
K.sharp = (s, x, y, size, o) => {
  o = o || {}; const list = [...String(s)].map(ch => ch === " " ? null : sharp(ch)), cap = sharp(K.sharp.cap || "0"), gap = (K.sharp.gap || 3) * SS;
  const k0 = size / (cap.y1 - cap.y0), wide = q => list.reduce((t, g) => t + (g ? (g.x1 - g.x0) + gap : 10 * SS), -gap) * q;
  let k = k0; if (o.w && wide(k) > o.w) k *= o.w / wide(k);
  const kx = k * (o.sx || 1), ky = k * (o.sy || 1), al = o.alpha === undefined ? 1 : o.alpha; let at = x - wide(kx) / 2; const put = [];
  for (const g of list) { if (!g) { at += 10 * SS * kx; continue; } const X = at - g.x0 * kx, Y = y + (cap.y1 - cap.y0) / 2 * ky - cap.y1 * ky; put.push([g, X, Y, X + g.W * kx, Y + g.H * ky]); at += (g.x1 - g.x0) * kx + gap * kx; }
  const gd = o.gold || 0;
  if (o.plain) {
    put.forEach(([g, a, b, c, d], i) => { const t = o.enter === undefined ? 99 : o.enter - 5 * i; if (t < 0) return; rects(g.plain, [[a, b, c, d]], [...(o.col || [1, 1, 1]), al], {rgb: 1}); });
    put.forEach(([g, a, b, c, d], i) => { const t = o.enter === undefined ? 99 : o.enter - 5 * i; if (t < 0 || t >= 10) return; const z = 1.856 - .0856 * t, X = (a + c) / 2, Y = (b + d) / 2, w = (c - a) / 2 * z, h = (d - b) / 2 * z; rects(g.ring, [[X - w, Y - h, X + w, Y + h]], [1, 1, 1, al], {rgb: 1, add: 1}); });
    return;
  }
  for (const [g, a, b, c, d] of put) { if (gd < 1) rects(g.white, [[a, b, c, d]], [1, 1, 1, al], {rgb: 1}); if (gd > 0) rects(g.gold, [[a, b, c, d]], [1, 1, 1, al * gd], {rgb: 1}); }
  if (o.flash > 0) for (const [g, a, b, c, d] of put) rects(g.mask, [[a, b, c, d]], [1, 1, 1, al * o.flash], {add: 1});
  if (o.gleam > 0 && o.gleam < 1) {   // a slanted band: thin upright slices, each letter's row by row
    const x0 = x - wide(kx) / 2, W = wide(kx), band = size * .55, mid = x0 - band + (W + 2 * band + size * .5) * o.gleam, n = 10;
    for (const [g, a, b, c, d] of put) for (let q = 0; q < 8; q++) { const cut = []; for (let r = 0; r < n; r++) {
      const v0 = r / n, v1 = (r + 1) / n, m = mid - (r / n - .5) * size * .5, l = Math.max(a, m + (q / 8 - .5) * band), e = Math.min(c, m + ((q + 1) / 8 - .5) * band); if (e <= l) continue;
      cut.push([l, b + (d - b) * v0, e, b + (d - b) * v1, (l - a) / (c - a), v0, (e - a) / (c - a), v1]); }
      if (cut.length) rects(g.mask, cut, [1, 1, 1, al * .85 * Math.sin((q + .5) / 8 * Math.PI) ** 2], {add: 1});
    }
  }
};
Object.assign(K.sharp, {thick: 1.1, line: 2.6, gap: 3, soft: 1});
// a fighter (recipe "fighters") on a frame of an animation, drawn into a picture of w by h: {lights: a scene's, back: [r, g, b],
// height: how much of it is seen in its own units, x, y: the middle; turn: radians; clear: see-through round it; tint: [r, g, b, a] over its colors; from: see actor;
// at: [x, y, z] off the middle it turns round; with: [{name, anim, f, from, at}] others beside it}. Draw it with K.picture(..., {flip: 1}).
// lights: left out, the set the game lights fighters with where there is no stage, the results screen included (ground.c,
// Ground_803E06C8: ambient white, one white light); on a stage it is that stage's "map_plit". Never the menu's own lights.
K.fighterLights = [{fl: 4, c: [255, 255, 255, 255], pos: null}, {fl: 13, c: [255, 255, 255, 255], pos: [.57, .57, .57]}];
const posed = new Map();
// the fighter itself, in the scene being drawn; root: where it stands (a matrix), else at the middle
// from: {anim, f, u}: still on the way from that frame of another animation, u from 0 to 1 (the joints' own turns and places, as
// the game blends one action into the next)
const turnTo = (a, b, u) => { let d = (b - a) % (2 * Math.PI); if (d > Math.PI) d -= 2 * Math.PI; else if (d < -Math.PI) d += 2 * Math.PI; return a + d * u; };
function between(look, F, A, B, f, from) {
  F.joints.forEach((j, i) => { const on = {}, now = [j.r, j.t, j.s];
    for (const [q, g, n] of [[B, from.f, 0], [A, f, 1]]) for (const t of q.tr[i] || []) { const k = t.t <= 3 ? t.t - 1 : t.t >= 5 && t.t <= 10 ? t.t - 2 : -1; if (k >= 0 && t.k.length) (on[k] = on[k] || [])[n] = HSD.ev(t.k, g); }
    for (const k in on) { const kind = k / 3 | 0, c = k % 3, base = now[kind][c], [a = base, b = base] = on[k], to = [look.jr, look.jt, look.js][kind];
      (to[i] = to[i] || [null, null, null])[c] = kind ? a + (b - a) * from.u : turnTo(a, b, from.u); } });
}
function actor(name, anim, f, root, from, tint) {
  const F = K.fighters[name], id = name + anim, A = F.anims[anim];
  if (!posed.has(id)) posed.set(id, F.joints.map((j, i) => Object.assign({}, j, {an: A.tr[i] && A.tr[i].length ? {end: A.end, tr: A.tr[i]} : null})));
  // what the animation's script has done by now: parts on other variants (a sword drawn or put away), the hands' poses
  const last = (list, k) => (list || []).filter(q => q[0] <= f && (k === undefined || q[1] === k)).pop(), hd = new Set(), jr = {}, jt = {}, js = {};
  const show = F.parts.map((v, k) => { const q = last(A.part, k); return q ? q[2] : v; });
  F.joints.forEach((j, i) => j.d.forEach((d, k) => { if (d.v && show[d.v[0]] !== d.v[1]) hd.add(i + "," + k); }));
  for (const slot in F.hands || {}) { const q = last(A.hand, +slot), P = q && F.hands[slot][q[2]]; for (const i in P || {}) for (const [t, v] of P[i]) { const [to, n] = t <= 3 ? [jr, t - 1] : t >= 5 && t <= 7 ? [jt, t - 5] : t >= 8 && t <= 10 ? [js, t - 8] : [null]; if (to) (to[i] = to[i] || [null, null, null])[n] = v; } }
  const look = {f, hd, jr, jt, js}; if (from && from.u < 1) between(look, F, A, F.anims[from.anim], f, from); if (tint) look.tint = tint; if (root) look.root = root; const drawn = HSD.draw(posed.get(id), look);
  const H = F.held, seen = last(A.item);
  if (!root && H && H.in.includes(anim) && (!seen || seen[1])) H.models.forEach(m => HSD.draw(m, {f, root: H.hand === undefined ? sized(H.size) : pinned(m, H, HSD.pose(posed.get(id), look).X[H.hand])}));
  return {model: posed.get(id), hd, X: drawn.X, V: drawn.V};
}
K.fighter = (key, name, anim, f, w, h, o) => {
  const fov = 20, z = o.height / 2 / Math.tan(fov * Math.PI / 360);
  return HSD.target(key, w, h, o.clear ? [0, 0, 0, 0] : o.back || [0, 0, 0], () => {
    HSD.scene({cam: {eye: [o.x || 0, o.y, z], near: 1, far: 5000, p: [fov, w / h, 0, 0]}, lights: o.lights || K.fighterLights, fog: null});
    const root = at => at || o.turn ? HSD.mul(HSD.srt([1, 1, 1], [0, o.turn || 0, 0], [0, 0, 0]), HSD.srt([1, 1, 1], [0, 0, 0], at || [0, 0, 0])) : null;
    actor(name, anim, f, root(o.at), o.from, o.tint);
    for (const q of o.with || []) actor(q.name, q.anim || anim, q.f === undefined ? f : q.f, root(q.at), q.from);
    if (o.clear) {   // see-through where the fighter isn't: the drawing leaves alpha at 0, so set it where something is nearer than the back
      gl.colorMask(false, false, false, true); gl.disable(gl.BLEND); gl.depthFunc(gl.GREATER); HSD.scene({cam: {eye: [0, 0, 100], near: 1, far: 200, p: [90, 1, 0, 0]}, lights: [], fog: null});
      HSD.quads(-1, [[-300, 300], [-300, -300], [300, -300], [-300, 300], [300, -300], [300, 300]].flatMap(([x, y]) => [x, y, -99.9, 0, 0]), [1, 1, 1, 1]);
      gl.enable(gl.BLEND); gl.depthFunc(gl.LEQUAL); gl.colorMask(true, true, true, true); }
  });
};
// how much room a fighter takes on a frame, in its own units: [x0, y0, z0, x1, y1, z1, the farthest from the line it turns round]
K.bounds = (name, anim, f) => {
  const out = [1e9, 1e9, 1e9, -1e9, -1e9, -1e9, 0]; let q;
  HSD.target("bounds", 16, 16, [0, 0, 0], () => { HSD.scene({cam: {eye: [0, 0, 100], near: 1, far: 1000, p: [20, 1, 0, 0]}, lights: K.fighterLights, fog: null}); q = actor(name, anim, f);
    q.model.forEach((j, i) => { if (q.V[i]) j.d.forEach((d, n) => { if (!q.hd.has(i + "," + n)) for (const g of d.mesh) { const own = g.env || g.shape, P = own ? g.mp : g.pos, M = q.X[i];
      for (const v of g.tri) { const p = [0, 1, 2].map(r => own ? P[3 * v + r] : M[r] * P[3 * v] + M[4 + r] * P[3 * v + 1] + M[8 + r] * P[3 * v + 2] + M[12 + r]); for (let k = 0; k < 3; k++) { out[k] = Math.min(out[k], p[k]); out[3 + k] = Math.max(out[3 + k], p[k]); } out[6] = Math.max(out[6], Math.hypot(p[0], p[2])); } } }); }); });
  return out;
};
// fighters and stage items standing on the page itself, with depth, over what is drawn so far: K.stage(() => { K.actor(...); K.item(...); }).
// K.actor(name, animation, frame, x, y, size, turn): its feet at x, y (640x480), one of its units `size` px, turn in radians (pi/2 faces right).
// K.item(name, x, y, size, turn, tint): a recipe's "items". What follows is drawn flat again, with the page's camera
K.stage = draw => {
  HSD.scene({cam: Object.assign({}, K.camera.cam, {near: 60, far: 200}), lights: K.fighterLights, fog: null});
  gl.clearDepth(1); gl.clear(gl.DEPTH_BUFFER_BIT); gl.enable(gl.DEPTH_TEST); gl.depthFunc(gl.LEQUAL);
  draw(); gl.disable(gl.DEPTH_TEST); HSD.scene(K.camera);
};
const stood = (x, y, k, turn) => HSD.srt([k, k, k], [0, turn || 0, 0], [wx(x), wy(y), 0]);
K.actor = (name, anim, f, x, y, size, turn) => actor(name, anim, f, stood(x, y, size * PX * K.fighters[name].scale, turn));
K.item = (name, x, y, size, turn, tint) => HSD.draw(K.items[name].model, {f: 0, root: stood(x, y, size * PX * K.items[name].scale, turn), tint});
// K.effect(name, x, y, size, frame, {seed, scale}): a recipe's "effects", inside K.stage: a frame of one of its takes; scale: its models'
// own. False once it is over. The particles as the game draws them (psDispSub): square to the camera, no depth written
K.effect = (name, x, y, size, f, o) => {
  o = o || {}; const E = K.effects[name], n = (o.seed || 0) % E.seeds.length, S = E.seeds[n], k = size * PX;
  if (f >= S.length) return false;
  gl.depthMask(false);
  for (const m of E.uses[n]) if (f + 1 < E.models[m].life) HSD.draw(E.models[m].model, {f: f + 1, root: stood(x, y, k * (o.scale || 1), 0)});
  for (const p of S[f]) {
    const [kind, tex, px, py, pz, qx, qy, qz, s, turn] = p, trail = kind & 0x100000, flip = (kind >> 16) & 12, ms = kind & 32, mt = kind & 64;
    const a = trail || kind & 0x200000 ? Math.atan2(px - qx, py - qy) + (kind & 0x200000 ? turn : 0) : turn, c = Math.cos(a) * s * k, d = Math.sin(a) * s * k;   // clockwise
    const v = [[-1, -1], [-1, 1], [1, 1], [1, -1]].map(([u, w], i) => { const was = trail && (i === 0 || i === 3); return [wx(x) + (was ? qx : px) * k + u * c + w * d, wy(y) + (was ? qy : py) * k - u * d + w * c, (was ? qz : pz) * k, STS[flip + i][0] * (ms ? 2 : 1), STS[flip + i][1] * (mt ? 2 : 1) + (mt ? 1 : 0)]; });
    const opt = {env: kind & 128 ? p.slice(14, 18).map(q => q / 255) : [0, 0, 0, 0], add: (kind >> 22 & 3) === 1, ws: ms ? 2 : 0, wt: mt ? 2 : 0};
    if (trail) opt.tail = [p[18], 1, 1, p[18], 1, p[18]].flatMap(q => [1, 1, 1, q]);
    HSD.quads(tex, [v[0], v[1], v[2], v[0], v[2], v[3]].flat(), p.slice(10, 14).map(q => q / 255), opt);
  }
  gl.depthMask(true); return true;
};
const STS = [[0, 1], [0, 0], [1, 0], [1, 1], [1, 1], [1, 0], [0, 0], [0, 1], [0, 0], [0, 1], [1, 1], [1, 0], [1, 0], [1, 1], [0, 1], [0, 0]];   // by the picture's flips
// a held item: its hold joint in the hand's place and turned as the hand is, at the item's own size (it_802742F4)
const sized = z => new Float32Array([z, 0, 0, 0, 0, z, 0, 0, 0, 0, z, 0, 0, 0, 0, 1]);
function pinned(m, H, hand) {
  const own = HSD.pose(m, {f: 0, root: sized(H.size)}).X[H.hold], pin = Float32Array.from(hand), len = (q, k) => Math.hypot(q[4 * k], q[4 * k + 1], q[4 * k + 2]);
  for (let k = 0; k < 3; k++) { const s = len(own, k) / (len(hand, k) || 1); for (let r = 0; r < 3; r++) pin[4 * k + r] *= s; }
  const [a, b, c, , d, e, g, , h, i, j, , x, y, z] = own, A = e * j - g * i, B = g * h - d * j, C = d * i - e * h, D = 1 / (a * A + b * B + c * C);
  const v = [A * D, (c * i - b * j) * D, (b * g - c * e) * D, 0, B * D, (a * j - c * h) * D, (c * d - a * g) * D, 0, C * D, (b * h - a * i) * D, (a * e - b * d) * D, 0, 0, 0, 0, 1];
  v[12] = -(x * v[0] + y * v[4] + z * v[8]); v[13] = -(x * v[1] + y * v[5] + z * v[9]); v[14] = -(x * v[2] + y * v[6] + z * v[10]);
  return HSD.mul(HSD.mul(pin, v), sized(H.size));
}
// a fighter frozen on a frame as a Fighting Wire Frame, a model of one joint for HSD.draw, its feet at 0 and in the match's units:
// the fighter's own shape as the wire frames' see-through skin, its lines running round each limb and along it, `cell` units apart;
// their Smash emblem on the front of its head; and inside, their own skeleton, joints and heart, each bone moved into this fighter's.
// Needs the wire frame itself (recipe "Boy": {"code": "Bo", "bones": true}) and "bones" on the fighter. turn in radians (pi/2 faces right)
K.wireframe = (name, anim, f, turn, cell, board) => {
  const F = K.fighters[name], B = K.fighters.Boy, turned = z => HSD.srt([z, z, z], [0, turn, 0], [0, 0, 0]); let q;
  HSD.target("frozen", 16, 16, [0, 0, 0], () => { HSD.scene({cam: {eye: [0, 0, 100], near: 1, far: 1000, p: [20, 1, 0, 0]}, lights: K.fighterLights, fog: null}); q = actor(name, anim, f, turned(F.scale)); });
  const at = M => [M[12], M[13], M[14]], sub = (a, b) => a.map((v, i) => v - b[i]), dot = (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2], cross = (a, b) => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]], len = a => Math.hypot(...a), unit = a => { const n = len(a) || 1; return a.map(v => v / n); };
  const turnOf = (M, v) => [0, 1, 2].map(r => M[r] * v[0] + M[4 + r] * v[1] + M[8 + r] * v[2]), rest = m => HSD.pose(m, {f: 0}).X, X = q.X, joints = q.model, XF = rest(F.joints), XB = rest(B.joints);
  const up = (m, i, has) => { while (i >= 0 && !has(i)) i = m[i].p; return i; };
  // ---- the skeleton: each of the wire frame's bones goes to the same part here, as long as this fighter's is
  // (the parts' numbers are the table's own: from 33 on they are one more than the decomp's Fighter_Part says: 34 the neck, 35 the head, 40 the right hand)
  const NEXT = {4: 34, 5: 34, 16: 34, 7: 8, 8: 10, 12: 13, 13: 15, 19: 20, 20: 21, 38: 39, 39: 40}, partOf = new Map(); B.bones.forEach((j, p) => { if (j >= 0 && F.bones[p] >= 0 && !partOf.has(j)) partOf.set(j, p); });
  const long = (bones, M, p, e) => bones[p] >= 0 && bones[e] >= 0 ? len(sub(at(M[bones[p]]), at(M[bones[e]]))) : 0, body = long(F.bones, XF, 4, 34) / long(B.bones, XB, 4, 34) || .5, Y = [];
  const placed = j => { if (Y[j]) return Y[j]; const own = up(B.joints, j, i => partOf.has(i)); if (own < 0) return Y[j] = turned(F.scale);
    if (own !== j) return Y[j] = HSD.mul(HSD.mul(placed(own), HSD.inv(XB[own])), XB[j]);
    const p = partOf.get(j), e = NEXT[p], to = F.bones[p], z = e && long(B.bones, XB, p, e) ? long(F.bones, XF, p, e) / long(B.bones, XB, p, e) : body;
    // both at rest face the same way: what turns this fighter's joint from its rest turns the bone
    const S = HSD.srt([z, z, z], [0, 0, 0], [0, 0, 0]), M = HSD.mul(HSD.mul(X[to], HSD.inv(XF[to])), HSD.srt([1, 1, 1], [0, 0, 0], at(XF[to]))), aim = (() => { if (!e || !z) return S;
      const a = unit(sub(at(XB[B.bones[e]]), at(XB[j]))), b = unit(sub(at(XF[F.bones[e]]), at(XF[to]))), v = cross(a, b), c = dot(a, b); if (c > .9999 || c < -.999) return S; const k = 1 / (1 + c);
      return HSD.mul(new Float32Array([v[0] * v[0] * k + c, v[0] * v[1] * k + v[2], v[0] * v[2] * k - v[1], 0, v[0] * v[1] * k - v[2], v[1] * v[1] * k + c, v[1] * v[2] * k + v[0], 0, v[0] * v[2] * k + v[1], v[1] * v[2] * k - v[0], v[2] * v[2] * k + c, 0, 0, 0, 0, 1]), S); })();
    return Y[j] = HSD.mul(HSD.mul(M, aim), HSD.mul(HSD.srt([1, 1, 1], [0, 0, 0], at(XB[j]).map(v => -v)), XB[j])); };
  const out = [], m34 = a => new Float32Array([a[0], a[4], a[8], 0, a[1], a[5], a[9], 0, a[2], a[6], a[10], 0, a[3], a[7], a[11], 1]);
  B.joints.forEach((j, i) => j.d.forEach(d => { if (d.tex.length) return; for (const g of d.mesh) {
    const Ms = g.env.l.map(l => { const o = new Float32Array(16); for (const [jx, w] of l) { let A = placed(jx); if (w < 1 && B.joints[jx].ib) A = HSD.mul(A, m34(B.joints[jx].ib)); for (let k = 0; k < 16; k++) o[k] += A[k] * w; } return o; }), pos = [];
    for (let v = 0; v < g.pos.length / 3; v++) { const M = Ms[g.env.i[v]], p = turnOf(M, g.pos.slice(3 * v, 3 * v + 3)); pos.push(p[0] + M[12], p[1] + M[13], p[2] + M[14]); }
    out.push(Object.assign({}, d, {an: null, mesh: [{fl: g.fl & 0xC000, tri: g.tri, pos, col: g.col}]})); } }));
  // ---- the skin: every triangle belongs to the joint that moves it most; the trunk is one, a hand is one, and what hangs (a tail, a cape) is one each
  const parts = new Map(), head = F.bones[35], trunk = F.bones[4], known = new Map(); F.bones.forEach((j, k) => { if (j >= 0 && k > 3 && k < 52) known.set(j, j === head ? head : [4, 5, 16, 17, 18, 34, 36, 37].includes(k) ? trunk : k > 20 && k < 34 ? F.bones[21] : k > 39 ? F.bones[40] : [9, 14].includes(k) ? F.bones[k + 1] : [6, 11].includes(k) ? F.bones[k + 1] : j); });
  const home = new Map(), homeOf = J => { if (!home.has(J)) { let e = J, was = -1; while (e >= 0 && !known.has(e)) { was = e; e = joints[e].p; } home.set(J, e < 0 ? J : was < 0 ? known.get(e) : known.get(e) === head || known.get(e) === F.bones[21] || known.get(e) === F.bones[40] ? known.get(e) : was); } return home.get(J); }; let tall = 0;
  joints.forEach((j, i) => { if (q.V[i]) j.d.forEach((d, n) => { if (!q.hd.has(i + "," + n)) for (const g of d.mesh) {
    const M = X[i], own = g.env || g.shape, P = own ? g.mp : g.pos, spot = v => own ? [P[3 * v], P[3 * v + 1], P[3 * v + 2]] : [0, 1, 2].map(r => M[r] * P[3 * v] + M[4 + r] * P[3 * v + 1] + M[8 + r] * P[3 * v + 2] + M[12 + r]);
    for (let t = 0; t + 2 < g.tri.length; t += 3) {
      const w = new Map(); for (let c = 0; c < 3; c++) for (const [jx, k] of g.env ? g.env.l[g.env.i[g.tri[t + c]]] : [[i, 1]]) w.set(jx, (w.get(jx) || 0) + k);
      const own1 = [...w].sort((a, b) => b[1] - a[1])[0][0], J = homeOf(own1);
      const V = [0, 1, 2].map(c => spot(g.tri[t + c])); if (!parts.has(J)) parts.set(J, []); parts.get(J).push([V, g.fl & 0xC000, own1 === J]); } } }); });
  const skin = {}, shell = {}, face = {}, put = (to, fl, V, uv) => { const g = to[fl] = to[fl] || {fl: +fl, tri: [], pos: [], uv0: []}; for (let c = 0; c < 3; c++) { g.tri.push(g.pos.length / 3); g.pos.push(...V[c]); g.uv0.push(...uv[c]); } };
  const headTurn = head >= 0 ? HSD.mul(X[head], HSD.inv(XF[head])) : turned(1), fore = unit(turnOf(headTurn, [0, 0, 1])), high = unit(turnOf(headTurn, [0, 1, 0])), side = cross(high, fore);
  // small things (a collar, a strap's end) go with what they hang on
  const size = list => { const lo = [1e9, 1e9, 1e9], hi = [-1e9, -1e9, -1e9]; for (const [V] of list) for (const v of V) for (let k = 0; k < 3; k++) { lo[k] = Math.min(lo[k], v[k]); hi[k] = Math.max(hi[k], v[k]); } return len(sub(hi, lo)); };
  for (const l of parts.values()) tall = Math.max(tall, size(l));
  for (const [J, l] of [...parts]) if (![...known.values()].includes(J) && size(l) < tall * .45) { const e = up(joints, J, i => known.has(i)), to = e < 0 ? trunk : known.get(e); if (to !== J) { if (!parts.has(to)) parts.set(to, []); parts.get(to).push(...l); parts.delete(J); } }
  for (const [J, list] of parts) {
    const core = list.filter(e => e[2]), all = (J === head && core.length > 20 ? core : list).flatMap(e => e[0]), mid = [0, 1, 2].map(r => all.reduce((s, v) => s + v[r], 0) / all.length); let axis;
    const p = F.bones.indexOf(J), e = NEXT[p]; if (J === head) axis = high; else if (J === trunk && F.bones[34] >= 0) axis = unit(sub(at(X[F.bones[34]]), at(X[J]))); else if (e && F.bones[e] >= 0) axis = unit(sub(at(X[F.bones[e]]), at(X[J])));
    else { const C = [0, 0, 0, 0, 0, 0, 0, 0, 0]; for (const v of all) { const d = sub(v, mid); for (let a = 0; a < 9; a++) C[a] += d[a / 3 | 0] * d[a % 3]; } axis = [.3, .9, .2]; for (let n = 0; n < 30; n++) axis = unit([0, 1, 2].map(r => C[3 * r] * axis[0] + C[3 * r + 1] * axis[1] + C[3 * r + 2] * axis[2])); }   // the way it is longest
    const a0 = unit(cross(axis, Math.abs(dot(axis, fore)) > .9 ? high : fore)), b0 = cross(axis, a0), polar = v => { const d = sub(v, mid), x = dot(d, a0), y = dot(d, b0); return [Math.atan2(y, x), Math.hypot(x, y), dot(d, axis)]; };
    const R = all.reduce((s, v) => s + polar(v)[1], 0) / all.length, around = Math.max(4, Math.round(2 * Math.PI * R / cell));
    let lo = [1e9, 1e9], hi = [-1e9, -1e9]; if (J === head) for (const v of all) { const d = sub(v, mid), s = [dot(d, side), dot(d, high)]; for (const k of [0, 1]) { lo[k] = Math.min(lo[k], s[k]); hi[k] = Math.max(hi[k], s[k]); } }
    const hangs = ![...known.values()].includes(J);
    for (const [V, fl] of list) {
      if (J === head) { const n = unit(cross(sub(V[1], V[0]), sub(V[2], V[0]))), to = Math.abs(dot(n, fore)), front = V.every(v => dot(sub(v, mid), fore) > 0);
        if (front && to > .35) { const W = Math.min(hi[0] - lo[0], hi[1] - lo[1]) * 1.05; put(face, fl, V, V.map(v => { const d = sub(v, mid); return [.492 + dot(d, side) / W * .66, .49 - dot(d, high) / W * .82]; })); continue; } }
      const n = cross(sub(V[1], V[0]), sub(V[2], V[0])), to = J === trunk || J === head || hangs ? shell : skin;
      const P = V.map(polar), base = P[0][0]; let uv = P.map(([a, r, h]) => { while (a - base > Math.PI) a -= 2 * Math.PI; while (a - base < -Math.PI) a += 2 * Math.PI; return [a / (2 * Math.PI) * around, h / cell]; });
      const much = Math.abs((uv[1][0] - uv[0][0]) * (uv[2][1] - uv[0][1]) - (uv[2][0] - uv[0][0]) * (uv[1][1] - uv[0][1])) / ((len(n) || 1e-9) / cell / cell);   // round it only where that leaves squares; else straight on
      if (hangs || much < .4 || much > 3) { const g = [a0, b0, axis].map(v => Math.abs(dot(n, v))), k = g.indexOf(Math.max(...g)), [p, w] = k === 0 ? [b0, axis] : k === 1 ? [a0, axis] : [a0, b0]; uv = V.map(v => { const d = sub(v, mid); return [dot(d, p) / cell, dot(d, w) / cell]; }); }
      put(to, fl, V, uv.map(q => [q[0] / 10, q[1] / 10]));
    }
  }
  const look = B.joints.flatMap(j => j.d).find(d => d.tex.length), dress = (meshes, im, how) => Object.values(meshes).forEach(g => out.push(Object.assign({}, look, how, { an: null, mesh: [g], tex: [Object.assign({}, look.tex[0], {im, ws: 1, wt: 1, scl: [1, 1, 1], tra: [0, 0, 0]})]})));
  // the limbs show through each other as the wire frames' do; of the trunk and head only the outside, or what is under a fighter's clothes would show too
  dress(skin, look.tex[0].im, {nz: 1}); for (const m of [shell, face]) dress(m, board, {zo: 1}); dress(shell, look.tex[0].im, {nz: 1}); dress(face, board, {nz: 1});
  return [{p: -1, fl: 0, r: [0, 0, 0], s: [1, 1, 1], t: [0, 0, 0], d: out}];
};
// portraits and stock icons (recipe "characters": true): kind "p" 136x188, "s" 24x24, "m" the Smash logo; grey: without its color; -1 while loading
K.loadPictures = async () => { const [toc, b] = open(await inflate(PICS)); pics = {}; for (const q of toc) pics[q[0] + q[1] + "_" + q[2]] = {q}; picBytes = b; };
K.character = (kind, c, costume, grey) => {
  const e = pics[kind + c + "_" + (costume || 0)];
  if (!e || !picBytes) return -1;
  const as = grey ? "grey" : "tex";
  if (e[as] === undefined) {
    const [, , , w, h, n, at] = e.q, out = new Uint8Array(w * h * 4);
    for (let i = 0; i < w * h; i++) out.set(picBytes.subarray(at + picBytes[at + n * 4 + i] * 4, at + picBytes[at + n * 4 + i] * 4 + 4), i * 4);
    if (grey) for (let i = 0; i < out.length; i += 4) out[i] = out[i + 1] = out[i + 2] = .3 * out[i] + .59 * out[i + 1] + .11 * out[i + 2];
    e[as] = HSD.addTex(w, h, out);
  }
  return e[as];
};

// ---- Tournament mode's parts (need the recipe's scenes tour1, tour2 and tour4, as the starter's recipe has them)
K.background = () => HSD.draw(parts.one.models[5], {f: K.t % 801});
// the screen's frame with its title box: loops as the first page does
K.screen = title => {
  HSD.draw(parts.one.models[4], {f: K.t < 10 ? K.t : 10 + (K.t - 10) % 30, hide: new Set([14, 15, 16, 17])});
  if (title && K.t > 20) K.text(title, 124.5, 59, {w: 391, align: 1, size: [.8, .789]});
};
// an option's plate w px wide; focus lights it and turns its ring. value [from, to]: a beige box inside, px from its left; tint [r, g, b, a]
const plates = new Map();
K.plate = (x, y, w, focus, o) => {
  o = o || {}; const s = o.scale || 1, box = o.value, half = w * PX / s / 2, key = w + "|" + s + "|" + box;
  let m = plates.get(key);
  if (!m) {
    m = parts.one.models[0].map((j, i) => i !== 1 ? j : Object.assign({}, j, {d: j.d.map((d, di) => Object.assign({}, d, {mesh: d.mesh.map(g => {
      const p = g.pos.slice();
      for (let q = 0; q < p.length; q += 3) {
        const v = p[q];
        if (di === 0) p[q] = v < 0 ? v + 21 - half : v - 21 + half;
        else if (box) { const a = -half + box[0] * PX / s, b = -half + box[1] * PX / s, k = Math.min(1, (b - a) / 4); p[q] = v < 3 ? a + (v - 1.55) * k : v > 13 ? b + (v - 15.35) * k : (a + b) / 2; }
      }
      const c = Object.assign({}, g, {pos: p}); delete c.id; return c;
    })}))}));
    plates.set(key, m);
  }
  const f = 10 + K.t % 10;
  HSD.draw(m, {f: focus ? f : 0, t: [wx(x + w / 2), wy(y), .1], s: [s, s, 1], hd: new Set(box ? [] : ["1,1"]), tint: o.tint});
  if (focus) HSD.draw(parts.one.models[1], {f: K.t % 101, t: [wx(x + w) - 21 * s, wy(y), .1], s: [s, s, 1], tint: o.tint});
};
// the name page's window, any size; age: frames since it opened (it grows for 9). True once it is open: draw inside then
K.window = (x0, y0, x1, y1, title, age, right) => {
  const u = Math.min(1, (age === undefined ? 9 : age) / 9), h = ((y1 - y0) / 2 - 8.2) * Math.max(.02, u) * PX, w = (x1 - x0) * PX / 2 - .8;
  HSD.draw(parts.two.models[4], {f: 5, hide: new Set([6]), jt: {1: [wx((x0 + x1) / 2), wy((y0 + y1) / 2), 0], 2: [-w, -h, null], 3: [-w, h, null], 4: [w, -h, null], 5: [w, h, null]}, tint: [.9, 1.06, 1.14, 1]});
  if (u < 1) return false;
  const col = [.8, .8, .84, 1];
  if (title) { K.text(title, x0 + 12, y0 + 12, {size: [.42, .46], col}); K.rect(x0 + 10, y0 + 21, x1 - 10, y0 + 22.2, [.6, .6, .64, .8]); }
  if (right) K.text(right, x1 - 132, y0 + 12, {w: 120, align: 2, size: [.42, .46], col});
  return true;
};
// the selection box round a rectangle, pulsing as the letter grid's does
K.cursor = (x0, y0, x1, y1) => {
  const n = K.t % 11, b = n <= 5 ? n / 5 : 1;
  frame9(parts.two.models[6][0].d[0].tex[0].im, x0 - 1, y0 - 1, x1 + 1, y1 + 1, Math.min(12, (y1 - y0) / 2 + 1), 1, [1 - .42 * b, .8 - .28 * b, 0, 1], .25);
};
// the teal bars along the bottom: K.hints([["A", "Select"], ["B", "Back"]], age)
K.hints = (list, age) => {
  if (!list.length) return;
  const s = [.44, .54], says = list.map(([b, w]) => b + " - " + w), wide = says.map(q => K.width(q, s) + 26), gap = 6, x0 = 54, x1 = 586;
  const spare = (x1 - x0 - gap * (list.length - 1) - wide.reduce((a, b) => a + b, 0)) / list.length;
  let x = x0; const slide = 1 - Math.min(10, age === undefined ? 10 : age) / 10;
  says.forEach((q, i) => {
    const w = wide[i] + spare, dx = slide * slide * (i < list.length / 2 ? -640 : 640), a = x + dx;
    K.rect(a, 413, a + w, 433, [.13, .42, .5, 1]); K.rect(a + 1.2, 414.2, a + w - 1.2, 431.8, [.02, .11, .15, 1]);
    K.text(q, a, 423, {w, align: 1, size: s}); x += w + gap;
  });
};
return K;
})();
