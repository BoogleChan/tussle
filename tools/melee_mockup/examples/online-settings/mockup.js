// SPDX-License-Identifier: GPL-2.0-or-later
// The online settings, reached from two places: Online Play > Settings and Options > Online. Three pages: Delay, Slippi (what is
// Slippi's own, and its account) and CRT Recomp (what this port adds, and the YouGame account; a placeholder name). Delay is Custom Rules' rows over one picture of
// frames that goes with the row; Slippi is Name Entry's box over three photos; CRT Recomp is one big picture of a match beside its settings. One
// thing moves for the setting the stick is on. Words, lines and lists are examples/controllers-menu's.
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
const moves = {}, move = (id, to, frames, curve) => { const m = moves[id]; if (!m) { moves[id] = {a: to, b: to, at: T - 99, v: to}; return to; } if (abs(m.b - to) > 1e-6) { m.a = m.v; m.b = to; m.at = T; } const f = T - m.at; m.v = f >= frames ? m.b : lerp(m.a, m.b, curve(f)); return m.v; };

// ---- letters, lines and pictures (examples/controllers-menu)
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
const made = {}, once = (k, f) => made[k] = made[k] || f();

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
const picture = (c, w) => { const q = mk(w, round(c.height * w / c.width)), g = q.getContext("2d"); g.imageSmoothingQuality = "high"; g.drawImage(c, 0, 0, q.width, q.height); return HSD.addTex(q.width, q.height, new Uint8Array(g.getImageData(0, 0, q.width, q.height).data.buffer)); };
const flat = (tex, x, y, w, h, col, o) => { const z = o && o.z || 17.65, [u0, v0, u1, v1] = o && o.uv || [0, 0, 1, 1]; HSD.quads(tex, [x - w, y + h, z, u0, v0, x + w, y + h, z, u1, v0, x + w, y - h, z, u1, v1, x - w, y + h, z, u0, v0, x + w, y - h, z, u1, v1, x - w, y - h, z, u0, v1], col, o && o.rgb ? {rgb: 1} : undefined); };
const CREAM = [.93, .93, .72, 1], edge = (x0, x1, y0, y1, col, t) => { t = t || .055; flat(-1, (x0 + x1) / 2, y1, (x1 - x0) / 2 + t, t, col); flat(-1, (x0 + x1) / 2, y0, (x1 - x0) / 2 + t, t, col); flat(-1, x0, (y0 + y1) / 2, t, (y1 - y0) / 2, col); flat(-1, x1, (y0 + y1) / 2, t, (y1 - y0) / 2, col); };
const refresh = (id, c) => { gl.bindTexture(gl.TEXTURE_2D, HSD.tex[id].t); gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, gl.UNSIGNED_BYTE, c); };
function text(s, x, y, w, o) {
  o = o || {}; const sc = [o.sc || .7, o.sc || .7], u = .0521, z = o.z || 17, fit = SIS.width(s, {sc}) > w / u ? 1 : 0, a = [];
  for (const [x0, y0, x1, y1, u0, v0, u1, v1] of SIS.quads(s, {x: 0, y: 0, bw: w / u, al: o.al === undefined ? 1 : o.al, fit, sc})) { const X = q => x + q * u - (fit ? .06 : 0), Y = q => y - q * u, A = [X(x0), Y(y0), z, u0, v0], B = [X(x1), Y(y0), z, u1, v0], C = [X(x1), Y(y1), z, u1, v1], D = [X(x0), Y(y1), z, u0, v1]; a.push(...A, ...B, ...C, ...A, ...C, ...D); }
  HSD.quads(FONT, a, o.col || [.75, .75, .75, 1]);
}
const say = s => text(s, -9.5, -9.1, 19);
function sign(s, x, y, most, h, on, dead, red) {
  const key = "sign" + s + !!dead + !!red, L = pic[key] = pic[key] || (() => { const k = ink(s), w = min(480, max(130, k.w * 6.4 + 40)), c = mk(512, 136), g = c.getContext("2d"), X = 256 - w / 2, glowing = red ? "200,30,24" : "0,140,0";
    if (!dead) { g.shadowColor = `rgb(${glowing})`; g.shadowBlur = 16; g.fillStyle = `rgb(${glowing})`; for (let i = 0; i < 2; i++) g.fillRect(X, 26, w, 84); g.shadowBlur = 0; } else { g.fillStyle = "#000"; g.fillRect(X, 26, w, 84); } g.drawImage(tinted(k.c, dead ? "rgb(120,120,120)" : "#000"), 256 - (w - 34) / 2, 36, w - 34, 64); return {t: HSD.addTex(512, 136, new Uint8Array(g.getImageData(0, 0, 512, 136).data.buffer)), w}; })();
  const half = min(most, h * 512 / 136 * L.w / 512); flat(L.t, x, y, half * 512 / L.w, h, [on, on, on, 1], {rgb: 1}); return half;
}
const line = (x0, y0, x1, y1, w, col, z) => { const d = Math.hypot(x1 - x0, y1 - y0) || 1, a = -(y1 - y0) / d * w, b = (x1 - x0) / d * w; z = z || 17.6; HSD.quads(-1, [x0 + a, y0 + b, z, 0, 0, x1 + a, y1 + b, z, 1, 0, x1 - a, y1 - b, z, 1, 1, x0 + a, y0 + b, z, 0, 0, x1 - a, y1 - b, z, 1, 1, x0 - a, y0 - b, z, 0, 1], col); };
const slab = (w, h) => once("slab" + w + "," + h, () => { const c = mk(w, h), k = c.getContext("2d"); k.fillStyle = "rgba(0,0,0,.95)"; k.beginPath(); k.roundRect(5, 5, w - 10, h - 10, 34); k.fill(); k.lineWidth = 8; k.strokeStyle = "rgb(150,150,160)"; k.stroke(); return HSD.addTex(w, h, new Uint8Array(k.getImageData(0, 0, w, h).data.buffer)); });
const say2 = (t, x, yy, w, col, sc, al) => text(t, x, yy, w, {sc: sc || .56, col, z: 17.8, al}), say3 = (t, x, yy, w, col, sc) => say2(t, x, yy, w, col, sc, 0), GREY = [.8, .8, .8, 1], GOLDEN = [.86, .68, .3, 1], WHITE = [.95, .95, .95, 1];
const wrap = (s, w, sc) => { const out = []; let l = ""; for (const t of s.split(" ")) { const n = l ? l + " " + t : t; if (l && SIS.width(n, {sc: [sc, sc]}) * .0521 > w) { out.push(l); l = t; } else l = n; } return l ? [...out, l] : out; };
const panel = (f, o) => KIT.model(M, "MenMainPanel_Top", Object.assign({f: 0, jf: Object.assign({4: T % 800, 41: f}, o && o.bay)}, o));
const two = (a, b) => { text(a, -9.2, -7.86, 18.4, {sc: .64}); text(b, -9.2, -9.12, 18.4, {sc: .5, col: [.86, .68, .3, 1]}); };
const PAGEONLY = new Set([65, 70, 71, 72, 73, 75, 76]), bay = t => { const f = t < 50 ? 850 + t : loop(t - 50, 900, 999, 920); return {60: f, 74: f}; };   // the window shuts in 10 frames and opens in 10 when the menu changes
const NOBAY = new Set([60, 65, 70, 71, 72, 73, 74, 75, 76]), inner = t => t < 50 ? 3600 + t : loop(t - 50, 3700, 3799, 3720), window_ = (from, t) => ({hide: from && t < 10 ? NOBAY : PAGEONLY, bay: bay(t)});
const mdl = n => KIT.scenes[M].models["MenMain" + n + "_Top"], P = n => KIT.pictures[n];

