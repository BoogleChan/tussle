// SPDX-License-Identifier: GPL-2.0-or-later
// Rumble's controller with buttons that light, and the plates' block letters: copied from examples/controllers-menu/mockup.js
// (drawn as Melee's MenMainCtlVi is, the right way up). Keep the two the same.
"use strict";
const PARTS = (() => {
const M = "menu", {min, max, sin, cos, round, PI} = Math;
const inks = {}, block = {}, K2 = 4;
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
const refresh = (id, c) => { gl.bindTexture(gl.TEXTURE_2D, HSD.tex[id].t); gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, gl.UNSIGNED_BYTE, c); };
let ready, cv, tex, was; const words = {};
function start() {
  if (ready) return; ready = true; const ts = KIT.scenes[M].models.MenMainConTs_Top;
  letters(imOf("MenMainConSo_Top", 8, 3), block, "STEREO", 90, 0); letters(imOf("MenMainConSo_Top", 8, 2), block, "MONO", 90, 0);
  letters(ts[9].d[0].tex[0].im, block, "MUSIC", 90, 0); letters(ts[1].d[8].tex[0].im, block, "A", 90, 0); letters(ts[1].d[6].tex[0].im, block, "B", 90, 0);
  letters(ts[1].d[2].tex[0].im, block, "PLAY", 110, 0); letters(ts[1].d[1].tex[0].im, block, "FADEOUT", 110, 0); shapes();
}
return {
  controller(col, st) {   // a picture of it, 172 by 112 of the page
    start(); const key = JSON.stringify([col, st.stick, st.c, [...st.lit]]); if (key === was) return tex; was = key;
    if (!cv) { cv = mk(516, 336); tex = HSD.addTex(516, 336, null); } const g = cv.getContext("2d"); g.setTransform(1, 0, 0, 1, 0, 0); g.globalCompositeOperation = "source-over"; g.clearRect(0, 0, 516, 336); g.setTransform(516 / AW, 0, 0, 516 / AW, 0, 0); gamecube(g, col, st); refresh(tex, cv); return tex;
  },
  word(s) { start(); return words[s] = words[s] || (() => { const k = ink(s); return {t: upload(k.c), w: k.c.width / k.c.height}; })(); },   // {t: picture, w: its width for a height of 1}
};
})();
