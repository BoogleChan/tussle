// SPDX-License-Identifier: GPL-2.0-or-later
// Options > Sound with the port's audio settings: Melee's own Sound screen (mnsound.c: MenMainConSo_Top on
// MenMainPanel_Top over MenMainBack_Top, its camera, lights and fog), its two rows untouched, and the port's rows after
// them, made of the same parts; VOICES has the Language screen's bubbles. Numbers are the game's frames and its scene units (camera at z 51, 41.54 degrees).
"use strict";
const MOCKUP = (() => {
const M = "menu", PITCH = 8.1;   // from one row's box to the next (MenMainPanel_Top joints 60 and 65)
let T = 0;
const loop = (t, a, b, l) => t <= b - a ? a + t : l + (t - (b - a)) % (b - l);   // AnimLoopSettings: start, end, loop

// ---- the rows
const pct = v => v + "%", ms = v => v + " MS";
const DEVICES = ["Windows Default", "Speakers (Realtek High Definition Audio)", "Headphones (USB Audio Device)", "Monitor (NVIDIA High Definition Audio)"];
const ROWS = [
  {kind: "channel", v: 0, n: 2, say: () => "Choose between Stereo and Mono sound."},
  {kind: "balance", v: 0, lo: -100, hi: 100, say: () => "Adjust music and sound effect volume balance."},
  {kind: "meter", side: "MASTER", word: "VOLUME", v: 70, lo: 0, hi: 100, show: pct, fill: [204, 78, 78], say: () => "Set the game's volume."},
  {kind: "voices", side: "VOICES", v: 1, n: 2, at: 99, says: 0, say: r => ["Fighters and announcer speak Japanese.", "Fighters and announcer speak English."][r.v]},
  {kind: "plates", side: "OUTPUT", v: 0, n: 3, words: [["AUTO"], ["LOW", "LATENCY"], ["EXCLUSIVE"]], say: r => ["The buffer adapts to this PC.", "The buffer stays at the size you set.", "Only this game can use the sound device."][r.v]},
  {kind: "meter", side: "BUFFER", word: "TIME", v: 20, lo: 10, hi: 100, show: ms, fill: [204, 160, 58], say: () => "For Low Latency. Too small, and sound crackles."},
  {kind: "device", side: "DEVICE", v: 0, n: DEVICES.length, say: () => "Choose where the sound plays."},
  {kind: "plates", side: "REPLAY", v: 0, n: 3, words: [["EVERYTHING"], ["SOUND", "ONLY"], ["MUTED"]], say: r => ["Replays play their music and sounds.", "Replays play their sounds, not the music.", "Replays play no sound."][r.v]},
];
const OPTIONS = ["Turn the Rumble feature on or off.", "Select sound options.", "Adjust screen display.", "Select language display.", "Erase melee records, etc."];
const S = {page: "sound", row: 0, top: 0, from: 0, slide: 99, at: 0, hover: 1, since: [999, 999, 999, 999, 999], cool: 0, old: null, oldAt: 0};
ROWS.forEach(r => { r.knob = 3; r.knobEnd = 3; r.pill = 99; r.flash = 99; r.spin = 0; });

// ---- pictures made from the disc's own letters. BLOCK: the plates' lettering (STEREO, MONO, MUSIC, SAMPLE, PLAY, BACK);
// GLOW: the side words' (CHANNEL, NAME, NEXT SCREEN). What the disc has no letter for is made here, and listed in the notes.
const pic = {}, block = {}, glow = {}, K2 = 4;   // K2: made at four times the disc's size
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
  make("V", 18, g => poly(g, [0, 0], [5.4, 0], [9, 11], [12.6, 0], [18, 0], [12, 16], [6, 16]));
  make("W", 25, g => { poly(g, [0, 0], [5, 0], [7.5, 10.5], [10.4, 0], [14.6, 0], [17.5, 10.5], [20, 0], [25, 0], [20.4, 16], [15.2, 16], [12.5, 6.8], [9.8, 16], [4.6, 16]); });
  make("X", 18, g => { poly(g, [0, 0], [6, 0], [18, 16], [12, 16]); poly(g, [12, 0], [18, 0], [6, 16], [0, 16]); });
  make("H", 16, g => { box(g, 0, 0, V, 16); box(g, 11, 0, V, 16); box(g, 0, 6.2, 16, H); });
  make("G", 16, g => { box(g, 0, 0, V, 16, [2, 0, 0, 2]); box(g, 1, 0, 15, H, [2, 2, 0, 0]); box(g, 1, 12.4, 15, H, [0, 0, 2, 2]); box(g, 11, 7, V, 9, [0, 0, 2, 0]); box(g, 8.4, 7, 7.6, 3.2); });
  make("1", 9, g => { box(g, 4, 0, V, 16); poly(g, [0, 3.6], [4, 0], [4, 3.6]); });
  const ring = (g, x) => { box(g, 0, 0, V, 16, [2, 0, 0, 2]); box(g, 11, 0, V, 16, [0, 2, 2, 0]); box(g, 1, 0, 14, H); box(g, 1, 12.4, 14, H); if (x) box(g, 1, 6.2, 14, H); };
  make("8", 16, g => ring(g, 1));
  make("0", 16, g => ring(g));
  make("2", 16, g => { box(g, 0, 0, 16, H, [1, 2, 0, 0]); box(g, 11, 0, V, 9.8, [0, 2, 2, 0]); box(g, 0, 6.2, 16, H, [2, 0, 2, 0]); box(g, 0, 6.2, V, 9.8, [2, 0, 0, 0]); box(g, 0, 12.4, 16, H); });
  make("5", 16, g => { box(g, 0, 0, 16, H); box(g, 0, 0, V, 9.8); box(g, 0, 6.2, 16, H, [0, 2, 0, 0]); box(g, 11, 6.2, V, 9.8, [0, 2, 2, 0]); box(g, 0, 12.4, 16, H, [0, 0, 2, 1]); });
  make("3", 16, g => { box(g, 0, 0, 16, H, [1, 2, 0, 0]); box(g, 11, 0, V, 16, [0, 2, 2, 0]); box(g, 3, 6.2, 12, H); box(g, 0, 12.4, 16, H, [0, 0, 2, 1]); });
  make("4", 16, g => { box(g, 0, 0, V, 9.8); box(g, 10, 0, V, 16); box(g, 0, 7.6, 16, H); });
  make("6", 16, g => { box(g, 0, 0, V, 16, [2, 0, 0, 2]); box(g, 1, 0, 14, H); box(g, 1, 6.2, 15, H, [0, 2, 0, 0]); box(g, 11, 6.2, V, 9.8, [0, 2, 2, 0]); box(g, 1, 12.4, 14, H); });
  make("9", 16, g => { box(g, 11, 0, V, 16, [0, 2, 2, 0]); box(g, 1, 12.4, 14, H); box(g, 0, 6.2, 15, H, [0, 0, 0, 2]); box(g, 0, 0, V, 9.8, [2, 0, 0, 2]); box(g, 1, 0, 14, H); });
  make("7", 15, g => { box(g, 0, 0, 15, H, [0, 1, 0, 0]); poly(g, [10, 3], [15, 3], [9, 16], [4, 16]); });
  make("%", 23, g => { for (const [x, y] of [[0, 0], [13, 7]]) { box(g, x, y, 10, 9, 1.6); g.globalCompositeOperation = "destination-out"; box(g, x + 3.4, y + 2.8, 3.2, 3.4); g.globalCompositeOperation = "source-over"; } poly(g, [15.5, 0], [19.5, 0], [7.5, 16], [3.5, 16]); });
}
function word(s) {   // a word in block letters: {tex, w: its width at the disc's 16-pixel height}
  if (pic[s]) return pic[s];
  const gap = 2.6, list = [...s].map(c => c === " " ? null : block[c]), wide = c => c ? c.width * 16 / c.height : 7, w = list.reduce((t, c) => t + wide(c) + gap, -gap);
  const c = mk(Math.ceil((w + 4) * K2), 20 * K2), g = c.getContext("2d"); g.imageSmoothingQuality = "high"; let x = 2;
  for (const l of list) { if (l) g.drawImage(l, x * K2, 2 * K2, wide(l) * K2, 16 * K2); x += wide(l) + gap; }
  return pic[s] = {tex: upload(c), w: w + 4};
}
function side(s) {   // a side word on CHANNEL's 104 by 16, its letters 15 pixels apart as there
  if (pic["|" + s]) return pic["|" + s];
  const c = mk(104 * K2, 16 * K2), g = c.getContext("2d"), x0 = 52 - (s.length - 1) * 7.6; g.globalCompositeOperation = "lighten";
  [...s].forEach((ch, i) => { const l = glow[ch]; if (l) g.drawImage(l, (x0 + i * 15.2 - l.width / 2) * K2, 0, l.width * K2, 16 * K2); });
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
  // P is R without its leg; Y is V on the stem of T
  const cut = (src, fn) => { const c = mk(src.width, src.height), g = c.getContext("2d"); fn(g, c); return c; };
  glow.P = cut(glow.R, (g, c) => { g.drawImage(glow.R, 0, 0); g.globalCompositeOperation = "destination-out"; const q = g.createLinearGradient(c.width * .42, 0, c.width * .6, 0); q.addColorStop(0, "#0000"); q.addColorStop(1, "#000"); g.fillStyle = q; g.fillRect(0, 9, c.width, 7); });
  glow.Y = cut(glow.V, (g, c) => { g.save(); g.beginPath(); g.rect(0, 0, c.width, 8.6); g.clip(); g.drawImage(glow.V, 0, 0, c.width, 13); g.restore(); g.save(); g.beginPath(); g.rect(0, 8, c.width, 8); g.clip(); g.globalCompositeOperation = "lighten"; g.drawImage(glow.T, (c.width - glow.T.width) / 2, 0); g.restore(); });
}

// ---- parts made of the screen's own
const models = {};
const quad = (d, list, o) => {   // a draw of the screen's with other rectangles: [x0, y0, x1, y1, u0, v0, u1, v1], y up
  const pos = [], uv = [], tri = [];
  list.forEach(([x0, y0, x1, y1, u0, v0, u1, v1], i) => { pos.push(x0, y0, 0, x0, y1, 0, x1, y0, 0, x1, y1, 0); uv.push(u0, v1, u0, v0, u1, v1, u1, v0); const k = 4 * i; tri.push(k, k + 1, k + 2, k + 2, k + 1, k + 3); });
  const t = Object.assign({}, d.tex[0], o && o.tex !== undefined ? {im: o.tex, ws: 0, wt: 0, rs: 1, rt: 1} : {});
  return Object.assign({}, d, {tex: [t], mesh: [{fl: 0, pos, uv0: uv, tri}]}, o && o.dif ? {dif: o.dif} : {});
};
const joint = (p, t, d, o) => Object.assign({p, fl: 8, r: [0, 0, 0], s: [1, 1, 1], t, d: d || []}, o);
const words = (d, s, x, y, h, max, right) => { const w = word(s); let W = w.w * h / 16; if (W > max) W = max; const x0 = right ? x - W : x; return quad(d, [[x0, y - h * .625, x0 + W, y + h * .625, 0, 0, 1, 1]], {tex: w.tex}); };
// One value from nothing to full, in the balance's own style: its plate with a single horn, at the full end, which holds
// the value and the arrows; the filled part and the rest are two closed plates with a gap, as the balance's two sides are;
// the ruler climbs towards full. Drawn on the real balance's pixels (a 1860 by 580 picture of its row).
const MX0 = 62, MX1 = 1335, MW = 1860, MH = 580, MU = .01343, mx = p => -11 + p * MU, my = p => 7.83 - p * MU;
function round(g, pts) {   // a closed line through [x, y, corner radius]
  const n = pts.length, a = pts[n - 1], b = pts[0]; g.beginPath(); g.moveTo((a[0] + b[0]) / 2, (a[1] + b[1]) / 2);
  pts.forEach((p, i) => { const q = pts[(i + 1) % n]; g.arcTo(p[0], p[1], q[0], q[1], p[2] || 0); }); g.closePath();
}
function meter(r) {
  const key = "meter" + r.side + r.v; if (pic[key]) return pic[key];
  const S = .75, c = mk(MW * S, MH * S), g = c.getContext("2d"), f = (r.v - r.lo) / (r.hi - r.lo), x = MX0 + 10 + (MX1 - MX0 - 10) * f, low = y => MX0 + 12 * (y - 272) / 238; g.scale(S, S);
  const plate = (pts, fill) => { round(g, pts); g.fillStyle = fill; g.fill(); g.lineWidth = 7; g.lineJoin = "round"; g.strokeStyle = "rgb(152,152,158)"; g.stroke(); };
  // the ruler
  const T0 = 142, T1 = 72, B = 203, top = q => T0 + (T1 - T0) * (q - 60) / 1300; g.beginPath(); g.moveTo(60, B); g.lineTo(48, top(60) + 14); g.lineTo(62, top(62)); g.lineTo(1364, top(1364)); g.lineTo(1376, top(1364) + 26); g.lineTo(1340, B); g.closePath(); g.fillStyle = "rgba(104,104,108,.72)"; g.fill();
  const n = Math.round((r.hi - r.lo) / 10); g.fillStyle = "rgb(128,128,130)";
  for (let k = 0; k <= n; k++) { const q = MX0 + 16 + (MX1 - MX0 - 22) * k / n, end = k === 0 || k === n, h = (B - top(q)) * (end ? .74 : .5); g.beginPath(); g.roundRect(q - 6, B - h, 12, h, [6, 6, 0, 0]); g.fill(); }
  // what is left, with the horn; then the filled part
  const a = f > 0 ? x + 8 : 0, dark = g.createLinearGradient(MX0, 0, 1822, 0); dark.addColorStop(0, "rgb(44,44,50)"); dark.addColorStop(.72, "rgb(26,26,30)"); dark.addColorStop(1, "rgb(2,2,4)");
  plate([...(f > 0 ? [[a, 508], [a, 275]] : [[low(508), 508, 34], [low(275), 275, 34]]), [Math.max(1356, a + 1), 275, 46], [1456, 55, 44], [1822, 55, 44], [1800, 535, 46], [1668, 535, 8], [1612, 508, 8]], dark);
  if (f > 0) { const w = g.createLinearGradient(MX0, 0, x, 0), [R, G, Q] = r.fill, k = (t, u) => w.addColorStop(t, `rgb(${R * u},${G * u},${Q * u})`); k(0, .1); k(.45, .5); k(1, 1); const q = Math.min(34, (x - MX0) / 3); plate([[x - 8, 508], [low(508), 508, q], [low(275), 275, q], [x - 8, 275]], w); }
  return pic[key] = HSD.addTex(c.width, c.height, new Uint8Array(g.getImageData(0, 0, c.width, c.height).data.buffer));
}
function drawMeter(r, y) {
  const x0 = mx(0), x1 = mx(MW), y0 = my(0) + y, y1 = my(MH) + y, z = 17, so = KIT.scenes[M].models.MenMainConSo_Top, ink = so[7].d[2];
  HSD.quads(meter(r), [x0, y0, z, 0, 0, x1, y0, z, 1, 0, x1, y1, z, 1, 1, x0, y0, z, 0, 0, x1, y1, z, 1, 1, x0, y1, z, 0, 1], [1, 1, 1, 1], {rgb: 1});
  HSD.draw([joint(-1, [1.55, y + 6, 17.3], [words(ink, r.word, -11.24, -3.9, 1.067, 6), words(ink, r.show(r.v), 11.3, -3.9, 1.067, 4.15, 1)])], {f: 0});
  const D = models.arrows = models.arrows || device(), cx = mx(1636), cy = my(190) + y, stop = [.3, .75, .75, 1];
  HSD.draw(D.left, {f: 0, t: [cx - 1.15, cy, 17.2], s: [.95, .95, 1], tint: r.v > r.lo ? flash(r, -1) : stop});
  HSD.draw(D.right, {f: 0, t: [cx + 1.15, cy, 17.2], s: [.95, .95, 1], tint: r.v < r.hi ? flash(r, 1) : stop});
}
const PW = 7.7, PG = .5, PX0 = -10.5, U = 182 / 10.2;   // a plate's width and the gap, in the row's 24.1 units
function plates(r) {   // the channel's left plate three times, its long arm shortened; its dial and squares with it
  const so = KIT.scenes[M].models.MenMainConSo_Top, d = so[8].d[1], ink = so[8].d[3], sq = so[10];
  return r.words.map(list => {
    const cutA = 134, cutB = 172, b = (182 - cutB) / U, a = PW - b;   // cut where the arm's lower edge is level; what is left is 5% narrower
    const h = list.length > 1 ? .66 : .92, ys = list.length > 1 ? [2.5, 1.5] : [1.8];
    return [joint(-1, [0, 0, 0], [quad(d, [[0, -3.3, a, 3.3, 0, 0, cutA / 182, 1], [PW - b, -3.3, PW, 3.3, cutB / 182, 0, 1, 1]]),
      ...list.map((s, i) => words(ink, s, .95, ys[i], h, PW - 1.75))]),
      Object.assign({}, sq, {p: 0, t: [2.6 * a * U / cutA, -1.05, .05]})];
  });
}
function device() {   // the switch's pill, wide, with an arrow at both ends, and Sound Test's speaker
  const so = KIT.scenes[M].models.MenMainConSo_Top, d = so[11].d[0], tri = so[13].d[0], ts = KIT.scenes[M].models.MenMainConTs_Top, g = d.mesh[0], X = 9.1, P = Object.assign({}, g, {pos: g.pos.map((v, i) => i % 3 ? v : v + Math.sign(v) * (X - 5.76))}); delete P.id;
  const spk = quad(so[8].d[3], [[-1.9, -1.9, 1.9, 1.9, 0, 0, 1, 1]], {tex: ts[13].d[0].tex[0].im, dif: [203, 203, 212]});
  return {pill: [joint(-1, [0, 0, 0], [Object.assign({}, d, {mesh: [P]})])], left: [joint(-1, [0, 0, 0], [tri])], right: [joint(-1, [0, 0, 0], [tri], {r: [0, 0, Math.PI]})], speaker: [joint(-1, [0, 0, 0], [spk])], X};
}
// VOICES: the Language screen's two speech bubbles (MenMainConLa_Top joint 1), each beside its own name instead of over it so
// they keep their shapes in the row's height. Its frame 0 has English lit, frame 1 Japanese (lang_jobj_frames).
function split(d, m) {   // a side's outline picture cut along the gap between the name's box and the bubble; m: 1 Japanese's, -1 English's, its mirror
  const g = d.mesh[0], pts = i => [...g.pos.slice(3 * i, 3 * i + 3), g.uv0[2 * i], g.uv0[2 * i + 1]], level = p => -2 - p[1], slope = p => .957 * (m * p[0] + 9.01) - 2 - p[1];
  const clip = (q, f) => q.flatMap((p, i) => { const n = q[(i + 1) % q.length], a = f(p), b = f(n), out = a >= 0 ? [p] : []; if (a >= 0 !== b >= 0) out.push(p.map((v, k) => v + (n[k] - v) * a / (a - b))); return out; });
  const box = [], bubble = []; for (let i = 0; i < g.tri.length; i += 3) { const t = g.tri.slice(i, i + 3).map(pts), under = clip(t, level); box.push(clip(under, slope)); bubble.push(clip(t, p => -level(p)), clip(under, p => -slope(p))); }
  return [box, bubble].map(list => { const o = {fl: 0, pos: [], uv0: [], tri: []}; for (const q of list) { const k = o.pos.length / 3; q.forEach(p => { o.pos.push(p[0], p[1], p[2]); o.uv0.push(p[3], p[4]); }); for (let i = 2; i < q.length; i++) o.tri.push(k, k + i - 1, k + i); } return Object.assign({}, d, {mesh: [o]}); });
}
const BUB = .57, NAME = .62, OPEN0 = 10, OPEN1 = 19;   // sizes; the frames the Language screen's bubbles open over
function bubbles() {
  const j = KIT.scenes[M].models.MenMainConLa_Top[1], d = j.d, [jp, jb] = split(d[0], 1), [up, ub] = split(d[1], -1), one = l => [joint(-1, [0, 0, 0], l)];
  return {open: j.an.tr[0].k, side: [
    {bubble: one([jb, d[2], d[3]]), name: one([jp, d[4]]), bx: -6.9, nx: -7, x: -7.45, n: -1.5},
    {bubble: one([ub, d[6], d[7], d[8]]), name: one([up, d[5]]), bx: 6.9, nx: 7, x: 10.55, n: 4.6}]};
}
function drawBubbles(r, i, y, z) {   // the one chosen opens as they do when that screen opens
  const B = models[i], f = r.v ? 0 : 1;
  B.side.forEach((b, k) => {
    const o = k === r.v && r.at < OPEN1 - OPEN0 ? Math.max(.00001, HSD.ev(B.open, OPEN0 + r.at)) : 1;
    HSD.draw(b.bubble, {f, t: [b.x - b.bx * BUB * o, 4 + y - .71 * BUB, z], s: [BUB * o, BUB, 1]});
    HSD.draw(b.name, {f, t: [b.n - b.nx * NAME, 4 + y + 4.07 * NAME, z], s: [NAME, NAME, 1]});
  });
}
const speak = r => { if (typeof VOICES === "undefined") return; if (S.voice) S.voice.pause(); S.voice = new Audio(VOICES[(r.says++ >> 1) % VOICES.length][r.v]); S.voice.play().catch(() => {}); };
function setup() {
  const s = KIT.scenes[M]; s.full = true;
  s.lights.forEach(l => { if ((l.fl & 3) === 2) l.k = .000337; });
  s.lights[1].c = [0xF0, 0xC8, 0x5A, 255];   // Options' colour (mn_804D4B5C)
  makePictures();
  ROWS.forEach((r, i) => { if (r.kind === "plates") models[i] = plates(r); if (r.kind === "device") models[i] = device(); if (r.kind === "voices") models[i] = bubbles(); });
  HSD.scene(KIT.camera);
}

// ---- text, as HSD_SisLib lays it at z 17: x, y in units, k units a pixel
function text(s, x, y, w, o) {
  o = o || {}; const sc = [o.sc || .7, o.sc || .7], u = .0521, z = o.z || 17, fit = SIS.width(s, {sc}) > w / u ? 1 : 0, a = [];
  for (const [x0, y0, x1, y1, u0, v0, u1, v1] of SIS.quads(s, {x: 0, y: 0, bw: w / u, al: 1, fit, sc})) { const X = q => x + q * u - (fit ? .06 : 0), Y = q => y - q * u, A = [X(x0), Y(y0), z, u0, v0], B = [X(x1), Y(y0), z, u1, v0], C = [X(x1), Y(y1), z, u1, v1], D = [X(x0), Y(y1), z, u0, v1]; a.push(...A, ...B, ...C, ...A, ...C, ...D); }
  HSD.quads(FONT, a, o.col || [.75, .75, .75, 1]);
}
const say = s => text(s, -9.5, -9.1, 19);

// ---- drawing
const SKIP = [60, 65, 71, 76], boxes = m => { const k = new Set(); KIT.scenes[M].models.MenMainPanel_Top.forEach((j, i) => { if (m ? !m.includes(i) : SKIP.includes(i)) j.d.forEach((_, d) => k.add(i + "," + d)); }); return k; };
let noBoxes, only = {};
const panel = (f, o) => KIT.model(M, "MenMainPanel_Top", Object.assign({f: 0, jf: {4: T % 800, 41: f}}, o));
function rowBox(i, s, f, side0) {   // a row's outline and its side word, at slot s
  if (side0) { const j = i ? 65 : 60; panel(f, {hd: only[j] = only[j] || boxes([j, i ? 76 : 71])}); return; }   // while the page opens or closes: the game's own two
  const w = i === 1 ? 76 : 71, at = i === 1 ? -4.1 : 4.0;
  panel(f, {hd: only[60] = only.b || (only.b = boxes([60])), jt: {59: [0, -PITCH * s, 0]}});
  panel(f, {hd: only["w" + w] = only["w" + w] || boxes([w]), jt: {59: [0, 4 - PITCH * s - at, 0]}, im: i > 1 ? {71: side(ROWS[i].side)} : undefined});
}
function rowBody(i, s) {
  const r = ROWS[i], y = -PITCH * s, on = i === S.row, z = 17.2, hide = new Set([14]);
  if (r.kind === "channel") {
    hide.add(1);
    KIT.model(M, "MenMainConSo_Top", {f: 0, t: [0, y, 0], hide, df: {"9,0": r.v, "10,0": r.v, "10,1": r.v}, jf: {8: r.v, 9: r.v ? r.spin : r.hold || 0, 10: r.v ? r.hold || 0 : r.spin, 11: Math.min(r.v ? 5 : 15, (r.v ? 0 : 10) + r.pill)}});
  } else if (r.kind === "voices") drawBubbles(r, i, y, z);
  else if (r.kind === "meter") drawMeter(r, y);
  else if (r.kind === "balance") {
    hide.add(8); hide.add(11);
    const x = -6.2 + 12.4 * (r.v - r.lo) / (r.hi - r.lo), o = {f: 0, t: [0, y + PITCH, 0], hide, jf: {6: r.knob}, jt: {6: [x, null, null]}};
    KIT.model(M, "MenMainConSo_Top", o);
  } else if (r.kind === "plates") {
    models[i].forEach((m, k) => HSD.draw(m, {f: k === r.v ? 0 : 1, t: [PX0 + k * (PW + PG), 4 + y, z], df: {"1,0": k === r.v ? 0 : 1, "1,1": k === r.v ? 0 : 1}, jr: {1: [0, 0, -(k === r.v ? r.spin : 0) / 200 * 2 * Math.PI]}}));
  } else {
    const D = models[i], cx = 4.35, cy = 4 + y;
    HSD.draw(D.speaker, {f: 0, t: [-7.9, cy, z]});
    HSD.draw(D.pill, {f: 0, t: [cx, cy, z], s: [1, 1.35, 1]});
    HSD.draw(D.left, {f: 0, t: [cx - D.X + 1.5, cy, z + .1], s: [.95, .95, 1], tint: flash(r, -1)});
    HSD.draw(D.right, {f: 0, t: [cx + D.X - 1.5, cy, z + .1], s: [.95, .95, 1], tint: flash(r, 1)});
    text(DEVICES[r.v], cx - D.X + 2.7, cy + .83, 2 * D.X - 5.4, {z: 17.3, sc: 1, col: [1, 1, 1, 1]});
  }
}
const flash = (r, d) => { const k = r.way === d && r.flash < 3 ? 1 - r.flash / 3 : 0; return [1, 1 + 1.5 * k, 1 + 1.5 * k, 1]; };   // white, then its red, over 3 frames, as the balance's knob
function rowMark(i, s) {   // MenMainConSo_Top joints 15 (the dark over a row not chosen) and 16 (the gold line round the one that is)
  const on = i === S.row; KIT.model(M, "MenMainConSo_Top", {f: 0, hide: new Set([1, 8, 11, on ? 15 : 16]), jf: {14: T % 30}, jt: {14: [0, on ? -PITCH * s : -PITCH * (s - 1), 0]}});
}
function more(y, up) {   // an arrow over or under the rows: there are more that way
  const so = KIT.scenes[M].models.MenMainConSo_Top, b = .05 * Math.sin(T / 30 * 2 * Math.PI);
  HSD.draw(models.more = models.more || [joint(-1, [0, 0, 0], [so[13].d[0]])], {f: 0, t: [1.55, y + (up ? b : -b), 17.4], s: [.34, .7, 1], jr: {0: [0, 0, up ? -Math.PI / 2 : Math.PI / 2]}, tint: [1, 1.9, .7, 1]});
}
function sound() {
  const t = S.at, f = loop(t, 3400, 3449, 3449), rest = t < 50 ? f : loop(t - 50, 3500, 3599, 3520), sc = Math.min(1, S.slide / 8), top = S.from + (S.top - S.from) * (1 - (1 - sc) * (1 - sc)), moving = S.slide < 8;
  panel(rest, {hd: noBoxes});
  if (t < 20) { rowBox(0, 0, rest, 1); rowBox(1, 1, rest, 1); }
  else {
    if (moving) { const c = gl.canvas, y = v => Math.round(c.height * (1 - v / 480)); gl.enable(gl.SCISSOR_TEST); gl.scissor(0, y(391), c.width, y(86) - y(391)); }
    const seen = ROWS.map((r, i) => [i, i - top]).filter(([, s]) => s > -1 && s < 2);
    for (const [i, s] of seen) t < 50 && !moving && S.top === 0 ? rowBox(i, s, rest, 1) : rowBox(i, s, 3500);
    for (const [i, s] of seen) rowBody(i, s);
    for (const [i, s] of seen) if (i !== S.row) rowMark(i, s);
    for (const [i, s] of seen) if (i === S.row) rowMark(i, s);
    gl.disable(gl.SCISSOR_TEST);
    if (S.top > 0) more(8.12, 1);
    if (S.top < ROWS.length - 2) more(-8.2, 0);
  }
  say(ROWS[S.row].say(ROWS[S.row]));
}
function list(leaving) {   // Options: MenMainConTop_Top's plates (their frame is the number of rows), a MenMainCursor_Top on each
  const t = S.at, m = KIT.scenes[M].models.MenMainConTop_Top, jf = {3: leaving ? 340 + Math.min(19, t) : 360 + Math.min(19, t)};
  for (let k = 4; k < 14; k++) jf[k] = 5;
  jf[14] = loop(leaving ? 60 : Math.min(t, S.since[S.hover]), 1300 + 50 * [0, 1, 2, 4, 5][S.hover], 1349 + 50 * [0, 1, 2, 4, 5][S.hover], 1320 + 50 * [0, 1, 2, 4, 5][S.hover]);
  const o = {f: 0, jf, hide: new Set(leaving ? [14] : [])}, at = HSD.pose(m, o).X; HSD.draw(m, o);
  const cur = KIT.scenes[M].models.MenMainCursor_Top, label = cur[3].d[0].tex[0];
  for (let k = 0; k < 5; k++) {
    const on = k === S.hover, frame = 80 + 2 * [0, 1, 2, 4, 5][k], ti = label.an.tr.filter(q => q.t === 1).map(q => HSD.ev(q.k, frame) | 0)[0], n = S.since[k];
    const hide = new Set(on ? [11] : [11, 9]); if (!on || n > 10) hide.add(9);
    HSD.draw(cur, {f: 0, root: at[4 + k], hide, im: {3: label.tb[ti + ",0"]}, jf: {2: (on ? 50 : 0) + T % 50, 3: on ? 1 : 0, 4: on ? loop(n, 50, 250, 50) : Math.min(49, n), 9: Math.min(10, n)}});
  }
}
function options() { const t = S.at; panel(t < 50 ? 3450 + t : loop(t - 50, 900, 999, 920)); list(false); say(OPTIONS[S.hover]); }

// ---- what the buttons do (mnSound_8024A09C, and the main menu's)
function press(b) {
  if (S.cool > 0) return;
  if (S.page === "options") {
    if (S.at < 20) return;
    if (b === "up" || b === "down") { S.since[S.hover] = 0; S.hover = (S.hover + (b === "up" ? 4 : 1)) % 5; S.since[S.hover] = 0; }
    if ((b === "a" || b === "start") && S.hover === 1) { S.page = "sound"; S.at = 0; S.cool = 5; S.row = S.top = S.from = 0; S.slide = 99; }
    return;
  }
  if (S.at < 20 && b !== "b") return;
  const r = ROWS[S.row], d = b === "left" ? -1 : b === "right" ? 1 : 0;
  if (b === "b") { S.page = "options"; S.at = 0; S.cool = 5; S.hover = 1; S.since.fill(999); return; }
  if (b === "up" || b === "down") {
    const n = ROWS.length, to = (S.row + (b === "up" ? n - 1 : 1)) % n, sc = Math.min(1, S.slide / 8), now = S.from + (S.top - S.from) * (1 - (1 - sc) * (1 - sc));
    S.row = to; const top = Math.max(Math.min(S.top, to), to - 1); if (top !== S.top) { S.from = now; S.top = top; S.slide = 0; }
    return;
  }
  if (!d) return;
  if (r.kind === "channel") { const v = d > 0 ? 1 : 0; if (v !== r.v) { r.hold = r.spin; r.v = v; r.spin = r.hold0 || 0; r.hold0 = r.hold; r.pill = 0; } }
  else if (r.kind === "balance" || r.kind === "meter") { const v = Math.max(r.lo, Math.min(r.hi, r.v + 5 * d)); if (v !== r.v) { r.v = v; r.knob = d < 0 ? 0 : 4; r.knobEnd = d < 0 ? 3 : 7; r.way = d; r.flash = 0; } }
  else if (r.kind === "voices") { const v = d > 0 ? 1 : 0; if (v !== r.v) { r.v = v; r.at = 0; speak(r); } }
  else if (r.kind === "plates") { const v = Math.max(0, Math.min(r.n - 1, r.v + d)); if (v !== r.v) { r.v = v; r.spin = 0; } }
  else { r.v = (r.v + d + r.n) % r.n; r.way = d; r.flash = 0; }
}
return {
  S, ROWS, press,
  tick() {
    T++; S.at++; S.slide++; if (S.cool) S.cool--; for (let k = 0; k < 5; k++) S.since[k]++;
    ROWS.forEach((r, i) => { r.pill++; r.flash++; if (r.at !== undefined) r.at++; if (r.knob < r.knobEnd) r.knob++; if (S.page === "sound" && i === S.row) r.spin = (r.spin + 1) % 200; });
  },
  draw() {
    if (!KIT.scenes[M].full) setup();
    noBoxes = noBoxes || boxes();
    gl.clearColor(0, 0, 25 / 255, 1); gl.clear(gl.COLOR_BUFFER_BIT);
    KIT.model(M, "MenMainBack_Top", {f: T % 800});
    if (S.page === "sound") { sound(); if (S.at < 20 && T !== S.at) list(true); } else options();
  },
};
})();