// ---- the settings, by settings.ini's names. v: which value; words: what they are called
const R = {}, ROWS = [];
function row(sec, id, words, v, say, o) { const r = R[id] = Object.assign({sec, id, words, n: words.length, v, k: 999, way: 1, say}, o); ROWS.push(r); return r; }
const frames_ = n => n + (n === 1 ? " frame" : " frames");
row("delay", "delay", [..."123456789"], 1, r => "In online matches, a press counts " + frames_(r.v + 1) + " later.", {rule: "Online delay"});
row("delay", "offline_delay", ["OFF", ..."123456789"], 2, r => r.v ? "In offline matches, a press counts " + frames_(r.v) + " later." : "In offline matches, no delay is added.", {rule: "Offline delay"});
row("delay", "auto_delay", ["OFF", "ON"], 0, r => r.v ? "Set by the ping. On Slippi: the Online delay you set." : "Every match uses the Online delay you set.", {rule: "Auto delay"});
row("delay", "variable_delay", ["OFF", "ON"], 0, r => r.v ? "1 on 1: a frame less on a good connection." : "The delay stays the same all match.", {rule: "Variable delay"});
row("slippi", "account", [], 0, () => slSays(), {act: 1});
row("slippi", "input_suggestions", ["OFF", "ON"], 1, r => r.v ? "Slippi players see your presses sooner." : "Slippi players see your presses with each frame.", {name: "Input suggestions"});
row("slippi", "chat", ["ON", "DIRECT", "OFF"], 0, r => ["Quick chat in every online mode.", "Quick chat in Direct only.", "No quick chat messages."][r.v], {name: "Quick chat"});
row("slippi", "spectator", ["OFF", "ON"], 1, r => r.v ? "Slippi Launcher can watch and broadcast your games." : "Slippi Launcher can't watch your games.", {name: "Spectators"});
row("recomp", "ping_display", ["OFF", "ON"], 1, r => r.v ? "Each player's ping, at the top left of a match." : "No ping is shown in a match.", {name: "Ping display"});
row("recomp", "other_skins", ["ONLY MINE", "EVERYONE'S"], 1, r => r.v ? "In a room: you see the others' skins too." : "In a room: the others wear the game's own colors.", {name: "Skins"});
row("recomp", "early_inputs", ["OFF", "ON"], 1, r => r.v ? "Players on this build see your presses sooner." : "Players on this build see them with each frame.", {name: "Early inputs"});
row("recomp", "yg", [], 0, () => ygSays(), {act: 1});
const SECTIONS = [["delay", "Delay", "Online delay, offline delay and Auto delay."], ["slippi", "Slippi", "Slippi's own settings and your Slippi account."], ["recomp", "CRTRecomp", "What this port adds, and your YouGame account."]], TITLE = {delay: "Delay", slippi: "Slippi", recomp: "CRTRecomp", yougame: "YouGame"};
const OPTIONS = [["Controllers", "Set up controllers and Rumble."], ["slp20", "Select sound options."], ["Video", "Select video options."], ["Online", "Delay, Slippi and CRT Recomp."], ["slp23", "Select language display."], ["slp24", "Erase melee records, etc."]], OPTVIEW = [0, 1, 2, 9, 4, 5];
const ONLINE = [["slp33", "Play ranked matches."], ["slp34", "Play unranked matches."], ["slp58", "Play a specific person."], ["slp62", "Play teams games."], ["slp63", "Play FFA games with items."], ["Lobby", "Play with friends. Make a lobby or enter its code."], ["Settings", "Delay, Slippi and CRT Recomp."]];
const LISTS = {options: {rows: OPTIONS, at: 3}, online: {rows: ONLINE, at: 6}, settings: {rows: SECTIONS, at: 0}};
const YG = {st: "in", at: 0, name: "PLUM", code: "PLUM#482", key: "", why: ""}, SL = {st: "in", at: 0};   // out, getting, code, in
const S = {from: "online", page: "online", hover: 6, sec: 0, row: null, at: 0, back: false, since: Array(10).fill(999), cool: 0, out: null, outAt: 99, outRow: 0, grab: null, was: 0, about: false, no: 99, on: 0, ask: null, full: false, leave: 0, ping: 60, pressAt: 999};
const live = () => ROWS.filter(r => r.sec === S.page), LIGHT = {options: [0xF0, 0xC8, 0x5A, 255], online: [120, 255, 190, 255]}, CARD = [153, 255, 204];
const val = r => r.words[r.v];

function setup() {
  const s = KIT.scenes[M]; s.full = true; s.lights.forEach(l => { if ((l.fl & 3) === 2) l.k = .000337; }); makePictures(); HSD.scene(KIT.camera);
}
const names = (s, x, y, w, col, k, al, z) => text(s, x, y + .5, w, {sc: k || .576, col: col || GREY, z: z || 17.75, al: al || 0});
const mintCard = () => once("mintcard", () => mdl("ConTop").map((j, i) => i !== 15 ? j : Object.assign({}, j, {d: j.d.map(d => Object.assign({}, d, {dif: CARD, an: d.an && Object.assign({}, d.an, {tr: d.an.tr.filter(t => t.t < 4 || t.t > 6)})}))})));

// ---- the lists: Melee's plates (MenMainConTop_Top, whose frame is the number of rows), and the window with a picture of the next page
function plates(list, hover, t, start, since) {
  const L = LISTS[list], n = L.rows.length, m = S.from === "online" ? mintCard() : mdl("ConTop"), gone = start === 340 || start === 380, jf = {3: start + Math.min(19, t)};
  const ours = list === "settings" || hover === L.at, base = ours ? 1400 : list === "options" ? 1300 + 50 * OPTVIEW[hover] : [2000, 2050, 2100, 3150, 3200, 2100][hover];
  for (let k = 4; k < 14; k++) jf[k] = n; jf[14] = loop(gone ? 60 : Math.min(t, since[hover]), base, base + 49, base + 20);
  const jt = {}, js = {}; if (n > 6) { const at = [...Array(6)].map((_, k) => { const j = m[4 + k], v = i => { const q = j.an && j.an.tr.find(q => q.t === i); return q ? HSD.ev(q.k, 6) : j.t[i - 5]; }; return [v(TX), v(TY), v(7)]; }); for (let k = 0; k < n; k++) { const q = k * 5 / (n - 1), i = min(4, floor(q)), e = q - i; jt[4 + k] = [lerp(at[i][0], at[i + 1][0], e), at[0][1] + (lerp(at[i][1], at[i + 1][1], e) - at[0][1]) * .93, lerp(at[i][2], at[i + 1][2], e)]; js[4 + k] = [.86, .86, .86]; } }
  const o = {f: 0, jf, jt, js, hide: new Set(gone ? [14] : []), im: ours ? {40: drawing(list === "settings" ? SECTIONS[hover][0] : "settings")} : undefined}, X = HSD.pose(m, o).X; HSD.draw(m, o);
  const cur = mdl("Cursor");
  for (let k = 0; k < n; k++) {
    const on = k === hover, s = since[k], hide = new Set(on ? [11] : [11, 9]), nm = list === "settings" ? L.rows[k][1] : L.rows[k][0]; if (!on || s > 10) hide.add(9);
    HSD.draw(cur, {f: 0, root: X[4 + k], hide, im: {3: P(nm.startsWith("slp") ? nm : "label" + nm)}, jf: {2: (on ? 50 : 0) + T % 50, 3: on ? 1 : 0, 4: on ? loop(s, 50, 250, 50) : Math.min(49, s), 9: Math.min(10, s)}});
  }
}
const theirs = () => S.from === "online" ? {84: P("titleOnlinePlay"), 85: P("titleSettings")} : {85: P("titleOnline")};   // Online Play, Settings or Options, Online
function outerList() {   // Options or Online Play: the first page
  const t = S.at, im = S.from === "online" ? {84: P("titleOnlinePlay")} : {}, L = LISTS[S.page]; panel(t < 50 ? 3650 + t : loop(t - 50, 900, 999, 920), Object.assign(t < 50 ? window_(false, t) : {}, {im: Object.assign({}, theirs(), im)}));
  plates(S.page, S.hover, t, 360, S.since); say(L.rows[S.hover][1]);
}
function settingsList() { panel(inner(S.back ? 90 + S.at : S.at), Object.assign(window_(S.back, S.at), {im: theirs()})); plates("settings", S.sec, S.at, S.back ? 360 : 320, S.since); say(SECTIONS[S.sec][2]); }
function drawing(id) {   // 128 by 104, a pixel a line, in the frame of Screen Display's own
  return once("next" + id, () => {
    const [w, h, px] = KIT.pixels[mdl("ConTop")[40].d[0].tex[0].tb["6,0"]], c = mk(w, h), g = c.getContext("2d"), d = g.createImageData(w, h); d.data.set(px); g.putImageData(d, 0, 0); g.clearRect(6, 18, w - 12, h - 24);
    const W = "#fff", D = "rgba(255,255,255,.42)", B = (x, y, a, b, col, t) => { g.strokeStyle = col || W; g.lineWidth = t || 1; const o = (t || 1) % 2 / 2; g.strokeRect(x + o, y + o, a - 2 * o, b - 2 * o); }, F = (x, y, a, b, col) => { g.fillStyle = col || W; g.fillRect(x, y, a, b); }, C = (x, y, r, col, fill) => { g.beginPath(); g.arc(x, y, r, 0, 7); if (fill) { g.fillStyle = col || W; g.fill(); } else { g.strokeStyle = col || W; g.lineWidth = 1; g.stroke(); } };
    const word = (s, x, y, a, b, col) => g.drawImage(tinted(ink(s).c, col || W), x, y, a, b);
    ({
      settings() { [["DELAY", 40], ["SLIPPI", 46], ["CRT RECOMP", 60]].forEach(([s, a], i) => { const y = 25 + i * 24; g.fillStyle = i ? D : W; g.beginPath(); g.roundRect(14 + i * 6, y, 88, 17, 4); g.fill(); C(24 + i * 6, y + 8.5, 5, "#000", 1); g.globalCompositeOperation = "destination-out"; word(s, 34 + i * 6, y + 5, a * .95, 8, "#000"); g.globalCompositeOperation = "source-over"; }); },
      delay() { for (let k = 0; k < 4; k++) { const y = 22 + k * 11; F(12, y, 58, 8, k ? D : W); B(74, y, 42, 8, k ? D : W); F(92, y + 2, 6, 4, k ? D : W); } B(8, 70, 112, 28, D); for (let i = 0; i < 9; i++) F(32 + i * 9, 74, 2, 3, D); C(20, 87, 4); F(26, 85, 18, 4, W); F(44, 81, 11, 12, W); },
      slippi() { g.fillStyle = W; g.beginPath(); g.roundRect(18, 23, 92, 17, 5); g.fill(); for (let i = 0; i < 3; i++) { const x = 9 + i * 38; B(x, 48, 34, 27, W); F(x + 6, 79, 22, 4, D); F(x + 11, 87, 12, 6, W); } F(14, 66, 24, 1); C(20, 58, 3, W, 1); C(32, 58, 3, W, 1); F(53, 54, 22, 6, W); F(53, 64, 22, 6, D); B(90, 54, 12, 9, W); B(106, 52, 7, 5, D); B(106, 61, 7, 5, D); },
      recomp() { B(9, 24, 66, 50, W); F(14, 63, 56, 1); C(30, 48, 5, W, 1); F(28, 53, 4, 10); C(54, 48, 5, W, 1); F(52, 53, 4, 10); F(14, 29, 24, 4, D); for (let i = 0; i < 4; i++) { B(81, 24 + i * 13, 38, 10, i ? D : W); F(84, 28 + i * 13, 16, 3, i ? D : W); F(106, 27 + i * 13, 9, 5, i ? D : W); } },
    })[id]();
    return HSD.addTex(w, h, new Uint8Array(g.getImageData(0, 0, w, h).data.buffer));
  });
}

// ---- Delay: Custom Rules. Each setting is one of its rows (MenMainCursorRl_Top): the plate with the name, the turning knob, the black window
const M_ = {}, BIG = .88, SMALL = .62;
function ruleRow(r, x, y, k, on, wide) {   // wide: the window's length, in the row's own units
  const m = mdl("CursorRl"), f = on ? 49 : 24, grab = S.grab === r, hide = new Set(); if (!on) hide.add(16); hide.add(8); if (!on || !grab && r.n > 2) hide.add(13);
  const push = MO.push(r.k), js = {6: [wide / 8.5, 1, 1]}, jt = {5: [13.7 + wide - 8.5, 0, 0], 14: [wide - .58 + (r.way > 0 ? .3 * push : 0), .06, .1], 15: [.38 - (r.way < 0 ? .3 * push : 0), -.06, .1]};
  if (on && !hide.has(13)) jt[13] = [0, 0, 0];
  HSD.draw(m, {f: T % 200, jf: {2: min(f, (on ? 25 : 0) + S.on), 7: on ? 1 : 0, 16: T % 100}, t: [x, y, 18.7 - 0], s: [k, k, k], hide, js, jt, im: {7: P("rule" + r.rule)}});
  S.boxes[r.id] = [x - 10.9 * k, x + wide * k, y - .75 * k, y + .75 * k];
}
function value(r, x, y, k) {   // what the window says; a new one comes in from the side it was turned to, in Melee's 4 frames
  const say_ = (v, dx, a) => { const w = r.words[v], col = S.row === r ? [1, .85, .35, a] : [.92, .92, .92, a], X = x + (4.25 + dx) * k; if (w.length === 1) return digit(w, X, y, 1.22 * k, col); const W = ink(w); flat(once("v" + w, () => upload(W.c)), X, y, .036 * W.w * k, .72 * k, col, {z: 18.95}); };
  const q = r.k < 4 ? (r.k + 1) / 5 : 1; if (q < 1 && r.p !== undefined) say_(r.p, -r.way * 1.6 * q, 1 - q); say_(r.v, r.way * 1.6 * (1 - q), q);
}
const digit = (n, x, y, k, col) => flat(once("dg" + n, () => upload(cvs(mdl("NmRl")[1].d[0].tex[0].tb[n + ",0"]))), x, y, .84 * k / 2, 1.12 * k / 2, col, {z: 19}), capA = lit => once("capA" + lit, () => { const c = mk(320, 320), g = c.getContext("2d"), p = pen(g, lit ? [1, .86, .42] : [.45, .95, .75], 11); p.round(160, 160, 126, .5, lit); p.word("A", 160, 160, 168, lit); return picture(c, 64); });
const RUN = () => (T % 150) - 24;   // the press they all show: at 0, then a frame of the game every 12 of these
const bead = (x, y, r, col) => flat(once("bead", () => { const c = mk(64, 64), g = c.getContext("2d"); g.fillStyle = "#fff"; g.beginPath(); g.arc(32, 32, 28, 0, 7); g.fill(); return upload(c); }), x, y, r, r, col, {z: 18.9});
const COL = i => -2.5 + i * 1.52, AT = [[48, 2], [200, 3], [270, 4]];
function lane(id, who, y, n, col, save) {   // one kind of match: from the press to the frame it counts on
  const f = RUN(), to = move(id, n, 10, MO.turn), x0 = COL(0), lit = f >= 0 && f < 14, head = f < 0 ? 0 : min(f / 12, to), land = f >= to * 12 && f < to * 12 + 10 ? 1 - (f - to * 12) / 10 : 0; names(who, -11.5, y, 7.8, WHITE, .5, 0, 18.9);
  const bar = (b, c, z) => b > 0 && flat(-1, (x0 + COL(b)) / 2, y, (COL(b) - x0) / 2, .24, c, {z}); bar(to, [.17, .21, .38, 1], 18.8); if (f < 100) bar(head, [.4, .5, .95, 1], 18.82); if (save) for (let q = 0; q < 5; q++) flat(-1, COL(to) + .75 + q * .27, y, .07, .06, col, {z: 18.82});
  if (to > .02) { const k = 1 + .15 * land; flat(-1, COL(to), y, .56 * k, .62 * k, col, {z: 18.94}); digit(round(to), COL(to), y, 1.1, [.05, .04, 0, 1]); } flat(capA(lit), x0, y, lit && f < 6 ? .54 : .62, lit && f < 6 ? .54 : .62, [1, 1, 1, 1], {rgb: 1, z: 18.96});
}
function shown() {   // the lines under the rows, for the one the stick is on: [who, frames, a frame saved]
  const n = R.delay.v + 1, r = S.row, q = AT[floor(T / 150) % 3]; if (r === R.offline_delay) return [["Offline", r.v]]; if (r === R.delay) return [["Online", n]];
  if (r === R.auto_delay) return r.v ? [["This build, " + q[0] + " ms", q[1]], ["Slippi", n]] : [["This build", n], ["Slippi", n]];
  return r.v && n > 1 ? [["Good connection", n - 1, 1], ["Any other", n]] : [["Every connection", n]];
}
M_.delay = t => {   // Custom Rules' rows as they are there, and one picture under them that goes with the row
  if (t < 10) return; ROWY.forEach(([id, y]) => { const r = R[id]; ruleRow(r, 1.1, y, .9, S.row === r, 8.5); value(r, 1.1, y, .9); }); if (t < 14) return;
  flat(-1, 0, -3.55, 12.2, 2.75, [.42, .45, .58, 1], {z: 18.4}); flat(-1, 0, -3.55, 12.13, 2.68, [.03, .04, .14, 1], {z: 18.5}); const L = shown(), key_ = S.row.id; for (let i = 1; i < 10; i++) { digit(i, COL(i), -1.55, .95, [.5, .52, .6, 1]); flat(-1, COL(i), -4.1, .025, 1.75, [.3, .32, .45, .8], {z: 18.6}); }
  L.forEach(([who, n, save], i) => lane(L.length > 1 ? key_ + i : "one", who, L.length > 1 ? -3.3 - i * 1.65 : -4.1, n, save || L.length > 1 && !i && key_ === "auto_delay" && R.auto_delay.v ? [.45, 1, .72, 1] : [1, .78, .2, 1], save));
};
const ROWY = [["delay", 6.35], ["offline_delay", 4.6], ["auto_delay", 2.85], ["variable_delay", 1.1]];

// ---- Slippi: the account in Name Entry's box, and three photos
function edgeGold(x, y, w, h, z) { const q = .07 + .035 * (MO.pulse(T) - 1) * 10; for (const d of [-1, 1]) { flat(-1, x, y + d * h, w + q, q, [1, .82, .25, 1], {z}); flat(-1, x + d * w, y, q, h + q, [1, .82, .25, 1], {z}); } }
function lamp(r, x, y, most) {   // the setting's word, lit, and the arrows while it is held
  const v = val(r), off = v === "OFF" || v === "ONLY MINE", hw = sign(v, x, y, most, .6, 1, off); if (S.grab === r) for (const w of [-1, 1]) if (r.v + w >= 0 && r.v + w < r.n) tri(x + w * (hw + .25 + (r.way === w ? .25 * MO.push(r.k) : 0)), y, .3, w, 17.7); return hw;
}
M_.slippi = t => {
  if (t < 10) return; const inn = SL.st === "in", acc = R.account, on = S.row === acc, o = MO.slide(clamp(t - 10, 0, 9)), up = 12 * (1 - o);
  HSD.draw(mdl("ConEtNw"), {f: 19, hide: new Set([1, 2, 4, 6, 13]), jt: {12: [0, 4.35 + up, 17]}, js: {12: [1.42, 1.25, 1]}, tint: on ? undefined : [.8, .8, .85, 1]});
  if (t >= 19) { dark(inn ? "PLUM" : SL.st === "look" ? "LOOKING" : "LOG IN", 0, 4.35, .9, inn ? undefined : [.35, .35, .6, 1]); names(inn ? "Slippi account" : "Slippi account: not logged in", -8.2, 6.55, 12, on ? [1, .85, .35, 1] : GREY, .54); if (inn) names("PLUM#482", 0, 6.55, 8.2, WHITE, .54, 2); if (on) edgeGold(0, 4.35, 8.5, 1.55, 18.4); } S.boxes.account = [-8.5, 8.5, 2.8, 6];
  const L = [R.input_suggestions, R.chat, R.spectator], sm = PHOTO.ping_display(0), pic = L.map(r => PHOTO[r.id](r.v, sm)); shoot("copy", 480, 360, [0, 0, 0], () => {});
  L.forEach((r, i) => { const x = (i - 1) * 8.3, y = -.85 - up, on = S.row === r, f = r.k < 10 ? 1 - r.k / 10 : 0; flat(-1, x, y, 3.92, 2.62, [.42, .45, .58, 1], {z: 18}); flat(pic[i], x, y, 3.84, 2.54, [1, 1, 1, 1], {rgb: 1, z: 18.1, uv: [0, .94, 1, .06]}); if (f) flat(-1, x, y, 3.84, 2.54, [1, 1, 1, f * .5], {z: 18.2}); if (on) edgeGold(x, y, 4, 2.7, 18.4);
    if (t >= 19) { names(r.name, x - 3.9, -4.2, 7.8, on ? [1, .85, .35, 1] : WHITE, .5, 1, 18.4); lamp(r, x, -5.55, 1.7); } S.boxes[r.id] = [x - 4, x + 4, -6.1, 1.8]; });
};

// ---- CRT Recomp: one big picture of a match, and the four settings beside it
const SHOW = {ping_display: () => PHOTO.ping_display(R.ping_display.v), other_skins: () => PHOTO.other_skins(R.other_skins.v), early_inputs: () => PHOTO.early_inputs(R.early_inputs.v), yg: () => PHOTO.yg()};
M_.recomp = t => {
  if (t < 10) return; const o = MO.slide(clamp(t - 10, 0, 9)), x = -5.3 - 20 * (1 - o), y = .55, pic = SHOW[S.row.id](), f = max(S.row.k < 10 ? 1 - S.row.k / 10 : 0, S.on < 6 ? 1 - S.on / 6 : 0);
  flat(-1, x, y, 6.98, 5.26, [.42, .45, .58, 1], {z: 18}); flat(pic, x, y, 6.88, 5.16, [1, 1, 1, 1], {rgb: 1, z: 18.1, uv: [0, 1, 1, 0]}); if (f) flat(-1, x, y, 6.88, 5.16, [.6, .7, 1, f * .35], {z: 18.2});
  [R.ping_display, R.other_skins, R.early_inputs, R.yg].forEach((r, i) => { const X = 7.35 + 20 * (1 - MO.slide(clamp(t - 10 - i * 2, 0, 9))), Y = 4.62 - i * 2.72, on = S.row === r; flat(-1, X, Y, 5, 1.17, on ? [.3, .23, .02, .95] : [.03, .04, .14, .85], {z: 18}); flat(-1, X, Y - 1.17, 5, .04, on ? [1, .82, .25, 1] : [.42, .45, .58, 1], {z: 18.1}); if (on) edgeGold(X, Y, 5, 1.17, 18.4);
    names(r.name || "YouGame", X - 4.65, Y, 5.9, on ? [1, .85, .35, 1] : WHITE, .52, 0, 18.4); const inn = YG.st === "in", v = r.act ? inn ? YG.name : "SIGN IN" : val(r), off = r.act ? !inn : v === "OFF" || v === "ONLY MINE", hw = sign(v, 0, 40, 1.6, .55, 1, off); sign(v, X + 4.65 - hw, Y, 1.6, .55, 1, off); S.boxes[r.id] = [2.4, 12.3, Y - 1.17, Y + 1.17]; });
};

// ---- the pictures, each showing its setting as it is now
const PINGS = [48, 49, 48, 51, 50, 48, 47, 49];
function shoot(id, w, h, back, fn) { const t = HSD.target("shot" + id, w, h, back, () => { HSD.setFog(false); HSD.scene({cam: {eye: [0, 0, 106], near: 40, far: 300, p: [25, 4 / 3, 0, 0]}, lights: KIT.fighterLights, fog: null}); gl.disable(gl.DEPTH_TEST); fn((x0, y0, x1, y1, col, a, tex, o) => rects(tex === undefined ? -1 : tex, [[x0, y0, x1, y1]], [...col, a === undefined ? 1 : a], o)); }); HSD.scene(KIT.camera); HSD.setFog(true); return t; }
function standing(q, skin, zoom, y) {   // two players on a stage
  y = y || 330; for (let x = 0; x < 640; x += 64) q(x, 0, x + 2, 480, [.2, .26, .6], .3); for (let v = 40; v < 480; v += 64) q(0, v, 640, v + 2, [.2, .26, .6], .3); q(40, y, 600, 480, [.075, .09, .25]); q(40, y - 3, 600, y + 3, [.55, .62, 1]);
  gl.clearDepth(1); gl.clear(gl.DEPTH_BUFFER_BIT); gl.enable(gl.DEPTH_TEST); gl.depthFunc(gl.LEQUAL);
  const w = n => T * .999 % KIT.fighters[n].anims.Wait1.end; KIT.actor("Marth", "Wait1", w("Marth"), 190, y, zoom, PI / 2); const n = skin ? "FoxSkin" : "Fox"; KIT.actor(n, "Wait1", w(n), 450, y, zoom, -PI / 2);  gl.disable(gl.DEPTH_TEST);
}
function sooner(id, on, who) {   // you jab, and the other player's screen shows it: a moment later, or longer. Slowed down
  return shoot(id, 960, 720, [.015, .02, .075], q => { for (const x of [0, 326]) { q(x, 0, x + 314, 480, [.05, .065, .2]); q(x, 350, x + 314, 354, [.55, .62, 1]); q(x, 354, x + 314, 480, [.075, .09, .25]); } q(314, 0, 326, 480, [.42, .45, .58]); gl.clearDepth(1); gl.clear(gl.DEPTH_BUFFER_BIT); gl.enable(gl.DEPTH_TEST); gl.depthFunc(gl.LEQUAL);
    const A = KIT.fighters.Fox.anims, c = T % 190; [[150, 40], [476, on ? 50 : 72]].forEach(([x, at]) => { const u = (c - at) * .45, hit = u >= 0 && u < A.Attack11.end - 1; KIT.actor("Fox", hit ? "Attack11" : "Wait1", hit ? u : 0, x - 10, 352, 12.5, PI / 2); }); gl.disable(gl.DEPTH_TEST); small("You", 157, 66, 1.25, [1, 1, 1, 1], 1); small(who, 483, 66, 1.25, [1, 1, 1, 1], 1); });
}
const small = (s, x, y, k, col, al, w) => KIT.text(s, x, y, {size: [k, k], col, align: al || 0, w});
const PHOTO = {
  input_suggestions: on => sooner("sugg", on, "Slippi"), early_inputs: on => sooner("early", on, "PLUM"),
  yg: () => shoot("yg", 960, 720, [.03, .035, .11], q => { const inn = YG.st === "in"; q(60, 150, 580, 270, [.72, .74, 1]); small(inn ? YG.name : "Not signed in", 320, 210, inn ? 2.2 : 1.5, [.1, .1, .3, 1], 1); small("YouGame", 320, 90, 1.3, [1, 1, 1, 1], 1); small(inn ? YG.code : "Sign in to make lobbies", 320, 330, inn ? 1.5 : 1.1, [.8, .82, .95, 1], 1); if (!inn) small("and join your friends.", 320, 376, 1.1, [.8, .82, .95, 1], 1); }),
  ping_display: on => shoot("ping", 960, 720, [.015, .02, .075], q => { standing(q, 0, 11, 345); if (on) { const p = PINGS[floor(T / 40) % 8]; small("PLUM " + p + " ms", 26, 62, 1.15, [.6, .68, 1, 1]); } }),
  chat: v => shoot("chat", 960, 720, [.03, .035, .11], q => ["Unranked", "Direct"].forEach((n, i) => { const y = 30 + i * 212, ok = v === 0 || v === 1 && i === 1, t = (T + i * 70) % 260, x = ok ? lerp(640, 250, t < 9 ? MO.slide(t) : 1) : 250; q(10, y, 630, y + 204, [.08, .1, .24]); q(10, y, 630, y + 3, [.35, .4, .75]); small(n, 26, y + 102, 1.1, ok ? [1, 1, 1, 1] : [.5, .5, .55, 1]); if (!ok) { q(420, y + 100, 460, y + 106, [.5, .5, .55]); return; } if (t < 200) { q(x, y + 52, x + 372, y + 152, [.93, .95, 1]); q(x, y + 52, x + 12, y + 152, [.36, .45, 1]); small("Good game", x + 40, y + 102, 1.3, [.08, .08, .2, 1], 0, 330); } })),
  other_skins: v => shoot("skins", 960, 720, [.015, .02, .075], q => { standing(q, v, 12, 318); small("You", 190, 345, .85, [1, .55, .55, 1], 1); small("PLUM", 450, 345, .85, [.6, .68, 1, 1], 1); }),
  spectator: (on, pic_) => shoot("spec", 960, 720, [.03, .035, .11], q => { const tv = (x, y, w, lit) => { const h = w * .75; q(x - 8, y - 8, x + w + 8, y + h + 8, [.6, .64, .66]); q(x - 4, y - 4, x + w + 4, y + h + 4, [.1, .11, .13]); lit ? KIT.picture(pic_, x, y, x + w, y + h, {flip: 1}) : q(x, y, x + w, y + h, [.03, .03, .04]); q(x + w * .3, y + h + 8, x + w * .7, y + h + 18, [.45, .48, .5]); };
    const lineC = on ? [1, .8, .3] : [.3, .31, .4]; q(286, 196, 420, 201, lineC); for (const y of [93, 196, 297]) q(420, y, 468, y + 5, lineC); q(418, 93, 423, 302, lineC); if (on) for (let k = 0; k < 3; k++) { const f = (T + k * 40) % 120 / 120; q(290 + 176 * f - 6, 190, 290 + 176 * f + 6, 207, [1, 1, .85], f < .72 ? 1 : 0); } tv(34, 112, 240, 1); for (const y of [54, 156, 258]) tv(474, y, 104, on); }),
};
const tri = (x, y, s, w, z) => HSD.quads(-1, [x - w * s * .5, y + s, z, 0, 0, x + w * s * .6, y, z, 0, 0, x - w * s * .5, y - s, z, 0, 0], [1, .8, .2, 1]);

// ---- YouGame: Name Entry. The name or the code in its box, the steps to sign in, and its long gold key at the bottom
const KEYCHARS = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789", STEP = () => ({out: 0, getting: 0, code: 1, in: 3})[YG.st];
const dark = (s, x, y, h, col) => { const k = ink(s), w = k.w / 20 * h; flat(once("dk" + s, () => upload(k.c)), x, y, w, h, col || [.1, .1, .28, 1], {z: 17.8}); return w; };
M_.yougame = t => {
  const m = mdl("ConEtNw"), f = clamp(t, 0, 19), inn = YG.st === "in", o = clamp((t - 10) / 5, 0, 1); if (t < 5) return;
  HSD.draw(m, {f, hide: new Set([1, 2, 4, 6, 13]), jt: {12: [0, 4.3, 17]}, js: {12: [1.55 * max(.01, o), 1.35, 1]}});
  if (o === 1) {
    names(inn ? "Signed in as" : YG.st === "code" ? "Your code" : "Not signed in", -9, 6.62, 18, GREY, .56);
    if (inn) dark(YG.name, 0, 4.3, .95); else { const n = YG.st === "code" ? min(8, floor(YG.at / 5)) : 0; for (let i = 0; i < 8; i++) { const x = (i - 3.5) * 1.95 + (i < 4 ? -.35 : .35); if (i < n) { const u = YG.at - i * 5 - 5; dark(YG.key[i], x, 4.4 + (u < 9 ? .5 * (1 - MO.slide(u)) : 0), .85); } flat(-1, x, 3.15, .7, .06, YG.st === "getting" && floor(YG.at / 8) % 8 === i ? [1, 1, 1, 1] : [.2, .2, .45, 1], {z: 17.8}); } dark("-", 0, 4.4, .85); }
    if (inn) { names("Connect code", -9, .9, 6, GREY, .6); names(YG.code, -2.6, .9, 11, WHITE, .8); names("You can make a lobby and join your friends' lobbies.", -9, -1.3, 18, GREY, .56); }
    else ["YouGame makes a code.", "Approve it in your browser.", "You're signed in."].forEach((s, i) => { const y = 1.35 - i * 1.65, at = STEP(), a = i === at, col = a ? [1, .8, .25, 1] : i < at ? [.45, 1, .72, 1] : [.4, .42, .5, 1], p = a ? MO.pulse(T) : 1; bead(-8.4, y, .62 * p, col); digit(i + 1, -8.4, y, .8, [.05, .05, .1, 1]); names(s, -7.2, y, 16.6, a ? WHITE : i < at ? [.6, .8, .7, 1] : [.55, .55, .6, 1], .58); });
    if (YG.st === "code") { const k = 1 - YG.at / 36000; flat(-1, 0, 2.62, 9, .05, [.3, .3, .36, 1]); flat(-1, -9 + 9 * k, 2.62, 9 * k, .09, [1, .8, .3, 1]); }
  }
  goldKey(t, inn ? "SIGN OUT" : YG.st === "out" ? "SIGN IN" : "CANCEL", 1, S.press);
};
function goldKey(t, word, on, fl) {   // Name Entry's long key; dim while the stick is elsewhere
  const c = on ? 1 : .5; HSD.draw(mdl("ConEtNw"), {f: clamp(t, 0, 19), hide: new Set([1, 2, 6, 12, 13]), hd: new Set(["5,3"]), js: {4: [.94, on && fl > 10 ? .985 + .5 * (MO.pulse(T) - 1) : 1, 1]}, jt: {4: [null, -5.35 - (fl < 3 ? .12 : 0), null]}, tint: [c, c, c, 1]}); if (t >= 15) dark(word, -1.2, -5.98 - (fl < 3 ? .12 : 0), .52, on ? [.12, .09, 0, 1] : [.05, .04, 0, 1]);
}
function warning() {   // Melee's own (MenMainWarCmn_Top): it opens in 10 frames, NO is chosen first
  const w = S.ask, m = mdl("WarCmn"), f = min(10, w.t); HSD.draw(m, {f, hide: new Set([6, 7, 11])}); if (w.t < 10) return;
  for (const [j, on] of [[7, !w.yes], [6, w.yes]]) HSD.draw(m, {f, hide: new Set([1, 11].filter(q => q !== 1).concat([j === 7 ? 6 : 7, 8])), hd: new Set(["1,0", "2,0", "2,1"]), js: on ? {[j]: [MO.pulse(T), MO.pulse(T), 1]} : undefined, tint: on ? [1, 1, 1, 1] : [.35, .35, .35, 1]});
  names(w.of === "slippi" ? "Log out of Slippi?" : "Sign out of YouGame?", -5.6, 2.8, 12.4, WHITE, .5, 0, 23.4); names(w.of === "slippi" ? "This game forgets the account. The launcher keeps it." : "Signing in again needs a new code.", -5.6, 1.9, 12.4, GREY, .44, 0, 23.4);
}

// ---- Y on Delay: the whole screen. What you press, with your own delays (real), and a connection you choose (made up, and marked so)
const need = () => max(0, Math.ceil(S.ping / 2 / 16.683 - .001) - used()), auto = () => clamp(round(S.ping / 4 / 16.683), 2, 4), used = () => R.auto_delay.v ? auto() : R.delay.v + 1;
const HIST = [];
function trial() {
  const both = [["Online delay", used(), 175], ["Offline delay", R.offline_delay.v, 465]], q = S.pressAt; flat(-1, 0, 0, 20, 14, [.01, .015, .05, 1], {z: 17});
  const tex = shoot("trial", 960, 720, [.01, .015, .05], q_ => { for (const [, , x] of both) { q_(x - 140, 252, x + 140, 256, [.55, .62, 1]); q_(x - 140, 256, x + 140, 268, [.1, .12, .32]); } gl.clearDepth(1); gl.clear(gl.DEPTH_BUFFER_BIT); gl.enable(gl.DEPTH_TEST); gl.depthFunc(gl.LEQUAL);
    for (const [, n, x] of both) { const A = KIT.fighters.Fox.anims, u = q - n, hit = u >= 0 && u < A.Attack11.end - 1; KIT.actor("Fox", hit ? "Attack11" : "Wait1", hit ? u : T % A.Wait1.end, x, 252, 9.2, PI / 2); } gl.disable(gl.DEPTH_TEST);
    for (const [s, n, x] of both) { small(s, x, 52, .8, [1, 1, 1, 1], 1); small(n ? frames_(n) + ", " + round(n * 16.683) + " ms" : "None", x, 80, .62, [1, .82, .35, 1], 1); }
    small("REAL: press A and watch both", 320, 24, .5, [.45, 1, .72, 1], 1); q_(30, 290, 610, 292, [.4, .42, .55]); small("SIMULATED: another player's press, at a ping you choose", 320, 312, .5, [1, .6, .5, 1], 1);
    small("Ping " + S.ping + " ms", 60, 344, .72, [1, 1, 1, 1]); q_(230, 342, 580, 348, [.25, .27, .4]); const kx = 230 + 350 * S.ping / 300; q_(230, 342, kx, 348, [1, .8, .3]); q_(kx - 6, 333, kx + 6, 357, [1, .9, .55]);
    const sx = i => 60 + i * 52, n = used(), g = need(), way = S.ping / 2 / 16.683, c = T % 150 / 12; for (let i = 0; i <= 10; i++) q_(sx(i), 378, sx(i) + 2, 418, [.3, .33, .5]); q_(sx(0), 397, sx(10), 399, [.3, .33, .5]);
    q_(sx(0), 390, sx(min(10, min(c, way))), 406, [.36, .5, 1]); if (g) q_(sx(n), 383, sx(min(10, n + g)), 413, [1, .4, .35], .75); q_(sx(n) - 4, 372, sx(n) + 6, 424, [1, .82, .35]); small(g ? frames_(g) + " late: rollback" : "In time: no rollback", 60, 442, .6, g ? [1, .6, .55, 1] : [.45, 1, .72, 1]); small(R.auto_delay.v ? "Auto: " + auto() + "   On Slippi: " + (R.delay.v + 1) : "", 580, 442, .55, [.45, 1, .72, 1], 2);
  });
  flat(tex, 0, 0, 13.6, 10.2, [1, 1, 1, 1], {rgb: 1, z: 17.2, uv: [0, 1, 1, 0]}); names("A: Press   Left, Right: Ping   Hold B: Leave", -13, -9.9, 26, GOLDEN, .5, 1, 17.5); if (S.leave) flat(-1, 0, -10.6, 13 * S.leave / 60, .08, [1, .8, .3, 1], {z: 17.6});
}

// ---- X: what a setting does, in full
const slSays = () => ({in: "Logged in to Slippi.", look: "Looking for Slippi Launcher's account.", out: SL.why || "Uses the account signed in to Slippi Launcher."})[SL.st];
const ABOUT = {
  get yg() { return this.yougame; },
  account: ["Slippi's Unranked, Direct and Teams need a Slippi account. You sign in to it in Slippi Launcher, on this PC. Log in finds that account and uses it here.", "Log out: this game forgets it until you log in again. Slippi Launcher stays signed in."],
  delay: ["How many frames after you press a button it counts, in every online match. With Auto delay on, it is the one used on Slippi. The other player's presses use that time to arrive. 2 is Slippi's default.", "Raise it on a poor connection: fewer jumps in the picture, but your fighter answers later."],
  auto_delay: ["Each match picks its delay from the ping: 2 frames up to about 130 ms, 3 around 200 ms, 4 above that.", "It needs an opponent on this build or Melee Unlocked. Playing on Slippi always uses the Online delay you set."],
  variable_delay: ["When the connection has room, the match runs with one frame less and waits inside each frame instead, so your presses show sooner.", "Native engine, 1 on 1. It turns itself off for an opponent it doesn't suit."],
  offline_delay: ["Your controller reaches the game this many frames late in offline matches too, so offline feels like online.", "Set it to your usual online delay: 2 is the number both start on."],
  early_inputs: ["Each change of your controller is sent the moment it happens, not with the next frame. The other game guesses you right more often: fewer and shorter rollbacks.", "For players on this build or Melee Unlocked. On Native, theirs are used too. The frame's own inputs always decide."],
  input_suggestions: ["Your controller's changes are sent between frames too, so the other player's game sees you sooner. It is like 16 ms less ping.", "This is Slippi's own, for players on Slippi."],
  ping_display: ["Shows each other player's name and ping in the top left during online matches."], chat: ["Slippi's quick chat messages.", "On: in every online mode. Direct: only when you play someone by their code. Off: none are sent or shown."],
  other_skins: ["For a lobby's rooms. Everyone's: you see the skins the others made for their characters. Only mine: you see your own, and theirs in the game's own colors.", "It is also in the lobby's Settings."], spectator: ["Lets Slippi Launcher watch your games and broadcast them to others."],
  yougame: ["YouGame is where lobbies are made and found. Signing in gives you a connect code, and your friends' lobbies let you in with it.", "Press A: a code is made, copied to your clipboard, and YouGame's page opens in your browser. Approve the code there. The game never asks for your password."],
};
function aboutPage() {
  const id = S.page === "yougame" ? "yougame" : S.row.id, r = R[id]; flat(slab(1420, 760), 0, .5, 14.2, 7.6, [1, 1, 1, 1], {rgb: 1, z: 20.6}); names(r ? r.act ? r === R.yg ? "YouGame" : "Slippi account" : r.rule || r.name : "YouGame", -13, 6.6, 17, GOLDEN, .8, 0, 20.9); if (r && !r.act) names(r.id.includes("delay") && r.n > 2 ? r.v || r.id === "delay" ? frames_(r.id === "delay" ? r.v + 1 : r.v) : "Off" : val(r), 4, 6.6, 9, WHITE, .62, 2, 20.9);
  flat(-1, 0, 5.4, 13, .035, [.62, .62, .68, 1], {z: 20.8}); let y = 4.4; for (const p of ABOUT[id]) { for (const l of wrap(p, 25.5, .56)) { names(l, -13, y, 26, GREY, .56, 0, 20.9); y -= 1.05; } y -= .5; } names("B: Back" + (r ? "   Stick: Next setting" : ""), -13, -5.9, 26, GOLDEN, .56, 0, 20.9);
}

// ---- the frame round a page, and the buttons
const does = () => S.row === R.yg ? (YG.st === "in" ? "A: Sign out" : "A: Sign in") + "   X: Details" : S.row && S.row.act ? (SL.st === "in" ? "A: Log out" : "A: Log in") + "   X: Details" : S.page === "yougame" ? (YG.st === "in" ? "A: Sign out" : YG.st === "out" ? "A: Sign in" : "A: Cancel") + "   X: Details" : (S.grab ? "Stick: Change   A: Done   B: Undo" : (S.row.n === 2 && S.row.words[0] === "OFF" ? "A: On / Off" : "A: Change") + (S.page === "delay" ? "   Y: Try it" : "") + "   X: Details");
const ygSays = () => ({out: YG.why || "Sign in to play in lobbies with your friends.", getting: "Asking YouGame for a code.", code: "Copied. YouGame's page is open in your browser.", in: "Signed in to YouGame."})[YG.st];
function sectionPage() {
  panel(inner(S.at), {hide: S.at < 10 ? PAGEONLY : NOBAY, bay: bay(S.at), im: {84: P(S.page === "yougame" ? "titleCRTRecomp" : S.from === "online" ? "titleSettings" : "titleOnline"), 85: P("title" + TITLE[S.page])}}); S.boxes = {}; M_[S.page](S.at); two(S.page === "yougame" ? ygSays() : S.row.say(S.row), does());
}
function leaving() {
  const t = S.outAt, old = Array(10).fill(999), back = S.back; if (LISTS[S.out]) { if (t < 20) plates(S.out, S.outRow, t, back ? 380 : 340, old); } else if (M_[S.out] && t < 5 && S.out === "yougame") { const p = S.page; M_[S.out](14 - t); }
}
function open(page, back) { S.out = S.page; S.outRow = LISTS[S.page] ? S.page === "settings" ? S.sec : S.hover : 0; S.outAt = 0; S.page = page; S.at = 0; S.cool = 5; S.back = !!back; S.on = 99; S.grab = null; S.since.fill(999); }
function set(r, v, d) { if (v === r.v) return; r.p = r.v; r.v = v; r.k = 0; r.way = d; }
function ygSet(st) { YG.st = st; YG.at = 0; if (st === "code") YG.key = [..."K7QD9TXM"]; }
function press(b) {
  if (S.full) { if (b === "a" && S.at > 10) S.pressAt = 0; if (b === "left" || b === "right") S.ping = clamp(S.ping + (b === "left" ? -10 : 10), 0, 300); return; } if (S.cool > 0) return;
  const dir = {left: [-1, 0], right: [1, 0], up: [0, 1], down: [0, -1]}[b];
  if (LISTS[S.page]) { const set_ = S.page === "settings", L = LISTS[S.page].rows, key_ = set_ ? "sec" : "hover"; if (b === "b") { if (set_) { S.hover = LISTS[S.from].at; open(S.from, 1); } return; } if (S.at < 20) return;
    if (dir && dir[1]) { S.since[S[key_]] = 0; S[key_] = (S[key_] - dir[1] + L.length) % L.length; S.since[S[key_]] = 0; } if (b === "a" || b === "start") { if (!set_) { if (S.hover === LISTS[S.page].at) { S.sec = 0; open("settings"); } else S.no = 0; } else { open(SECTIONS[S.sec][0]); S.row = live()[0] || null; S.press = 99; S.on = 0; } } return; }
  if (S.at < 16) return; if (S.ask) { const w = S.ask; if (w.t < 10) return; if (dir && dir[0]) w.yes = dir[0] > 0; if (b === "b") S.ask = null; if (b === "a") { S.ask = null; if (w.yes && w.of === "slippi") { SL.st = "out"; SL.why = ""; } else if (w.yes) { ygSet("out"); YG.why = ""; } } return; }
  if (S.about) { if (b === "b" || b === "x") S.about = false; else if (dir && S.row) { const L = live(); S.row = L[(L.indexOf(S.row) + (dir[0] || -dir[1]) + L.length) % L.length]; S.on = 0; } return; }
  if (S.grab) { const r = S.grab; if (b === "a" || b === "start") S.grab = null; else if (b === "b") { set(r, S.was, -1); S.grab = null; } else if (dir) { const by = dir[0] || dir[1], v = clamp(r.v + by, 0, r.n - 1); v === r.v ? S.no = 0 : set(r, v, by); } return; }
  if (b === "b") { if (S.page !== "yougame") return open("settings", 1); if (YG.st !== "in") ygSet("out"); open("recomp", 1); S.row = R.yg; S.press = 99; return; } if (b === "x") { S.about = true; return; }
  if (S.page === "yougame") { if (b === "a" || b === "start") { S.press = 0; if (YG.st === "in") S.ask = {t: 0, yes: false}; else if (YG.st === "out") { YG.why = ""; ygSet("getting"); } else ygSet("out"); } return; }
  if (b === "y" && S.page !== "delay") return; if (b === "y") { S.full = true; S.at = 0; S.leave = 0; S.pressAt = 999; return; }
  if (dir) { const to = toward(S.row, dir); if (to && to !== S.row) { S.row = to; S.on = 0; } return; } if (b !== "a") return; const r = S.row; if (r === R.yg) { S.press = 0; if (YG.st === "in") S.ask = {t: 0, yes: false}; else { YG.why = ""; open("yougame"); S.row = null; ygSet("getting"); } return; } if (r.act) { S.press = 0; if (SL.st === "in") S.ask = {t: 0, yes: false, of: "slippi"}; else { SL.st = "look"; SL.at = 0; } return; } if (r.n === 2) return set(r, 1 - r.v, r.v ? -1 : 1); S.was = r.v; S.grab = r; r.k = 999;
}
function toward(r, [dx, dy]) {
  const L = live(), me = S.boxes[r.id]; if (!me) return L[0]; const mid = (b, k) => (b[2 * k] + b[2 * k + 1]) / 2, a = dx ? 0 : 1, o = 1 - a, s = dx || dy; let best = null, far = null;
  for (const q of L) { const b = S.boxes[q.id]; if (q === r || !b) continue; const along = (mid(b, a) - mid(me, a)) * s, side = max(0, max(b[2 * o], me[2 * o]) - min(b[2 * o + 1], me[2 * o + 1])), off = abs(mid(b, o) - mid(me, o)), beyond = s > 0 ? b[2 * a] - me[2 * a + 1] : me[2 * a] - b[2 * a + 1];
    if (beyond > -.6) { const w = along + side * 3 + off * .3; if (!best || w < best[0]) best = [w, q]; } else if (along < -1 && side < .2) { const w = along + off * .3; if (!far || w < far[0]) far = [w, q]; } }
  return (best || far || [])[1];
}
const DOWN = new Set();
return {
  S, R, YG, SL, press, hold(b, on) { on ? DOWN.add(b) : DOWN.delete(b); },
  start(from) { S.from = from; S.page = from; S.hover = LISTS[from].at; S.sec = 0; S.at = 20; S.back = false; S.full = S.about = false; S.grab = S.ask = null; S.outAt = 99; S.since.fill(999); },
  browser(ok) { if (YG.st !== "code") return; if (ok) { ygSet("in"); } else { ygSet("out"); YG.why = "The code ran out. Press A for a new one."; } },
  tick() {
    T++; S.at++; S.outAt++; S.no++; S.on++; S.press++; S.pressAt++; if (S.cool) S.cool--; YG.at++; if (S.ask) S.ask.t++; for (let k = 0; k < 10; k++) S.since[k]++; for (const r of ROWS) r.k++;
    if (SL.st === "look" && ++SL.at > 60) { SL.st = SL.found === false ? "out" : "in"; SL.why = "No account found. Sign in to Slippi Launcher first."; } if (YG.st === "getting" && YG.at > 70) ygSet("code"); if (S.full) { S.leave = DOWN.has("b") && S.at > 20 ? S.leave + 1 : 0; if (S.leave > 60) { S.full = false; S.at = 20; S.cool = 14; S.leave = 0; } }
  },
  draw() {
    const s = KIT.scenes[M]; if (!s.full) setup(); s.lights[1].c = LIGHT[S.from]; HSD.scene(s); gl.clearColor(0, 0, 25 / 255, 1); gl.clear(gl.COLOR_BUFFER_BIT); KIT.model(M, "MenMainBack_Top", {f: T % 800});
    if (S.full) return trial(); if (S.page === "settings") settingsList(); else if (LISTS[S.page]) outerList(); else { sectionPage(); if (S.about) aboutPage(); if (S.ask) warning(); } if (S.outAt < 20) leaving();
  },
};
})();
