// SPDX-License-Identifier: GPL-2.0-or-later
// Options > Video, third look: a list of five sections, and each section one machine whose working parts are its settings.
// Screen: the display itself, swapped when Output changes. Sync: the clockwork and its film of flips. Shape: the picture's
// frame with a control on each side. Picture: a turning ring of objects. Motion: a television with a shutter over its knobs.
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

// ---- the settings. words: what the lamp says. mark: how a choice is drawn on the strip (its name when left out). obj, fx: below
const SIZES = {"73": [[584, 480], [876, 720], [1168, 960], [1460, 1200], [1752, 1440], [2336, 1920]], "43": [[640, 480], [960, 720], [1280, 960], [1600, 1200], [1920, 1440], [2560, 1920]],
  "169": [[960, 540], [1280, 720], [1600, 900], [1920, 1080], [2560, 1440], [3840, 2160]]};
SIZES.all = [...SIZES["43"], ...SIZES["169"]].sort((a, b) => a[1] - b[1] || a[0] - b[0]);
const R = {}, ROWS = [], row = (sec, id, side, o) => { const r = R[id] = Object.assign({id, sec, side, v: 0, k: 999, way: 0}, o); if (r.words) r.n = r.words.length; r.e = r.v; ROWS.push(r); };
const sizes = () => SIZES[["", "73", "43", "169", "all"][R.aspect.v] || (R.wide.v ? "169" : "73")], OFFON = ["OFF", "ON"], at = (...a) => r => a[r.v], one = s => () => s;
row("screen", "output", "OUTPUT", {words: ["MONITOR", "CRT", "MISTER"], say: at("The game on your PC's display.", "A real CRT on this PC. Starts again.", "A CRT on a MiSTer. Starts again.")});
const pc = () => R.output.v === 0, tv = () => R.output.v > 0, crt = () => R.output.v === 1, mist = () => R.output.v === 2;
row("screen", "mister", "MISTER", {words: ["AUTOMATIC", "192.168.1.50"], when: mist, say: at("A looks for a MiSTer. Automatic finds one.", "Found. A looks again.")});
row("screen", "lz4", "COMPRESSION", {words: ["OFF", "LZ4"], when: mist, say: at("Lowest latency, on a wired network.", "For a slow network.")});
row("screen", "lines", "SCAN MODE", {words: ["480I", "240P"], when: tv, say: at("The game's own picture.", "Every other line.")});
row("screen", "tvtype", "TV TYPE", {words: ["GENERIC", "ARCADE", "NTSC"], when: tv, say: at("Fits most televisions.", "For 15 kHz arcade monitors.", "Strict NTSC timing.")});
row("screen", "clock", "PIXEL CLOCK", {words: ["2560", "640"], when: crt, say: at("Closest to 59.94 Hz.", "For a driver without 2560.")});
row("screen", "display", "DISPLAY", {when: () => !crt(), words: ["WINDOW", "BORDERLESS", "EXCLUSIVE"], say: at("Play in a window.", "Fill the screen, as a window.", "Take over the whole screen.")});
row("screen", "window", "WINDOW", {when: () => !crt(), v: 2, n: 6, lamp: r => sizes()[r.v].join(" X "), say: one("Set the window's size.")});
row("sync", "sync", "SYNC", {words: ["OFF", "V-SYNC", "VRR", "FRAME DELAY"], lock: "FRAME DELAY", say: at("The picture may tear.", "No tearing.", "For G-Sync and FreeSync displays.", "No tearing, lowest latency.")});
row("sync", "vrrdelay", "VRR DELAY", {words: OFFON, when: () => pc() && R.sync.v === 2, say: at("The game starts right after each flip.", "The game starts late, just in time.")});
row("sync", "flip", "FLIP TIMING", {v: 0, lo: -20, hi: 10, step: 1, zero: 1, show: v => v ? (v > 0 ? "+" : "-") + (abs(v) / 20).toFixed(2) + " MS" : "AUTO", when: () => pc() && !R.beam.v && (R.sync.v === 3 || R.sync.v === 2 && R.vrrdelay.v === 1), say: one("Tear at the top: go lower. Bottom: higher.")});
row("sync", "reflex", "REFLEX", {when: pc, v: 1, words: ["OFF", "ON", "BOOST"], say: at("For NVIDIA cards.", "Lower latency on NVIDIA cards.", "Also keeps the card at full speed.")});
row("sync", "top", "TOP LINES", {v: 0, lo: 0, hi: 20, step: 1, show: v => "" + v, when: tv, say: one("Lines at the top your TV hides.")});
row("sync", "bottom", "BOTTOM LINES", {v: 0, lo: 0, hi: 20, step: 1, show: v => "" + v, when: tv, say: one("Lines at the bottom your TV hides.")});
row("sync", "wait", "FLIP WAIT", {v: 3, lo: 0, hi: 12, step: 1, show: v => v + (v === 1 ? " LINE" : " LINES"), when: tv, say: one("Raise it if the very bottom tears.")});
row("sync", "budget", "FRAME BUDGET", {v: 1, words: ["95%", "98%", "99%", "99.5%"], when: tv, say: one("Higher: fewer tears, more latency.")});
row("sync", "room", "ROLLBACK", {v: 3, words: ["NONE", "2 FRAMES", "4 FRAMES", "FULL"], when: tv, say: one("Online: time kept for rollbacks.")});
row("sync", "tear", "TEAR TEST", {words: ["PLAY"], say: one("Fills the screen, to tune by eye.")});
row("sync", "load", "LOAD", {tool: 1, words: ["OFF", "2 MS", "4 MS", "6 MS", "8 MS", "12 MS"], say: r => r.v ? "One frame a second is this much late." : "Slows one frame a second, to see where it lands."});
row("shape", "aspect", "ASPECT", {when: () => !crt(), words: ["AUTO", "73:60", "4:3", "16:9", "STRETCH"], say: at("Follows the Widescreen setting.", "The shape Melee was made for.", "An old television's shape.", "A wide screen's shape.", "Fills the window.")});
row("shape", "width", "WIDTH", {v: 100, lo: 80, hi: 120, step: 2, show: v => v + "%", when: tv, say: one("How wide the picture is on the TV.")});
row("shape", "wide", "WIDESCREEN", {words: OFFON, say: one("See more at the sides of the stage.")});
row("shape", "hpos", "H POSITION", {v: 0, lo: -40, hi: 40, step: 1, zero: 1, show: v => v > 0 ? "+" + v : "" + v, when: tv, say: one("Moves the picture left or right.")});
row("shape", "vpos", "V POSITION", {v: 0, lo: -20, hi: 20, step: 1, zero: 1, show: v => v > 0 ? "+" + v : "" + v, when: tv, say: one("Moves the picture up or down.")});
row("picture", "resolution", "RESOLUTION", {words: ["AUTO", "1X", "2X", "3X", "4X", "5X", "6X"], lock: "1X", say: r => r.v === 0 ? "Fits the window." : r.v === 1 ? "The GameCube's own." : "More pixels, for a faster PC."});
row("picture", "aa", "ANTIALIASING", {words: ["OFF", "2X", "4X", "8X"], lock: "OFF", say: one("Smooths jagged edges.")});
row("picture", "textures", "TEXTURES", {v: 2, words: ["1X", "2X", "4X", "8X", "16X"], say: one("Keeps slanted surfaces sharp.")});
row("picture", "shaders", "SHADERS", {v: 2, words: ["ORIGINAL", "UBER", "HYBRID"], say: at("New things can show a moment late.", "For a strong graphics card.", "New things are drawn right away.")});
row("picture", "renderer", "RENDERER", {v: 1, words: ["VULKAN", "D3D 12", "D3D 11"], say: one("Choose what draws the game.")});
row("picture", "deflicker", "DEFLICKER", {v: 1, words: OFFON, say: at("Sharper and harder.", "Smoother and softer.")});
row("motion", "beam", "CRT BEAM", {words: OFFON, lock: "OFF", say: one("Clearer motion, from 120 Hz up.")});
row("motion", "bright", "BRIGHTNESS", {v: 70, lo: 10, hi: 100, step: 5, show: v => v + "%", say: one("Brighter, or clearer motion.")});
row("motion", "gamma", "GAMMA", {v: 24, lo: 18, hi: 28, step: 1, show: v => (v / 10).toFixed(1), say: one("Match your display's gamma.")});
row("motion", "scan", "SCAN", {v: 1, words: ["OFF", "DOWN", "UP", "RIGHT", "LEFT"], say: one("The way the beam moves.")});
row("motion", "start", "SCAN START", {v: 0, lo: 0, hi: 95, step: 5, show: v => v + "%", say: one("Where the beam starts.")});
row("motion", "lcd", "PROTECTION", {v: 1, words: OFFON, say: one("Protects LCDs from ghost images.")});
row("motion", "timing", "BEAM TIMING", {words: ["STRETCH", "LOCK"], say: at("The game keeps its own clock.", "For a display set to N x 59.94 Hz.")});
for (const i of ["output", "top", "wait", "vpos"]) R[i].up = -1;   // these go down for more
const SECTIONS = [["screen", "Screen", "Choose and set up the display."], ["sync", "Sync", "Tearing, latency and timing."], ["shape", "Shape", "The picture's shape and place."], ["picture", "Picture", "How sharp and smooth it looks."], ["motion", "Motion", "Clearer motion on flat panels."]];
const OPTIONS = ["Turn the Rumble feature on or off.", "Select sound options.", "Select video options.", "Select language display.", "Erase melee records, etc."];
// page: "options", "video" (the list of sections) or a section. out: the page being left, and since when
const S = {dark: 999, full: false, about: false, count: null, keep: null, hide: false, page: "video", row: R.output, at: 0, hover: 2, sec: 0, since: [999, 999, 999, 999, 999], cool: 0, out: null, outAt: 99, back: false, box: null, ring: 0, set: 0, setAt: 99, was: {}, boxes: {}, grab: null, from: 0, no: 99, tap: 99, on: 0, run: 0, ran: 0, did: -1};
ROWS.forEach(r => { if (r.sec === "motion" && r.id !== "beam") r.when = () => pc() && R.beam.v === 1; });
const live = sec => ROWS.filter(r => r.sec === (sec || S.row.sec) && (S.full ? r !== R.tear : !r.tool) && (!r.when || r.when())), locked = r => tv() && !!r.lock, val = r => locked(r) ? r.lock : r.lamp ? r.lamp(r) : r.words ? r.words[r.v] : r.show(r.v);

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
const TURNS = new Set(["renderer", "tvtype", "budget", "output"]), took = r => r.id === "output" ? 10 : TURNS.has(r.id) ? 10 : r.lo !== undefined ? 3 : 5, along = r => r.lo !== undefined ? clamp(r.k / 3, 0, 1) : TURNS.has(r.id) && r.id !== "output" ? MO.turn(r.k) : took(r) === 10 ? clamp(r.k / 10, 0, 1) : MO.rise(r.k);   // a value on its way
const out1 = r => r.k < 7 ? MO.push(r.k) : 0;   // a handle just used

// ---- the objects: [part, place, turn, size] around the bay's middle, about 6 wide and 4.6 high
const OBJ = {
  renderer(r) {   // the engine is a block with a name on each side: choosing turns the next one to the front
    const F = r.words.map(w => once("face" + w, () => { const c = mk(256, 256), g = c.getContext("2d"), [a, b] = w.includes(" ") ? w.split(" ") : [w]; g.fillStyle = "#fff"; g.fillRect(0, 0, 256, 256); g.strokeStyle = "#000"; g.lineWidth = 12; g.strokeRect(22, 22, 212, 212); g.lineWidth = 6; g.strokeRect(38, 38, 180, 180); const put = (s, y, h) => { const k = tinted(ink(s).c, "#000"), W = min(164, k.width * h / 80); g.drawImage(k, 128 - W / 2, y - h / 2, W, h); }; if (b) { put(a, 98, 64); put(b, 164, 76); } else put(a, 128, 62); return face(2.9, 2.9, HSD.addTex(256, 256, new Uint8Array(g.getImageData(0, 0, 256, 256).data.buffer))); }));
    const a = -r.e * PI / 2, q = i => [[1.62 * sin(i * PI / 2), 0, 1.62 * cos(i * PI / 2)], [0, i * PI / 2, 0]];
    return {r: [0, a, 0], p: [[bar(3.2, 3.2, 3.2), [0, 0, 0]], ...F.map((f, i) => [f, ...q(i)])]};
  },
  display(r) {   // a monitor with a loose window in it, that grows to its edges; Exclusive bolts it down
    const w = min(1, r.e), b = max(0, r.e - 1), P = [[bar(5.4, .34, .7), [0, 1.75, 0]], [bar(5.4, .34, .7), [0, -1.35, 0]], [bar(.34, 3.44, .7), [-2.6, .2, 0]], [bar(.34, 3.44, .7), [2.6, .2, 0]], [bar(.7, .5, .5), [0, -1.75, 0]], [bar(2.4, .26, 1), [0, -2.05, 0]], [bar(4.9, 2.8, .1, DARK), [0, .2, -.25]]];
    P.push([bar(4.9, 2.8, .22), [lerp(-.5, 0, w), lerp(0, .2, w), lerp(.9, .1, w)], null, [lerp(.52, 1, w), lerp(.52, 1, w), 1]]);
    if (w < .98) P.push([bar(4.9, .5, .2, RED), [lerp(-.5, 0, w), lerp(0, .2, w) + lerp(.52, 1, w) * 1.18, lerp(1, .2, w)], null, [lerp(.52, 1, w), 1 - w, 1]]);
    if (b > .02) for (const x of [-2.05, 2.05]) for (const y of [-.8, 1.2]) P.push([once("bolt", () => round3(a => .34, 0, .3, .06, 6, RED)), [x, y, lerp(2.2, .32, b)], [0, 0, b * 6]]);
    return {r: [0, 0, 0], p: P};
  },
  window(r) {   // a frame pulled bigger by its corner
    const [W, H] = sizes()[min(r.v, sizes().length - 1)], a = W / H, k = lerp(.42, 1, r.e / max(1, r.n - 1)), h = min(3.7, 5 / a) * k, w = h * a, x0 = -2.5, y0 = 1.9, B = (len, horiz) => horiz ? [len, 1, 1] : [1, len, 1];
    const P = [[bar(1, .3, .5), [x0 + w / 2, y0, 0], null, B(w, 1)], [bar(1, .3, .5), [x0 + w / 2, y0 - h, 0], null, B(w, 1)], [bar(.3, 1, .5), [x0, y0 - h / 2, 0], null, B(h)], [bar(.3, 1, .5), [x0 + w, y0 - h / 2, 0], null, B(h)], [bar(1, 1, .1, DARK), [x0 + w / 2, y0 - h / 2, -.1], null, [w, h, 1]]];
    const p = .35 * out1(r) * (r.way || 0); P.push([once("pull", () => solid([[-.95, 0], [-.35, .6], [-.35, .24], [.35, .24], [.35, .6], [.95, 0], [.35, -.6], [.35, -.24], [-.35, -.24], [-.35, -.6]], .5, .09, RED)), [x0 + w + p * .7, y0 - h - p * .7, .5], [0, 0, -PI / 4], [.85, .85, 1]]);
    return {r: [0, 0, 0], s: .9, y: .2, p: P};
  },
  sync(r) {   // the game's wheel (big) and the display's: apart, waiting for each other's teeth, following, or held back by a catch
    const gear = (n, R0, dif) => once("gear" + [n, R0, dif], () => round3((a, i) => [R0, R0, R0 - .32, R0 - .32][i % 4], .42, .7, .07, n * 4, dif)), P = [], v = r.v, off = max(0, 1 - r.e), a = MO.mark(T) + floor(T / 200) * 2 * PI;
    const vr = v === 2 ? 1.06 + .07 * MO.cross(T) : 1, rate = v === 0 ? 1.37 : 1;
    P.push([gear(16, 1.65), [-1.05 - .2 * off, .3, 0], [0, 0, -a]]);
    P.push([gear(9, 1, RED), [lerp(1.42, 1.95, off) + (vr - 1) * .9, .3 - lerp(0, .75, off), 0], [0, 0, a * 16 / 9 * rate + PI / 9 + PI / 36], [vr, vr, 1]]);
    const c = clamp(r.e - 2, 0, 1); if (c > .02) P.push([once("catch", () => solid([[-.28, -1.1], [.28, -1.1], [.2, .5], [0, .95], [-.2, .5]], .5, .08)), [-1.05, lerp(-3.4, -1.95, c) + .16 * (a * 16 / 2 / PI % 1 < .25), .1]]);
    return {r: [0, 0, 0], p: P};
  },
  vrrdelay(r) {   // a stopwatch: On, the hand goes most of the way round before the game starts
    const cyc = T % 100 / 100, on = r.e, go = lerp(.04, .72, on), P = [[disc(1.85, 1.5, .7), [0, -.1, 0]], [disc(1.5, 0, .2, DARK), [0, -.1, -.2]], [bar(.5, .5, .5), [0, 2.05, 0]], [bar(.9, .26, .6), [0, 2.4 - (cyc < .06 ? .14 : 0), 0]]];
    for (let i = 0; i < 12; i++) { const a = PI / 2 - i / 12 * 2 * PI, lit = i / 12 >= go && i / 12 < go + .26; P.push([bar(.32, .12, .14, lit ? PALE : [120, 120, 120]), [1.24 * cos(a), -.1 + 1.24 * sin(a), .02], [0, 0, a]]); }
    P.push([once("hand", () => solid([[-.12, -.3], [.12, -.3], [.05, 1.15], [-.05, 1.15]], .16, .03, RED)), [0, -.1, .22], [0, 0, -cyc * 2 * PI]]);
    return {r: [0, 0, 0], p: P};
  },
  flip(r) {   // a lever on a rail with its stops: down is earlier, up is later, a notch at Auto
    const y = r.e > 0 ? r.e / 10 * 1.05 + .55 : .55 + r.e / 20 * 2.1, P = [[bar(.34, 4.2, .4), [-1.1, .15, 0]], [bar(.34, 4.2, .4), [1.1, .15, 0]], [bar(2.6, .34, .6), [0, 2.2, 0]], [bar(2.6, .34, .6), [0, -1.9, 0]], [bar(1.86, 3.8, .1, DARK), [0, .15, -.2]]];
    for (let i = 0; i <= 6; i++) P.push([bar(i === 4 ? .8 : .42, .1, .2, i === 4 ? PALE : null), [i === 4 ? 1.75 : 1.55, -1.55 + i * .525, 0]]);
    P.push([bar(3.3, .5, .9, RED), [0, y, .4]], [disc(.42, 0, 1.1), [0, y, .6]]);
    return {r: [0, 0, 0], p: P};
  },
  reflex(r) {   // a button and its spark: Off, the spark sets out late; Boost turns the crank as well
    const c = T % 100, d = [30, 6, 6][r.v], press = c < 50 ? MO.spark(c) : 0, sp = clamp((c - d) / 14, 0, 1), lit = c >= d && c < d + 30, b = clamp(r.e - 1, 0, 1);
    const P = [[disc(1.35, 1.05, .5), [-1.35, -.3, 0], [0, 0, 0]], [disc(.95, 0, .9, RED), [-1.35, -.3, .3 - .5 * press]]];
    P.push([once("spark", () => solid([[.25, 1.9], [-.95, -.15], [-.15, -.15], [-.5, -1.9], [.95, .45], [.1, .45], [.75, 1.9]], .55, .09)), [1.45, .25, 0], [0, 0, 0], lit ? [MO.bump(c - d), MO.bump(c - d), 1] : [.82, .82, 1], lit ? 1 : .35]);
    if (b > .02) P.push([once("rev", () => round3((a, i) => i % 2 ? 2.45 : 2.2, 2.0, .22, .04, 40, RED)), [1.45, .25, -.5], [0, 0, -2 * MO.mark(T)], [b * .9, b * .9, 1]]);
    return {r: [0, 0, 0], s: lerp(1, .86, b), p: P};
  },
  resolution(r) {   // one slab that breaks into more and smaller blocks
    const n = r.v === 0 ? 4 : r.v + 1, P = [], k = r.k < 5 ? 1 - MO.rise(r.k) : 0, w = 3.7 / n;
    for (let i = 0; i < n; i++) for (let j = 0; j < n; j++) { const x = (i + .5) * w - 1.85, y = (j + .5) * w - 1.7; P.push([bar(1, 1, 1, (i + j) % 2 ? [105, 105, 105] : null), [x * (1 + .3 * k), y * (1 + .3 * k), k * 1.6 * sin(i * 2.1 + j * 3.3)], [0, 0, 0], [w * .93, w * .93, max(.35, w * .7)]]); }
    return {r: [0, 0, 0], p: P};
  },
  aspect(r) {   // a picture frame whose sides slide out, pulled by a handle at each end
    const A = [73 / 60, 73 / 60, 4 / 3, 16 / 9, 2.02], a = lerp(A[floor(r.e)], A[min(4, floor(r.e) + 1)], r.e % 1), h = 2.55, w = h * a, s = clamp(r.e - 3, 0, 1), P = [];
    P.push([bar(1, .36, .6), [0, h / 2, 0], null, [w, 1, 1]], [bar(1, .36, .6), [0, -h / 2, 0], null, [w, 1, 1]], [bar(1, 1, .1, DARK), [0, 0, -.1], null, [w, h, 1]]);
    for (const d of [-1, 1]) P.push([bar(.42, 3.05, .8), [d * w / 2, 0, 0]], [once("grip", () => solid([[0, -.45], [.62, 0], [0, .45]], .5, .08, RED)), [d * (w / 2 + .3 + .3 * out1(r)), 0, 0], [0, 0, d < 0 ? PI : 0], [.72, 1, 1]]);
    return {r: [0, 0, 0], p: P};
  },
  wide(r) {   // two doors that slide apart
    const P = [[bar(5.6, .34, .9), [0, 1.85, 0]], [bar(5.6, .34, .9), [0, -1.65, 0]], [bar(5.2, 3.2, .1, DARK), [0, .1, -.35]]], o = r.e;
    for (const d of [-1, 1]) { const x = d * lerp(.95, 2.15, o); P.push([bar(1, 3.1, .3), [x, .1, 0], null, [lerp(1.85, .85, o), 1, 1]], [bar(.16, .9, .3, RED), [x - d * lerp(.62, .2, o), .1, .25]]); }
    P.push([bar(.1, 3.1, .1, PALE), [0, .1, -.2], null, [max(.01, o * 22), 1, 1]]);
    return {r: [0, 0, 0], p: P};
  },
  aa(r) {   // a stair that wears down to a slope
    const v = r.v, n = [3, 6, 12, 1][v], stair = m => once("stair" + m, () => { const p = [[-2.3, -1.7], [2.3, -1.7]]; if (m === 1) p.push([2.3, 1.9]); else for (let i = m; i > 0; i--) { const x1 = -2.3 + 4.6 * i / m, x0 = -2.3 + 4.6 * (i - 1) / m, y = -1.7 + 3.6 * i / m; p.push([x1, y], [x0, y]); } return solid(p, 1.3, m > 6 ? .03 : .07); });
    return {r: [0, 0, 0], p: [[stair(n), [0, .1 - 1.7 * (1 - MO.rise(r.k)), 0], null, [1, max(.02, MO.rise(r.k)), 1]]]};
  },
  textures(r) {   // a chequered tile, laid back: the finer the filter, the flatter it can lie and still be read
    const k = r.e / 4, a = lerp(-.35, -1.12, k), t = once("tile", () => face(4.3, 4.3, PICS.check)); return {r: [a, 0, 0], p: [[bar(4.7, 4.7, .5), [0, 0, 0]], [t, [0, 0, .27]]], turn: [0, 0, 0], y: .15, s: lerp(.78, .96, k)};
  },
  shaders(r) {   // the cube being made: a side that turns up late, one heavy block, or a plain side that is finished as it turns
    const c = T % 75, P = [[bar(2.9, 2.9, 2.9, r.v === 1 ? null : DARK), [0, 0, 0]]], u = r.v === 1;
    for (let i = 0; i < 4; i++) { const a = i * PI / 2, f = once("pat" + i, () => face(2.9, 2.9, PICS.pat[i])), plain = bar(2.9, 2.9, .14), late = i === floor(T / 75) % 4, q = [1.56 * sin(a), 0, 1.56 * cos(a)];
      if (u) { P.push([f, [1.47 * sin(a), 0, 1.47 * cos(a)], [0, a, 0]]); continue; }
      if (late && r.v === 0 && c < 38) continue;
      const fly = late && r.v === 0 ? (1 - MO.rise(c - 38)) * 1.6 : 0, z = 1.5 + fly; P.push([plain, [z * sin(a), 0, z * cos(a)], [0, a, 0]]); if (!(late && r.v === 2 && c < 30)) P.push([f, [(z + .08) * sin(a), 0, (z + .08) * cos(a)], [0, a, 0]]); }
    if (u) for (const y of [-1.2, 1.2]) P.push([bar(3.35, .5, 3.35, RED), [0, y, 0]]);
    return {r: [0, -(floor(T / 75) % 4 - 1 + MO.turn(c) / MO.turn(10)) * PI / 2, 0], s: .93, p: P};
  },
  beam(r) {   // a picture tube: On, the gun at the back lights and a line runs down its face
    const on = r.e, y = 1.25 - T % 60 / 60 * 2.5, P = [[bar(4.4, 3.5, .5), [0, 0, 1]], [bar(3.8, 2.9, .2, DARK), [0, 0, 1.22]], [once("cone", () => round3(() => 1.1, 0, 1.6, .5, 28)), [0, 0, 0]], [disc(.5, 0, 1.6), [0, 0, -1.2]], [disc(.62, 0, .4, on > .5 ? RED : DARK), [0, 0, -2]]];
    if (on > .3) { for (let i = 1; i < 6; i++) P.push([bar(3.7, .22, .05, [230 - i * 38, 230 - i * 38, 230 - i * 38]), [0, y + i * .24 > 1.3 ? y + i * .24 - 2.6 : y + i * .24, 1.33]]); P.push([bar(3.7, .2, .08, PALE), [0, y, 1.36]]); }
    return {r: [0, 0, 0], p: P};
  },
  bright(r) {   // a sun: its rays grow
    const k = (r.e - r.lo) / (r.hi - r.lo), P = [[disc(1, 0, .8), [0, 0, 0]]]; for (let i = 0; i < 12; i++) { const a = i / 12 * 2 * PI + MO.slow(T), l = lerp(.12, i % 2 ? 1 : 1.35, k); P.push([once("ray", () => solid([[0, -.2], [1, 0], [0, .2]], .36, .05)), [1.12 * cos(a), 1.12 * sin(a), 0], [0, 0, a], [l, lerp(.7, 1.15, k), 1]]); }
    return {r: [0, 0, 0], y: .15, p: P};
  },
  gamma(r) {   // steps from dark to light: the bend of the row is the gamma
    const P = [[bar(5.2, .26, 1.1), [0, -1.75, 0]]]; for (let i = 0; i < 7; i++) { const x = (i + 1) / 7, h = 3.6 * x ** (r.e / 10), c = 40 + 215 * x; P.push([bar(.56, 1, .8, [c, c, c]), [-2.1 + i * .7, -1.6 + h / 2, 0], null, [1, max(.06, h), 1]]); }
    return {r: [0, 0, 0], p: P};
  },
  scan(r) {   // an arrow that swings to the way the beam runs, and moves along it
    if (r.v === 0) return {r: [0, 0, 0], p: [[disc(1.6, 1, .6), [0, 0, 0]], [bar(2.6, .5, .5, RED), [0, 0, 0], [0, 0, PI / 4]]]};
    const A = [0, -PI / 2, PI / 2, 0, PI], w = A[r.v], from = r.from === undefined ? w : r.from, q = MO.turn(r.k), d = ((w - from + 3 * PI) % (2 * PI)) - PI, a = from + d * q, m = .35 * MO.rise(T % 50 / 4);
    return {r: [0, 0, 0], p: [[once("arrow", () => solid([[-1.7, -.5], [.2, -.5], [.2, -1.3], [1.9, 0], [.2, 1.3], [.2, .5], [-1.7, .5]], .7, .11)), [m * cos(a), m * sin(a), 0], [0, 0, a]]]};
  },
  start(r) {   // a dial with a pointer
    const a = PI * 1.25 - r.e / 95 * PI * 1.5, P = [[once("knob", () => round3((q, i) => i % 2 ? 1.36 : 1.28, 0, 1, .1, 48)), [0, -.1, .2]], [bar(.24, .95, .3, RED), [.75 * cos(a), -.1 + .75 * sin(a), .74], [0, 0, a - PI / 2]]];
    for (let i = 0; i <= 10; i++) { const q = PI * 1.25 - i / 10 * PI * 1.5; P.push([bar(.4, .13, .2, i / 10 <= r.e / 95 + .01 ? PALE : DARK), [1.8 * cos(q), -.1 + 1.8 * sin(q), 0], [0, 0, q]]); }
    return {r: [0, 0, 0], p: P};
  },
  lcd(r) {   // a shield in front of the panel: On, it closes over it
    const P = [[bar(4.4, 3, .3), [0, .1, -.5]], [bar(3.9, 2.5, .1, DARK), [0, .1, -.32]]]; P.push([once("shield", () => solid([[0, -1.9], [.95, -1.2], [1.45, -.1], [1.45, 1.35], [.75, 1.45], [0, 1.8], [-.75, 1.45], [-1.45, 1.35], [-1.45, -.1], [-.95, -1.2]], .5, .14)), [lerp(2.4, 0, r.e), .1 - lerp(.6, 0, r.e), .7], [0, 0, 0]]);
    return {r: [0, 0, 0], p: P};
  },
  timing(r) {   // a padlock: open and stretching on its spring, or shut
    const o = 1 - r.e, up = o, shut = r.v ? MO.shiver(r.k - 5) : 0, arc = once("shackle", () => { const p = []; for (let i = 0; i <= 14; i++) { const a = i / 14 * PI; p.push([1.15 * cos(a), 1.15 * sin(a)]); } p.push([-1.15, -1.5], [-.72, -1.5]); for (let i = 14; i >= 0; i--) { const a = i / 14 * PI; p.push([.72 * cos(a), .72 * sin(a)]); } p.push([.72, -.5], [1.15, -.5]); return solid(p, .42, .06); });
    const P = [[arc, [0, .75 + up, 0], [0, 0, 0]], [bar(3.3, 2.4, 1), [0, -.85, 0]], [disc(.36, 0, .2, DARK), [0, -.65, .5]], [bar(.26, .8, .2, DARK), [0, -1.05, .5]]];
    if (o > .05) for (let i = 0; i < 4; i++) P.push([bar(.62, .12, .5, RED), [.93, .42 + i * up / 4, 0], [0, 0, i % 2 ? .35 : -.35]]);
    return {r: [0, 0, 0], y: -.15 + shut, s: .93, p: P};
  },
  // the sections' new parts
  output(r) {   // a plug that goes into one of three sockets: the monitor's, the CRT's, the MiSTer's
    const P = [[bar(2.6, 4.7, .5), [.9, .1, 0]]], y = 1.55 - r.e * 1.45, fr = abs(r.v - r.e) / max(1, abs(r.v - (r.f === undefined ? r.v : r.f))), in3 = abs(2 * fr - 1);
    for (let i = 0; i < 3; i++) { const Y = 1.55 - i * 1.45; P.push([bar(1.7, 1.02, .2, DARK), [.9, Y, .24]]); if (i === 0) P.push([bar(1.1, .62, .1), [.9, Y, .36]]); if (i === 1) P.push([bar(.8, .7, .1), [.9, Y, .36]], [bar(.55, .45, .06, DARK), [.9, Y, .42]]); if (i === 2) P.push([bar(1.2, .3, .1), [.9, Y - .12, .36]], [disc(.13, 0, .1, RED), [1.3, Y + .22, .36]]); }
    const x = lerp(-1.9, -.75, in3); P.push([bar(1.5, .8, .8, RED), [x, y, .5]], [bar(.5, .24, .16), [x + .95, y + .18, .5]], [bar(.5, .24, .16), [x + .95, y - .18, .5]], [bar(1.4, .26, .26, DARK), [x - 1.35, y, .5]]);
    return {r: [0, 0, 0], p: P};
  },
  mister(r) {   // a dish that turns, looking for a MiSTer, and stands still with its red lamp lit when it has one
    const look = r.k < 100, P = [[bar(2.2, .5, 1.4), [0, -1.9, 0]], [bar(.3, 1.5, .3), [0, -1, 0]], [once("dish", () => round3(() => 1.55, .3, .5, .16, 32)), [0, .7, .1]], [disc(.34, 0, .9), [0, .7, .5]], [disc(.24, 0, .3, look ? DARK : RED), [0, .7, 1.05]]];
    if (look) { const q = T % 45 / 45; P.push([once("wave", () => round3(() => 1, .88, .1, .02, 32, RED)), [0, .7, 1 + q * 2], null, [.4 + q * 1.3, .4 + q * 1.3, 1]]); }
    return {r: [0, look ? .8 * MO.cross(r.k) : 0, 0], p: P};
  },
  lz4(r) {   // a press: LZ4 squeezes the block flat
    const h = lerp(2.3, .75, r.e), P = [[bar(4.2, .5, 2), [0, -1.9, 0]], [bar(.36, 4.2, .36), [-1.8, .2, 0]], [bar(.36, 4.2, .36), [1.8, .2, 0]], [bar(4.2, .4, 1.4), [0, 2.3, 0]], [bar(1, 1, 1, [150, 150, 150]), [0, -1.62 + h / 2, 0], null, [lerp(1.7, 2.6, r.e), h, 1.4]]];
    const y = -1.62 + h + .22; P.push([bar(3.2, .42, 1.7, RED), [0, y, 0]], [bar(.5, 1, .5), [0, (y + 2.3) / 2, 0], null, [1, max(.1, 2.3 - y), 1]]);
    return {r: [0, 0, 0], p: P};
  },
  lines(r) {   // a comb of lines: 480i lights the two halves in turn; 240p pulls one half out
    const P = [], f = floor(T / 12) % 2; for (let i = 0; i < 10; i++) { const odd = i % 2, y = 1.95 - i * .43, lit = r.v ? !odd : odd === f; if (odd) P.push([bar(4.2, .3, .5, lit ? null : [70, 62, 40]), [r.e * 3.1, y, -r.e * .3], null, [1 - .82 * r.e, 1, 1]]); else P.push([bar(4.2, .3, .5, lit ? null : [70, 62, 40]), [0, y, 0]]); }
    P.push([bar(.3, 4.7, .8), [-2.25, 0, 0]], [bar(.3, 4.7, .8), [2.25, 0, 0]]); return {r: [0, 0, 0], p: P};
  },
  tvtype(r) {   // the channel knob of a television, clicking round to one of three
    const a = PI * .75 - r.e * PI / 4, P = [[bar(4.2, 4.2, .5), [0, .1, -.2]], [disc(1.75, 0, .2, DARK), [0, -.1, .1]], [once("chan", () => round3((q, i) => i % 2 ? 1.18 : 1.08, 0, .8, .12, 36)), [0, -.1, .5]], [bar(.42, 2, .5, RED), [0, -.1, 1], [0, 0, a - PI / 2]]];
    for (let i = 0; i < 3; i++) { const q = PI * .75 - i * PI / 4; P.push([bar(.34, .34, .2, i === r.v ? PALE : [90, 80, 50]), [1.48 * cos(q), -.1 + 1.48 * sin(q), .22]]); }
    return {r: [0, 0, 0], p: P};
  },
  clock(r) {   // a toothed rack running past a pointer: 2560 fine teeth, or 640 coarse ones
    const n = r.v ? 4 : 11, w = 5 / n, P = [[bar(5.2, .7, .9), [0, -1.1, 0]], [bar(5.2, .3, .9), [0, 1.9, 0]]], o = T / (r.v ? 24 : 60) % 1; for (let i = 0; i < n; i++) { const x = -2.5 + ((i + o) % n) * w; P.push([bar(1, 1.5, .7), [x + w / 2, -.1, 0], null, [w * .55, 1, 1]]); }
    P.push([once("point", () => solid([[-.4, .7], [0, -.5], [.4, .7]], .5, .06, RED)), [0, 1.35 - .14 * (o < .5), .2]]); return {r: [0, 0, 0], p: P};
  },
  top(r) { return shade(r, 1); }, bottom(r) { return shade(r, -1); },
  wait(r) {   // a gate with a counterweight: the flip is held that many lines
    const k = r.e / 12, P = [[bar(.4, 4.4, .6), [-2, .1, 0]], [bar(5, .4, .9), [0, -2, 0]]]; for (let i = 0; i <= 12; i++) P.push([bar(.26, .08, .2, i <= r.e ? PALE : DARK), [-1.62, 1.9 - i * .28, .2]]);
    P.push([bar(3.7, .3, .4, RED), [.2, 1.9 - k * 3.36, .3]], [disc(.32, .1, .7), [-2, 1.9 - k * 3.36, .3]], [bar(.7, .9, .7), [1.6, 1.9 - k * 3.36 - .5, .3]]); return {r: [0, 0, 0], p: P};
  },
  budget(r) {   // a balance: more weight on the safe side as the share goes up
    const a = lerp(-.3, .24, r.e / 3), P = [[once("stand", () => solid([[-1, -2.1], [1, -2.1], [.2, .7], [-.2, .7]], .7, .1)), [0, 0, 0]], [bar(5, .28, .4), [0, .85, .2], [0, 0, -a]], [disc(.3, 0, .8, RED), [0, .85, .2]]];
    for (const d of [-1, 1]) { const x = d * 2.2 * cos(a), y = .85 - d * 2.2 * sin(a); P.push([bar(.1, 1.1, .1), [x, y - .55, .2]], [disc(.8, 0, .24), [x, y - 1.15, .2], [PI / 2, 0, 0]]); for (let i = 0; i < (d > 0 ? r.v + 1 : 1); i++) P.push([bar(.8, .34, .7, d > 0 ? RED : DARK), [x, y - .88 + i * .36, .2]]); }
    return {r: [0, 0, 0], p: P};
  },
  room(r) {   // a wheel wound back with its spring: the room kept to wind back in
    const n = [0, 2, 4, 7][r.v], q = T % 100, w = q < 50 ? MO.turn(q) : 1 - MO.rise(q - 50), back = w * n / 8 * 2 * PI, P = [[once("reel", () => round3((a, i) => i % 4 < 2 ? 1.5 : 1.28, .3, .5, .08, 32)), [0, 0, 0], [0, 0, back - T * 0]], [disc(.42, 0, 1, RED), [0, 0, 0]]];
    for (let i = 0; i < 8; i++) { const a = PI / 2 + i / 8 * 2 * PI; P.push([bar(.42, .3, .3, i > 0 && i <= n ? RED : i ? DARK : PALE), [2.05 * cos(a), 2.05 * sin(a), 0], [0, 0, a]]); } P.push([bar(.24, 1, .2, PALE), [-.85 * sin(back), .85 * cos(back), .35], [0, 0, back]]);
    return {r: [0, 0, 0], p: P};
  },
  load(r) {   // a weight set down on a plate: heavier, bigger, and the plate gives
    const k = lerp(.55, 1, r.e / 5), sink = -.12 * r.e + .3 * out1(r), w = [once("weight", () => solid([[-1.5, -1.1], [1.5, -1.1], [1, 1.1], [-1, 1.1]], 1.6, .14)), [0, sink - .55 + 1.1 * k, 0], null, [k, k, k]];
    return {r: [0, 0, 0], p: [w, [once("eye", () => round3(() => .62, .36, .35, .06, 24)), [0, sink - .55 + 2.45 * k, 0], null, [k, k, k]], [bar(3.6, .3, 1.8, RED), [0, sink - .75, 0]], [bar(.7, 1.1, .7, DARK), [0, -1.5, 0]], [bar(4.4, .3, 2), [0, -2.05, 0]]]};
  },
  tear(r) {   // a film strip cut across: Off joined, On its halves slide apart and back
    const x = r.e * .45 * MO.cross(T), P = []; for (const d of [1, -1]) { P.push([bar(3.6, 1.95, .3), [d * x, d * 1.02 + .1, 0]], [bar(2.4, 1.45, .1, DARK), [d * x, d * 1.02 + .1, .16]]); for (const s of [-1, 1]) for (let i = 0; i < 3; i++) P.push([bar(.3, .3, .1, DARK), [d * x + s * 1.48, d * 1.02 + .1 + (i - 1) * .58, .16]]); }
    if (r.e > .3) P.push([bar(4.8, .1, .5, RED), [0, .1, .1]]); return {r: [0, 0, 0], p: P};
  },
  width(r) {   // the television's picture pulled wide or narrow by its two sides
    const w = lerp(2.4, 4.4, (r.e - 80) / 40), P = [[bar(5.6, .3, .8), [0, -1.7, -.2]], [bar(1, 2.6, .5), [0, 0, 0], null, [w, 1, 1]], [bar(1, 2.1, .1, DARK), [0, 0, .25], null, [w - .5, 1, 1]]]; for (const d of [-1, 1]) P.push([once("grip", () => solid([[0, -.45], [.62, 0], [0, .45]], .5, .08, RED)), [d * (w / 2 + .22 + .3 * out1(r)), 0, .2], [0, 0, d < 0 ? PI : 0], [1, 1.5, 1]]);
    return {r: [0, 0, 0], p: P};
  },
  hpos(r) { return wheel(r, 0); }, vpos(r) { return wheel(r, 1); },
  deflicker(r) {   // Melee's own cube
    return {r: [-.610865, -.61084 + MO.cube(T), 0], p: [[made.df0, [0, 0, 0], [MO.tumble(T), 0, 0]], [made.df1, [0, 0, 0], [MO.tumble(T), 0, 0]]]};
  },
};
const POSE = {
  display: [.12, .46, 0], lz4: [.26, -.55, 0], tvtype: [-.14, .34, 0], clock: [.34, -.24, 0], output: [.08, -.3, 0],
  vrrdelay: [-.12, .3, .16], flip: [.14, -.6, 0], reflex: [.42, .2, 0], wait: [.1, .5, 0], room: [-.2, -.42, 0], load: [.3, .62, 0], tear: [.06, -.24, -.17],
  wide: [.16, -.38, 0], hpos: [.32, .26, 0],
  resolution: [-.34, -.6, 0], aa: [.2, .68, 0], shaders: [.44, -.34, 0], renderer: [.2, .4, 0],
  beam: [.16, -.78, 0], gamma: [.24, .5, 0], start: [-.38, .16, 0], lcd: [.06, -.5, 0], timing: [.1, .36, -.13],
};
for (const id in POSE) { const make = OBJ[id], [tip, turn, lean] = POSE[id]; OBJ[id] = r => { const O = make(r); O.turn = [0, O.r[1] + turn, 0]; O.yaw = turn; O.r = [tip, 0, lean]; O.lit = id === "start" || id === "room" ? 1 : 1 + .42 * min(1, Math.hypot(tip, turn) / .5); return O; }; }   // turned first, then tipped, so its uprights stay upright
function shade(r, d) {   // a blind drawn over the edge of the picture, one slat for each few lines
  const n = r.e / 20 * 5, P = [[bar(4.8, .36, .7), [0, d * 2, 0]], [bar(.3, 4, .5), [-2.3, 0, 0]], [bar(.3, 4, .5), [2.3, 0, 0]], [bar(4.4, 3.8, .1, DARK), [0, 0, -.2]]];
  for (let i = 0; i < 5; i++) { const k = clamp(n - i, 0, 1); if (k > .02) P.push([bar(4.2, .5, .22, RED), [0, d * (1.55 - i * .56 * 1 + .28 * (1 - k)), .1], [d * (1 - k) * 1.1, 0, 0], [1, k, 1]]); }
  P.push([disc(.2, 0, .5), [1.2, d * (1.6 - n * .56) - d * .5, .4]]); return {r: [0, 0, 0], p: P};
}
function wheel(r, up) {   // a television's thumb wheel, half sunk in its slot
  const a = r.e / (up ? 20 : 40) * 2.4, P = [], n = 22; for (let i = 0; i < n; i++) { const q = i / n * 2 * PI + a, c = cos(q); if (c < -.1) continue; const s = sin(q) * 1.9, z = c * 1.1 - .4; P.push([up ? bar(1.5, .36, .3, i === 0 ? RED : null) : bar(.36, 1.5, .3, i === 0 ? RED : null), up ? [0, -s, z] : [s, 0, z], up ? [q, 0, 0] : [0, q, 0]]); }
  for (const d of [-1, 1]) { P.push([up ? bar(.5, 4.6, .8) : bar(4.6, .5, .8), up ? [d * 1.15, 0, 0] : [0, d * 1.15, 0]], [up ? bar(2.7, .4, .8) : bar(.4, 2.7, .8), up ? [0, d * 2.2, 0] : [d * 2.2, 0, 0]], [once("grip", () => solid([[0, -.45], [.62, 0], [0, .45]], .5, .08, RED)), up ? [0, d * 2.55, 0] : [d * 2.55, 0, 0], [0, 0, up ? d * PI / 2 : d < 0 ? PI : 0], [.7 + .25 * max(0, d * r.way * (up ? -1 : 1) * out1(r)), 1, 1]]); }
  return {r: [0, 0, 0], p: P};
}

// where an object's corners come on the screen, on the plane the boxes are drawn on (z 17.65). every: each point, not only each part's corners
const FRONT = 17.65, DEEP = 18.4;
function hull(g) {   // the few points of a part that can stick out furthest
  if (g.hull) return g.hull; const P = g.pos, lo = [1e9, 1e9, 1e9], hi = [-1e9, -1e9, -1e9], out = []; P.forEach((v, i) => { lo[i % 3] = min(lo[i % 3], v); hi[i % 3] = max(hi[i % 3], v); });
  if (P.length > 400) for (let i = 0; i < 24; i++) { const a = i / 12 * PI, u = cos(a), w = sin(a); let b = -1e9, at = 0; for (let j = 0; j < P.length; j += 3) { const h = P[j] * u + P[j + 1] * w; if (h > b) { b = h; at = j; } } for (const z of [lo[2], hi[2]]) out.push(P[at], P[at + 1], z); }
  else for (let i = 0; i < 8; i++) out.push(i & 1 ? hi[0] : lo[0], i & 2 ? hi[1] : lo[1], i & 4 ? hi[2] : lo[2]);
  return g.hull = out;
}
function corners(O, fn, every) {
  const k = 1.17 * (O.s || 1), A = HSD.mul(HSD.srt([k, k, k], O.r || [0, 0, 0], [0, O.y || 0, 0]), HSD.srt([1, 1, 1], O.turn || [0, 0, 0], [0, 0, 0]));
  for (const [d, t, q, c] of O.p) { const X = HSD.mul(A, HSD.srt(c || [1, 1, 1], q || [0, 0, 0], t)); for (const g of d.mesh) { const P = every ? g.pos : hull(g);
    for (let i = 0; i < P.length; i += 3) fn(X[0] * P[i] + X[4] * P[i + 1] + X[8] * P[i + 2] + X[12], X[1] * P[i] + X[5] * P[i + 1] + X[9] * P[i + 2] + X[13], X[2] * P[i] + X[6] * P[i + 1] + X[10] * P[i + 2] + X[14]); } }
}
const ahead = (x, y, s) => { if (!S.now) return [0, 0]; const e = KIT.scenes[M].cam.eye, t = takes(S.now); return [(e[0] - x - s * t.x) / (e[2] - DEEP), (e[1] - y - s * t.y) / (e[2] - DEEP)]; };
function reach(O, x, y, s, every) { const [ax, ay] = ahead(x, y, s); const e = KIT.scenes[M].cam.eye, b = [1e9, -1e9, 1e9, -1e9]; corners(O, (X, Y, Z) => { const q = (e[2] - FRONT) / (e[2] - DEEP - Z * s), u = e[0] + (x + (X + Z * ax) * s - e[0]) * q, v = e[1] + (y + (Y + Z * ay) * s - e[1]) * q; b[0] = min(b[0], u); b[1] = max(b[1], u); b[2] = min(b[2], v); b[3] = max(b[3], v); }, every); return b; }
// all the room a setting's object ever takes, at size 1: every value, on its way between them, and through its movements
function takes(r) {
  return once("takes" + r.id + (r.id === "window" ? r.n : ""), () => {
    const b = [1e9, -1e9, 1e9, -1e9], keep = T, vs = []; if (r.lo !== undefined) for (let i = 0; i <= 6; i++) vs.push(r.lo + (r.hi - r.lo) * i / 6); else for (let i = 0; i < r.n; i++) vs.push(i);
    for (const v of vs) for (const [e, k] of [[v, 99], [v, 3], [v, 1], ...(r.lo !== undefined ? [] : [.95, .8, .6, .4, .2, .05].map(d => [max(0, v - d), 2]))]) for (let t = 0; t < 300; t += k === 99 ? 12 : 100) for (const way of k === 99 ? [1] : [-1, 1]) { T = t; corners(OBJ[r.id](Object.assign({}, r, {v: r.lo !== undefined ? round(v) : v, e, f: r.lo !== undefined ? v : max(0, v - 1), k, way})), (X, Y) => { b[0] = min(b[0], X); b[1] = max(b[1], X); b[2] = min(b[2], Y); b[3] = max(b[3], Y); }); }
    T = keep; return {w: b[1] - b[0], h: b[3] - b[2], x: (b[0] + b[1]) / 2, y: (b[2] + b[3]) / 2};
  });
}
const CHOSEN = 1.06, HELD = 1.16, HOLDS = .22;   // how much a part grows when chosen and when held, and the held box with it
const wordHalf = r => once("half" + r.id + (r.id === "window" ? r.n : ""), () => { const keep = r.v; let w = 0; if (r.lo !== undefined) for (const v of [r.lo, r.hi, (r.lo + r.hi) / 2 | 0]) w = max(w, ink(r.show(v)).w); else for (let i = 0; i < r.n; i++) { r.v = i; w = max(w, ink(String(r.lamp ? r.lamp(r) : r.words ? r.words[i] : r.show(i))).w); } r.v = keep; return min(480, max(130, w * 6.4 + 40)) / 512 * 3.72; });
// a part's object and lamp, sized and placed to stay inside its box
function fit(r, p) {
  const [x0, x1, y0, y1] = p.box, under = abs(p.lx - p.x) < .1, arrows = r.n < 3 || locked(r) ? .12 : .95, W = min(p.lx - (under ? x0 : x0 + 3.2), x1 - p.lx) - arrows, ls = min(p.ls, W / wordHalf(r)), half = wordHalf(r) * ls;
  const room = under ? [x0 + .2, x1 - .2, p.ly + .61 * p.ls + .12, p.ny - .42] : [x0 + .2, p.lx - half - arrows - .1, y0 + .15, y1 - .15]; return Object.assign(within(r, room, p.s), {ls, bump: (W + arrows - .1) / half});
}
function within(r, room, s0) {
  const e = KIT.scenes[M].cam.eye, q = (e[2] - DEEP) / (e[2] - FRONT), t = takes(r), near = 1.08, w = room[1] - room[0], h = room[3] - room[2], s = min(s0, ...[[CHOSEN, 0], [HELD, HOLDS]].map(([g, more]) => min((w + 2 * more) / (t.w * g * near), (h + 2 * more) / (t.h * g * near))));
  return {s, x: e[0] + ((room[0] + room[1]) / 2 - e[0]) * q, y: e[1] + ((room[2] + room[3]) / 2 - e[1]) * q, mx: t.x, my: t.y};
}
function solidAt(O, x, y, s, off, z) {   // an object drawn at a place and size, with depth of its own
  if (S.probe) S.probe(O, x, y, s, reach); off *= O.lit || 1;
  const J = [{p: -1, fl: 8, r: [0, 0, 0], s: [1, 1, 1], t: [0, 0, 0], d: []}];
  J.push({p: 0, fl: 8, r: O.turn || [0, 0, 0], s: [1, 1, 1], t: [0, 0, 0], d: []}); const k = 1.17 * s, base = {t: [x, y + (O.y || 0) * s, z || 18.4], s: Array(3).fill(k * (O.s || 1)), jr: {0: O.r || [0, 0, 0]}}, [ax, ay] = ahead(x, y, s), zc = z || 18.4; if (S.now) base.root = new Float32Array([1, 0, 0, 0, 0, 1, 0, 0, ax, ay, 1, 0, -zc * ax, -zc * ay, 0, 1]);
  for (const [d, t, q, c] of O.p) J.push({p: 1, fl: 8, r: q || [0, 0, 0], s: c || [1, 1, 1], t, d: [d]});
  gl.clear(gl.DEPTH_BUFFER_BIT); gl.enable(gl.DEPTH_TEST); gl.depthFunc(gl.LEQUAL);
  const dims = O.p.map((q, i) => [q[4], i + 2]).filter(q => q[0] !== undefined && q[0] < 1);
  HSD.draw(J, Object.assign({f: 0, tint: [off, off, off, 1], hide: new Set(dims.map(q => q[1]))}, base));
  if (dims.length) HSD.draw(J, Object.assign({f: 0, tint: [dims[0][0] * off, dims[0][0] * off, dims[0][0] * off, 1], hide: new Set(J.map((_, i) => i).filter(i => i > 1 && !dims.some(q => q[1] === i)))}, base));
  gl.disable(gl.DEPTH_TEST);
}
const cut = (w, h, d, c) => once("cut" + [w.toFixed(1), h.toFixed(1), d, c], () => solid(rect(w, h), d, min(.14, w / 4, h / 4, d / 4), c));   // a bar of any length, its corners the same
// ---- flat pieces. w, h: half sizes
const flat = (tex, x, y, w, h, col, o) => { const z = o && o.z || 17.65, [u0, v0, u1, v1] = o && o.uv || [0, 0, 1, 1]; HSD.quads(tex, [x - w, y + h, z, u0, v0, x + w, y + h, z, u1, v0, x + w, y - h, z, u1, v1, x - w, y + h, z, u0, v0, x + w, y - h, z, u1, v1, x - w, y - h, z, u0, v1], col, o && o.rgb ? {rgb: 1} : undefined); };
const CREAM = [.93, .93, .72, 1], edge = (x0, x1, y0, y1, col, t) => { t = t || .055; flat(-1, (x0 + x1) / 2, y1, (x1 - x0) / 2 + t, t, col); flat(-1, (x0 + x1) / 2, y0, (x1 - x0) / 2 + t, t, col); flat(-1, x0, (y0 + y1) / 2, t, (y1 - y0) / 2, col); flat(-1, x1, (y0 + y1) / 2, t, (y1 - y0) / 2, col); };

// ---- the lamp: Deflicker's, with this setting's value. Green while the setting does something, dark when off
function lamp(r, x, y, s, on, wide, most) {
  const v = val(r), dead = v === "OFF" || v === "NONE" || locked(r), key = "lamp" + v + dead, L = pic[key] = pic[key] || (() => { const k = ink(v), w = min(480, max(130, k.w * 6.4 + 40)), c = mk(512, 136), g = c.getContext("2d"), X = 256 - w / 2;
    if (!dead) { g.shadowColor = "rgb(0,150,0)"; g.shadowBlur = 16; g.fillStyle = "rgb(0,140,0)"; for (let i = 0; i < 2; i++) g.fillRect(X, 26, w, 84); g.shadowBlur = 0; } g.drawImage(tinted(k.c, dead ? "rgb(120,120,120)" : "#000"), 256 - (w - 34) / 2, 68 - 32, w - 34, 64); return HSD.addTex(512, 136, new Uint8Array(g.getImageData(0, 0, 512, 136).data.buffer)); })();
  const b = r === S.row ? min(most || 9, MO.bump(r.k)) : 1; flat(L, x, y, 3.72 * s * b * (wide === undefined ? 1 : wide), .99 * s * b, [on, on, on, 1], {rgb: 1});   // a new value jumps out, as a press does
}
// the choices under a lamp: a dot each, or a rule with its mark
function gauge(r, x, y, w, on) {
  const c = [.8 * on, .8 * on, .8 * on, 1], d = [.3 * on, .3 * on, .3 * on, 1]; if (locked(r) || r.n === 1) return;
  if (r.lo !== undefined) { const X = v => x - w + 2 * w * (v - r.lo) / (r.hi - r.lo); flat(-1, x, y, w, .04, d); for (const v of [r.lo, r.hi].concat(r.zero ? [0] : [])) flat(-1, X(v), y, .045, .14, d); flat(-1, X(r.e), y, .1, .2, [1 * on, .8 * on, .3 * on, 1]); }
  else { const st = min(.9, 2 * w / r.n); for (let i = 0; i < r.n; i++) flat(-1, x + (i - (r.n - 1) / 2) * st, y, st * .32, .1, i === r.v ? [1 * on, .8 * on, .3 * on, 1] : d); }
}
// ---- the sample screen: Melee's picture (288x156), drawn 670x286 as the page stretches it; 578 of it is on the screen
const SW = 578, SH = 286, FW = 670; let art, dyn, dynCanvas, film, filmTex, setCanvas, setTex; const PICS = {};
const refresh = (id, c) => { gl.bindTexture(gl.TEXTURE_2D, HSD.tex[id].t); gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, gl.UNSIGNED_BYTE, c); };
const show = (g, x, y, w, h, c) => g.drawImage(c || art, 0, 0, SW, SH, x, y, w, h), whole = g => show(g, 0, 0, SW, SH);
const desk = g => { g.fillStyle = "rgb(22,28,46)"; g.fillRect(0, 0, FW, SH); g.strokeStyle = "rgb(44,56,88)"; g.lineWidth = 1.5; for (let x = 20; x < SW; x += 34) { g.beginPath(); g.moveTo(x, 0); g.lineTo(x, SH); g.stroke(); } for (let y = 14; y < SH; y += 34) { g.beginPath(); g.moveTo(0, y); g.lineTo(SW, y); g.stroke(); } };
const win = (g, x, y, w, h, bar) => { if (bar > 1) { g.fillStyle = "rgb(150,162,164)"; g.fillRect(x - 3, y - bar, w + 6, bar); g.fillStyle = "rgb(190,40,34)"; g.fillRect(x + w - bar, y - bar + 4, bar - 5, bar - 8); } g.strokeStyle = "rgb(150,162,164)"; g.lineWidth = bar > 1 ? 6 : .01; g.strokeRect(x, y, w, h); show(g, x, y, w, h); };
const tear = (g, y, d) => { g.save(); g.beginPath(); g.rect(0, y, SW, SH); g.clip(); g.drawImage(art, -d, 0); g.restore(); };
const pan = g => { g.drawImage(art, -36 + 36 * MO.cross(T), 0, FW + 40, SH); };
function rolling(g, over) {   // the beam: a bright line, and behind it a light that fades sooner the clearer the motion
  const d = tv() ? 0 : R.scan.v, k = ((T % 90) / 90 + R.start.v / 100) % 1, tail = lerp(.12, .95, (R.bright.v - 10) / 90); if (over !== 1) g.drawImage(gammaArt(), 0, 0); if (!d) { const on = max(0, 1 - ((T % 30) / 30) / tail); g.fillStyle = `rgba(0,0,0,${.85 * (1 - on)})`; g.fillRect(0, 0, FW, SH); return; }
  const vert = d < 3, L = vert ? SH : SW, rev = d === 2 || d === 4, n = 48; for (let i = 0; i < n; i++) { const p = i / n, b = ((k - p) % 1 + 1) % 1, q = max(0, 1 - b / tail), a = .88 * (1 - q); g.fillStyle = `rgba(0,0,0,${a})`; const c = (rev ? 1 - p - 1 / n : p) * L, w = L / n + .6; vert ? g.fillRect(0, c, FW, w) : g.fillRect(c, 0, w, SH); }
  const c = (rev ? 1 - k : k) * L; g.fillStyle = "rgba(255,255,255,.8)"; vert ? g.fillRect(0, c - 2, FW, 4) : g.fillRect(c - 2, 0, 4, SH);
}
const gammaArt = () => once("gamma" + R.gamma.v, () => { const c = mk(FW, SH), g = c.getContext("2d"); g.drawImage(art, 0, 0); const d = g.getImageData(0, 0, FW, SH), L = Array.from({length: 256}, (_, i) => 255 * (i / 255) ** (R.gamma.v / 24)); for (let i = 0; i < d.data.length; i++) if (i % 4 < 3) d.data[i] = L[d.data[i]]; g.putImageData(d, 0, 0); return c; });
const track = (g, late) => {   // time along the bottom: the display's flips, and where the game makes each frame
  whole(g); g.fillStyle = "rgba(0,0,0,.78)"; g.fillRect(0, SH - 96, FW, 96); const st = 132, o = -(T * 1.1 % st);
  for (let i = 0; i < 7; i++) { const x = o + i * st, w = 46, b = x + lerp(5, st - w - 5, late); g.fillStyle = "rgb(204,160,58)"; g.beginPath(); g.roundRect(b, SH - 68, w, 36, 7); g.fill(); g.fillStyle = "#fff"; g.fillRect(x - 2, SH - 84, 5, 68); g.beginPath(); g.moveTo(x - 8, SH - 88); g.lineTo(x + 9, SH - 88); g.lineTo(x + .5, SH - 76); g.fill(); }
};
const FX = {
  renderer(g, r) { whole(g); if (r.k < 26) { const n = floor(r.k * 60 / 24); g.fillStyle = "rgb(10,10,16)"; for (let i = n; i < 60; i++) g.fillRect(i % 10 * SW / 10, floor(i / 10) * SH / 6, SW / 10 + 1, SH / 6 + 1); } },
  display(g, r) { const k = min(1, r.e); desk(g); win(g, lerp(110, 0, k), lerp(62, 0, k), lerp(330, SW, k), lerp(180, SH, k), 24 * (1 - k)); if (r.v === 2 && r.k < 20) { g.fillStyle = `rgba(0,0,0,${r.k < 9 ? 1 : 1 - (r.k - 9) / 11})`; g.fillRect(0, 0, FW, SH); } },
  window(g, r) { desk(g); const [W, H] = sizes()[min(r.v, sizes().length - 1)], a = W / H, k = lerp(.36, .9, r.e / max(1, r.n - 1)), h = min(238, 520 / a) * k, w = h * a, x = 26, y = 40; win(g, x, y, w, h, 20); g.fillStyle = "#fff"; for (const [u, v] of [[0, 0], [1, 0], [0, 1], [1, 1], [.5, 1], [1, .5]]) g.fillRect(x + u * w - 6, y + v * h - 6, 12, 12); },
  sync(g, r) { pan(g); if (r.v === 0) { const y = (T * 1.7) % (SH + 60) - 30; g.save(); g.beginPath(); g.rect(0, y, FW, SH); g.clip(); g.drawImage(art, -36 + 36 * MO.cross(T) + 30, 0, FW + 40, SH); g.restore(); } },
  vrrdelay(g, r) { track(g, r.e); },
  flip(g, r) { whole(g); const v = r.e; if (abs(v) > .3) tear(g, v > 0 ? v / 10 * SH * .5 : SH + v / 20 * SH * .6, 30); },
  reflex(g, r) { whole(g); const c = T % 80, d = [30, 6, 6][r.v], q = (c - d) / 26; if (q > 0 && q < 1) { const n = r.v === 2 ? 12 : 8; g.save(); g.translate(300, 128); g.strokeStyle = `rgba(255,255,255,${1 - q})`; g.lineWidth = 9 * (1 - q) + 1; for (let i = 0; i < n; i++) { const a = i / n * 2 * PI; g.beginPath(); g.moveTo((20 + 60 * q) * cos(a), (20 + 60 * q) * sin(a)); g.lineTo((34 + 110 * q) * cos(a), (34 + 110 * q) * sin(a)); g.stroke(); } g.restore(); } },
  resolution(g, r) { const v = r.v; if (!v) return whole(g); const c = once("px" + v, () => { const n = 34 * v, q = mk(n, round(n * SH / SW)); const k = q.getContext("2d"); k.imageSmoothingQuality = "high"; k.drawImage(art, 0, 0, SW, SH, 0, 0, q.width, q.height); return q; }); g.imageSmoothingEnabled = false; g.drawImage(c, 0, 0, SW, SH); g.imageSmoothingEnabled = true; },
  aspect(g, r) { const W = [R.wide.v ? 16 / 9 : 73 / 60, 73 / 60, 4 / 3, 16 / 9, SW / SH], w = locked(r) ? SW : SH * lerp(W[floor(r.e)], W[min(4, floor(r.e) + 1)], r.e % 1); g.fillStyle = "#000"; g.fillRect(0, 0, FW, SH); show(g, SW / 2 - w / 2, 0, w, SH); },
  wide(g, r) { whole(g); const w = lerp((SW - SH * 73 / 60) / 2, 0, r.e); g.fillStyle = "rgb(8,8,14)"; g.fillRect(0, 0, w, SH); g.fillRect(SW - w, 0, FW, SH); if (r.e < .98) { g.fillStyle = "rgb(204,160,58)"; g.fillRect(w - 5, 0, 5, SH); g.fillRect(SW - w, 0, 5, SH); } },
  aa(g, r) { const v = r.v; whole(g); g.fillStyle = "rgba(0,0,0,.45)"; g.fillRect(0, 0, FW, SH); const c = once("edge" + v, () => { const n = 14, s = 20, q = mk(n * s, n * s), k = q.getContext("2d"), m = [1, 2, 4, 8][v]; for (let i = 0; i < n; i++) for (let j = 0; j < n; j++) { let hit = 0; for (let u = 0; u < m; u++) for (let w = 0; w < m; w++) if ((j + (w + .5) / m) > n - 1.2 - .72 * (i + (u + .5) / m)) hit++; const f = round(hit / m / m * m) / m; k.fillStyle = `rgb(${lerp(40, 255, f)},${lerp(44, 214, f)},${lerp(80, 96, f)})`; k.fillRect(i * s, j * s, s, s); } return q; });
    g.save(); g.beginPath(); g.arc(SW / 2, SH / 2, 118, 0, 7); g.save(); g.clip(); g.drawImage(c, SW / 2 - 140, SH / 2 - 140); g.restore(); g.lineWidth = 10; g.strokeStyle = "rgb(105,117,119)"; g.stroke(); g.lineWidth = 3; g.strokeStyle = "rgb(190,200,202)"; g.stroke(); g.restore(); },
  textures(g, r) { whole(g); const c = once("floor" + r.v, () => { const W = 290, H = 88, q = mk(W, H), k = q.getContext("2d"), d = k.createImageData(W, H), A = 2 ** r.v; for (let y = 0; y < H; y++) { const z = 150 / (y + 3.5), sh = clamp(1.25 * A / z ** 1.25, 0, 1), o = clamp((y + 1) / 5, 0, 1); for (let x = 0; x < W; x++) { let s = 0; for (const a of [.25, .75]) for (const b of [.25, .75]) s += (floor((x + a - W / 2) * z / 46 + 100) + floor(150 / (y + b + 3) * 1.5)) & 1; s = lerp(.5, s / 4, sh); d.data.set([lerp(60, 236, s), lerp(48, 196, s), lerp(30, 104, s), 255 * o], (y * W + x) * 4); } } k.putImageData(d, 0, 0); return q; }); g.drawImage(c, 0, SH - 176, SW, 176); },
  shaders(g, r) { whole(g); const c = T % 75; if (r.v === 0 && c < 38) { g.fillStyle = "rgb(16,16,24)"; g.fillRect(232, 44, 116, 170); g.strokeStyle = "rgb(90,90,104)"; g.lineWidth = 3; g.setLineDash([12, 9]); g.strokeRect(232, 44, 116, 170); g.setLineDash([]); } },
  beam(g, r) { if (r.v && !locked(r)) rolling(g); else whole(g); },
  bright: rolling, gamma: rolling, scan: rolling, start: rolling, timing: rolling,
  lcd(g, r) { whole(g); if (r.e < .98) { g.globalAlpha = .34 * (1 - r.e); g.drawImage(art, 40, -14); g.drawImage(art, -34, 10); g.globalAlpha = 1; } },
  deflicker(g, r) { whole(g); if (r.v) { g.globalAlpha = .5; for (const d of [-1.6, 1.6]) g.drawImage(art, 0, d); g.globalAlpha = 1; } },
};
const TW = 700, TH = 362;   // a sample screen with its edge: the picture is 660x286 inside
function framed(paint) {   // the sample screen's grey edge and its word, as Melee's, around what paint() draws
  const g = setCanvas.getContext("2d"), t = PICS.tmp, q = t.getContext("2d"); q.clearRect(0, 0, FW, SH); paint(q); g.globalAlpha = 1; g.clearRect(0, 0, TW, TH); g.fillStyle = "rgb(105,117,119)"; g.beginPath(); g.roundRect(3, 3, TW - 6, TH - 6, 26); g.fill();
  g.fillStyle = "rgb(36,42,44)"; g.beginPath(); g.roundRect(20, 42, TW - 40, SH + 8, 16); g.fill(); g.save(); g.beginPath(); g.roundRect(25, 46, TW - 50, SH, 13); g.clip(); g.drawImage(t, 0, 0, SW, SH, 25, 46, TW - 50, SH); g.restore();
  g.drawImage(tinted(ink("SAMPLE").c, "rgb(62,70,72)"), 64, 13, 178, 24); refresh(setTex, setCanvas);
}
// ---- parts of the page
const joint = (p, t, d, o) => Object.assign({p, fl: 8, r: [0, 0, 0], s: [1, 1, 1], t, d: d || []}, o);
function setup() {
  const s = KIT.scenes[M]; s.full = true;
  s.lights.forEach(l => { if ((l.fl & 3) === 2) l.k = .000337; });
  s.lights[1].c = [0xF0, 0xC8, 0x5A, 255];   // Options' colour (mn_804D4B5C)
  makePictures();
  const df = s.models.MenMainConDf_Top, D = df[4].d, cv = i => { const [w, h, p] = KIT.pixels[i], c = mk(w, h), g = c.getContext("2d"), d = g.createImageData(w, h); d.data.set(p); g.putImageData(d, 0, 0); return c; }; FACE = df[7].d[0]; GOLD = df[7].d[1];
  const piece = (c, src, m, X, Y) => { const g = c.getContext("2d"), P = []; g.imageSmoothingQuality = "high"; for (let i = 0; i < m.pos.length / 3; i++) if (!P.some(q => q[0] === m.uv0[2 * i])) P.push([m.uv0[2 * i], m.pos[3 * i]]); P.sort((a, b) => a[0] - b[0]); for (let i = 1; i < P.length; i++) { const [u0, x0] = P[i - 1], [u1, x1] = P[i]; g.drawImage(src, u0 * src.width, 0, (u1 - u0) * src.width, src.height, X(x0), 0, X(x1) - X(x0) + .5, Y); } };
  art = mk(FW, SH); piece(art, cv(D[0].tex[0].im), D[0].mesh[0], x => (x + 17.0625) * 34, SH);
  dynCanvas = mk(FW, SH); PICS.tmp = mk(FW, SH); dyn = HSD.addTex(FW, SH, null); setCanvas = mk(TW, TH); setTex = HSD.addTex(TW, TH, null); film = mk(1040, 260); filmTex = HSD.addTex(1040, 260, null);
  made.df0 = df[7].d[0]; made.df1 = df[7].d[1];
  const cube = cv(FACE.tex[0].im), up2 = c => HSD.addTex(c.width, c.height, new Uint8Array(c.getContext("2d").getImageData(0, 0, c.width, c.height).data.buffer));
  PICS.pat = [0, 1, 2, 3].map(i => { const c = mk(256, 256), g = c.getContext("2d"); g.imageSmoothingEnabled = false; g.drawImage(cube, i * 32, 0, 32, 16, 0, 0, 256, 128); g.translate(0, 256); g.scale(1, -1); g.drawImage(cube, i * 32, 0, 32, 16, 0, 0, 256, 128); return up2(c); });
  const ch = mk(256, 256), cg = ch.getContext("2d"); cg.fillStyle = "#fff"; cg.fillRect(0, 0, 256, 256); cg.fillStyle = "#1c1c20"; for (let i = 0; i < 64; i++) if ((i + (i >> 3)) & 1) cg.fillRect(i % 8 * 32, (i >> 3) * 32, 32, 32); PICS.check = up2(ch);
  HSD.scene(KIT.camera);
}

// ---- text, as HSD_SisLib lays it at z 17: x, y in units, k units a pixel
function text(s, x, y, w, o) {
  o = o || {}; const sc = [o.sc || .7, o.sc || .7], u = .0521, z = o.z || 17, fit = SIS.width(s, {sc}) > w / u ? 1 : 0, a = [];
  for (const [x0, y0, x1, y1, u0, v0, u1, v1] of SIS.quads(s, {x: 0, y: 0, bw: w / u, al: o.al === undefined ? 1 : o.al, fit, sc})) { const X = q => x + q * u - (fit ? .06 : 0), Y = q => y - q * u, A = [X(x0), Y(y0), z, u0, v0], B = [X(x1), Y(y0), z, u1, v0], C = [X(x1), Y(y1), z, u1, v1], D = [X(x0), Y(y1), z, u0, v1]; a.push(...A, ...B, ...C, ...A, ...C, ...D); }
  HSD.quads(FONT, a, o.col || [.75, .75, .75, 1]);
}
const say = s => text(s, -9.5, -9.1, 19);


// ---- the machines
const shown = r => { return S.page === r.sec ? S.at - 7 - 2 * live(r.sec).indexOf(r) : 99; };   // frames since this part began to come out: 2 after the one before, as Erase Data's rows
// p: the object's place and size, the lamp's, the name's, the gauge's, and the box the cursor takes
const tall = (x, y, s) => ({x, y: y + .3 * s * 3, s, lx: x, ly: y - 2.35 * s - .35, ls: .62, nx: x, ny: y + 3.5 * s + .35, gx: x, gy: y - 2.35 * s - 1.1, box: [x - 2.75, x + 2.75, y - 2.35 * s - 1.4, y + 3.5 * s + .85]});
const flatp = (x, y, s, w, H) => ({x: x + 2.15, y, s, lx: x + 4.2 + (w - 4.3) / 2, ly: y - .1, ls: min(.8, (w - 4.5) / 7.44), nx: x + 4.2 + (w - 4.3) / 2, ny: y + 1.05, gx: x + 4.2 + (w - 4.3) / 2, gy: y - 1, box: [x, x + w, y - (H || 1.6), y + (H || 1.6)]});
const USES = {sync: 3, resolution: 1, aa: 0, beam: 0}, model = r => OBJ[r.id](locked(r) ? Object.assign({}, r, {v: USES[r.id], e: USES[r.id]}) : r);
function part(r, p, o) {
  S.boxes[r.id] = p.box; const sel = r === S.row, since = shown(r), k = MO.grow(since), held = sel && S.grab; if (since <= 0) return; const on = (sel ? 1 : S.grab ? .34 : .58) * (locked(r) ? .55 : 1), f = held ? 1.16 : sel ? 1.06 : 1, nudge = sel ? 2.4 * MO.shiver(S.no) : 0, O = model(r), wide = MO.rise(since - 3), F = fit(r, p), size = F.s * f * max(k, .01); S.now = r;
  if (k < 1 && O.r) { const q = MO.face(since); O.r = O.r.map(v => v * q); if (O.yaw) O.turn = [0, O.turn[1] - O.yaw * (1 - q), 0]; } solidAt(O, F.x - size * F.mx + nudge, F.y - size * F.my, size, on); S.now = null;
  if (o && o.bare) return; if (wide > 0) { const n = sel ? .85 : .55; flat(side(r.side), p.nx, p.ny, min(p.nw || 2.85, p.box[1] - p.nx - .22, p.nx - p.box[0] - .22) * wide, .36, [n, n, n, 1]); lamp(r, p.lx, p.ly, F.ls, sel ? 1 : S.grab ? .36 : .6, wide, F.bump); if (wide >= 1) gauge(r, p.gx, p.gy, p.gw || 1.9, sel ? 1 : S.grab ? .4 : .6); }
  if (sel && wide >= 1) { aim(p.box); if (held) hands(p.lx, p.ly, F.ls); }
}
let want = null; const aim = b => { want = b; };
function cursor() {   // Melee's cream box: it does not slide. It is on the next part at once, with the chosen row's flash closing over it
  if (!want) return; const [x0, x1, y0, y1] = want, g = S.grab ? .22 + 5 * (MO.pulse(T) - 1) : 0, h = (y1 - y0) / 2 * MO.flash(min(S.on, S.tap)); want = null;
  if (h > .01) flat(-1, (x0 + x1) / 2, (y0 + y1) / 2, (x1 - x0) / 2, h, [.93, .93, .72, .3]); edge(x0 - g, x1 + g, y0 - g, y1 + g, g ? [1, .72, .16, 1] : CREAM, g ? .11 : 0);
}
function hands(x, y, s) {   // held: the balance's arrows on both sides of the lamp, the one just used further out
  const so = KIT.scenes[M].models.MenMainConSo_Top, r = S.row; for (const d of [-1, 1]) HSD.draw(made.more = made.more || [joint(-1, [0, 0, 0], [so[13].d[0]])], {f: 0, t: [x + d * (3.72 * s * min(480, max(130, ink(val(r)).w * 6.4 + 40)) / 512 + .5 + (r.way === d ? .4 * out1(r) : 0)), y, 17.8], s: [.34 * MO.pulse(T), .7 * MO.pulse(T), 1], jr: {0: [0, 0, d < 0 ? 0 : PI]}, tint: [1, 1.9, .7, 1]});
}
const PLACE = {};
const SETS = {   // the displays themselves: parts, and where their glass is
  monitor: () => ({p: [[bar(5.5, .3, .6), [0, 1.8, 0]], [bar(5.5, .3, .6), [0, -1.3, 0]], [bar(.3, 3.4, .6), [-2.6, .25, 0]], [bar(.3, 3.4, .6), [2.6, .25, 0]], [bar(4.95, 2.85, .1, DARK), [0, .25, -.1]], [bar(.8, .5, .5), [0, -1.65, -.1]], [bar(2.6, .22, 1.1), [0, -1.95, 0]]], glass: [0, .25, 2.46, 1.4], uv: [0, 0, SW / FW, 1]}),
  crt: () => ({p: [[bar(5.3, .55, 1.6), [0, 1.95, 0]], [bar(5.3, .55, 1.6), [0, -1.4, 0]], [bar(.55, 3.4, 1.6), [-2.4, .28, 0]], [bar(1.2, 3.4, 1.6), [2.1, .28, 0]], [bar(3.8, 2.9, .1, DARK), [-.35, .28, .5]], [disc(.36, 0, .4, DARK), [2.1, 1.25, .8]], [bar(.1, .5, .3, RED), [2.1, 1.25, 1.02], [0, 0, R.tvtype.e * -.8]], [disc(.3, 0, .4, DARK), [2.1, .35, .8]], ...[0, 1, 2, 3].map(i => [bar(.8, .1, .1, DARK), [2.1, -.35 - i * .22, .82]]), [bar(.1, 1.3, .1), [-.6, 2.7, -.4], [0, 0, .6]], [bar(.1, 1.3, .1), [.4, 2.7, -.4], [0, 0, -.6]]], glass: [-.35, .28, 1.84, 1.38], uv: [96 / FW, 0, 480 / FW, 1]}),
  mister: () => { const s = SETS.crt(), q = T % 40 / 40; s.p = s.p.filter((_, i) => i < s.p.length - 2).concat([[bar(2.6, .55, 1.3), [-1, 2.55, 0]], [disc(.13, 0, .2, T % 20 < 10 ? RED : DARK), [-.1, 2.55, .66]], [bar(1.5, .1, .1, DARK), [1, 2.45, .2]], [bar(.24, .2, .2, RED), [.4 + q * 1.3, 2.45, .3]]]); return s; },
};
function scanlines(g) { if (R.lines.v) { g.fillStyle = "rgba(0,0,0,.55)"; for (let y = 0; y < SH; y += 12) g.fillRect(0, y, FW, 6); } else { g.fillStyle = "rgba(0,0,0,.16)"; for (let y = floor(T / 6) % 2 * 5; y < SH; y += 10) g.fillRect(0, y, FW, 5); } }
const M_ = {};
M_.screen = k => {   // the display on the right, its settings down the left; Output turns the display round and another comes
  const L = live("screen"), n = L.length, i = max(0, L.indexOf(S.row)), vis = 4; S.top = clamp(S.top === undefined ? 0 : S.top, max(0, i - vis + 1), min(i, max(0, n - vis))); S.roll = move("roll" + S.visit, S.top, 5, MO.rise);
  const turning = S.setAt < 15, q = MO.over(S.setAt), kind = turning && q < .5 ? S.was.set : R.output.v, a = turning ? (q < .5 ? q * PI : (q - 1) * PI) : 0, D = SETS[["monitor", "crt", "mister"][kind]](), z = kind ? 1.42 : 1.5, x = 5.6 + 22 * (1 - k), y = kind ? .1 : 1, s = kind ? 1.95 : 2.15;
  solidAt({r: [0, a, 0], p: D.p}, x, y, s, 1);
  if (abs(a) < .12) { const g = dynCanvas.getContext("2d"); g.clearRect(0, 0, FW, SH); if (kind) { whole(g); scanlines(g); } else R.display.e < .98 ? FX.window(g, R.window) : FX.display(g, R.display); refresh(dyn, dynCanvas); const u = 1.17 * s; flat(dyn, x + D.glass[0] * u, y + D.glass[1] * u, D.glass[2] * u, D.glass[3] * u, [.92, .92, .92, 1], {uv: D.uv, rgb: 1, z: 18.4 + (kind ? .56 : -.04) * u}); }
  const c = gl.canvas, Y = v => round(c.height * (1 - v / 480)); if (n > vis) { gl.enable(gl.SCISSOR_TEST); gl.scissor(0, Y(377), c.width, Y(85) - Y(377)); }
  L.forEach((r, j) => { const few = n < 4, y = few ? 5.1 - j * 4.9 : 5.9 - (j - S.roll) * 3.62; if (y < 9.5 && y > -8.5) part(r, flatp(-13.7, y, few ? .66 : .5, 9.6, few ? 2.1 : 1.65)); }); if (n > vis) { gl.disable(gl.SCISSOR_TEST); if (S.top) more(8, 1, -14.2); if (S.top < n - vis) more(-6.6, 0, -14.2); }
};
M_.sync = k => {   // the picture, the film of flips under it, the clockwork below; what tunes them on the right
  const L = live("sync").filter(r => r !== R.sync), tune = tv(), slide = -20 * (1 - k);
  framed(g => { const v = tv() ? 3 : R.sync.v; if (S.row === R.tear) { pattern(g); } else if (S.row === R.reflex) FX.reflex(g, R.reflex); else if (!tv() && v === 0) FX.sync(g, {v: 0}); else if (!tv() && R.flip.when()) FX.flip(g, R.flip); else pan(g);
    if (tv() && (S.row === R.tear || S.row === R.top || S.row === R.bottom)) { g.fillStyle = "rgba(200,40,34,.72)"; g.fillRect(0, 0, FW, R.top.e * 2.4); g.fillRect(0, SH - R.bottom.e * 2.4, FW, SH); } });
  flat(setTex, -7.2 + slide, 4.55, 6.5, 3.36, [.9, .9, .9, 1], {rgb: 1});
  filmstrip(); flat(filmTex, -7.2 + slide, -.75, 6.5, 1.62, [.85, .85, .85, 1], {rgb: 1});
  part(R.sync, {x: -10.6, y: -4.55, s: .58, lx: -4.4, ly: -4.7, ls: .85, nx: -4.4, ny: -3.4, gx: -4.4, gy: -6, gw: 2.4, box: [-13.7, -.7, -6.75, -2.75]});
  if (tune) L.forEach((r, j) => part(r, tall([4, 10.6][j % 2], 5.55 - floor(j / 2) * 4.95, .42))); else L.forEach((r, j) => part(r, flatp(1, [[1.2], [3.6, -2], [5, .6, -3.8], [5.65, 2.1, -1.45, -5]][L.length - 1][j], L.length > 3 ? .56 : .68, 12.8)));
};
function pattern(g) { bars(g, SW, SH, T); }
// ---- a section: its pattern fills the screen, and shows what the settings in the window do as they are set
const mode = () => S.page !== "options" && S.page !== "video";
const count = () => { S.count = {frames: 0, late: 0, torn: 0, last: -1, at: -99}; };
const SYNCS = () => tv() ? 3 : R.sync.v, LOADS = [0, 2, 4, 6, 8, 12];
// a loaded frame, once a second: where it lands. The budget covers it from 99% up; a screen that waits shows it late, whole
function loaded() {
  const c = S.count, ms = LOADS[R.load.v]; c.frames++; if (R.flip.when() && R.flip.v > 0) { c.late++; c.torn++; c.last = R.flip.v * 12; } if (!ms || c.frames % 60) return; const v = SYNCS(), over = ms - (tv() && R.budget.v > 1 ? 13 : 1.5); if (over <= 0) return;
  c.late++; c.at = T; if (v !== 3) return; const line = round(over * 15.7); c.last = line; if (!tv() || line >= R.top.v) c.torn++;
}
function bars(g, W, H, t) {   // bars that move 8 pixels a frame, from the top edge to the bottom one: a flip inside the picture breaks them
  const k = W / 640, step = 80 * k, w = 16 * k, v = SYNCS(), c = S.count || {}, cuts = [], full = S.full, put = (y0, y1, d) => { g.fillStyle = "#e8e8e8"; for (let x = ((t * 8 - d) % 80 + 80) % 80 * k - step; x < W; x += step) g.fillRect(x, y0, w, y1 - y0); };
  g.fillStyle = "#07070d"; g.fillRect(0, 0, W, H); const f = R.flip.when() ? R.flip.e : 0;
  if (v === 0) cuts.push(((t * 1.7) % (480 + 40) - 20) / 480 * H); else if (f > .3) cuts.push(f / 10 * H * .5); else if (tv() && R.wait.e < 2.5) cuts.push(H - (3 - R.wait.e) * 9 * H / 480); const under = f < -.3 ? H + f / 20 * H * .6 : -1; if (under > 0) cuts.push(under);
  const late = full && v === 3 && c.at === T; if (late) cuts.push(c.last / 240 * H); put(0, H, v !== 3 && c.at === T ? 8 : 0); for (const y of cuts) { g.fillStyle = "#07070d"; g.fillRect(0, y, W, H - y); put(y, H, 24); }
  if (tv() && full) { const l = H / 240, a = R.top.e, b = R.bottom.e; g.fillStyle = "rgb(230,30,30)"; g.fillRect(0, 0, W, a * l); g.fillRect(0, H - b * l, W, b * l); g.fillStyle = "rgb(60,240,90)"; g.fillRect(0, a * l, W, l); g.fillRect(0, H - (b + 1) * l, W, l); }
  if (full && c.last >= 0 && f <= .3) { g.fillStyle = "rgb(255,220,0)"; for (const x of [0, W - 48 * k]) g.fillRect(x, c.last / 240 * H - 3 * k, 48 * k, 6 * k); }
}
function grid(g, W, H) {   // squares, a circle and the very edge: the circle is round and every edge line shows when the shape is right
  const a = [R.wide.v ? 16 / 9 : 73 / 60, 73 / 60, 4 / 3, 16 / 9, W / H][crt() ? 4 : R.aspect.v] / (W / H), w = min(W, W * a) * (tv() ? R.width.e / 100 : 1), h = min(H, H / a), k = W / 640, x = (W - w) / 2 + (tv() ? R.hpos.e * 2 * k : 0), y = (H - h) / 2 + (tv() ? R.vpos.e * 2 * k : 0), n = R.wide.v ? 20 : 16;
  g.fillStyle = "#000"; g.fillRect(0, 0, W, H); g.save(); g.translate(x, y); g.fillStyle = "#101626"; g.fillRect(0, 0, w, h); g.fillStyle = "#5c6a8c"; for (let i = 1; i < n; i++) g.fillRect(i * w / n - k / 2, 0, k, h); for (let i = 1; i < 12; i++) g.fillRect(0, i * h / 12 - k / 2, w, k);
  g.strokeStyle = "#e8e8e8"; g.lineWidth = 2 * k; g.beginPath(); g.ellipse(w / 2, h / 2, 5 * w / n, 5 * h / 12, 0, 0, 7); g.stroke(); g.beginPath(); g.moveTo(w / 2, 0); g.lineTo(w / 2, h); g.moveTo(0, h / 2); g.lineTo(w, h / 2); g.stroke();
  const C = ["#fff", "#e0c020", "#20b8c0", "#20b040", "#b030a8", "#c02c24", "#2838c0", "#000"]; C.forEach((c, i) => { g.fillStyle = c; g.fillRect((n / 2 - 4 + i) * w / n, 3 * h / 12, w / n, h / 12); }); for (let i = 0; i < 8; i++) { const v = round(i * 255 / 7); g.fillStyle = `rgb(${v},${v},${v})`; g.fillRect((n / 2 - 4 + i) * w / n, 4 * h / 12, w / n, h / 12); }
  g.strokeStyle = "rgb(60,240,90)"; g.lineWidth = 4 * k; g.strokeRect(2 * k, 2 * k, w - 4 * k, h - 4 * k); g.restore();
  if (tv()) { g.fillStyle = R.lines.v ? "rgba(0,0,0,.6)" : "rgba(0,0,0,.14)"; const s = H / 240; for (let i = R.lines.v ? 0 : floor(T / 2) % 2; i < 240; i += R.lines.v ? 1 : 2) g.fillRect(0, (i + (R.lines.v ? .5 : 0)) * s, W, s * (R.lines.v ? .5 : 1)); }
}
const sharp = (W, H) => { const v = locked(R.resolution) ? 1 : R.resolution.v, m = locked(R.aa) ? 0 : R.aa.v, id = ["sharp", v, m, R.textures.v, R.deflicker.v] + ""; if (S.sharpId === id) return S.sharp; S.sharpId = id;   // slanted lines, a picture and a floor, at the resolution chosen
  const c = mk(2 * W, 2 * H), g = c.getContext("2d"), n = v ? min(W, 240 * v) : 640, N = round(n * H / W), down = (src, w, h, smooth) => { const q = mk(w, h), k = q.getContext("2d"); k.imageSmoothingEnabled = smooth; k.imageSmoothingQuality = "high"; k.drawImage(src, 0, 0, w, h); return q; };
  g.scale(2, 2); g.fillStyle = "#101626"; g.fillRect(0, 0, W, H); FX.textures(PICS.tmp.getContext("2d"), R.textures); g.drawImage(PICS.tmp, 0, 0, SW, SH, 0, 0, W, H);
  g.fillStyle = "#101626"; g.fillRect(0, 0, W * .5, H * .5); g.strokeStyle = "#ffd660"; g.lineWidth = W / 320; for (let i = 0; i <= 12; i++) { const a = i / 12 * PI / 2; g.beginPath(); g.moveTo(0, 0); g.lineTo(W * .48 * cos(a), W * .36 * sin(a)); g.stroke(); }
  const s = [1, 2, 3, 4][m], near = down(c, min(2 * W, n * s), min(2 * H, N * s), false), low = down(near, n, N, true), o = S.sharp = down(low, W, H, false); if (R.deflicker.v) { const q = o.getContext("2d"), was = down(o, W, H, false); q.globalAlpha = .5; for (const d of [-1, 1]) q.drawImage(was, 0, d * H / N * .6); } return o; };
function moving(g, W, H) {   // the picture passes at 4 pixels a frame. Without the beam the eye smears it; with it, each band is lit for a moment
  const q = PICS.tmp.getContext("2d"), x = -(T * 4 % SW), go = d => { q.drawImage(gammaArt(), 0, 0, SW, SH, x + d, 0, SW + 1, SH); q.drawImage(gammaArt(), 0, 0, SW, SH, x + d + SW, 0, SW, SH); }; q.globalAlpha = 1;
  if (tv()) go(0); else if (!R.beam.v) { for (let i = 0; i < 6; i++) { q.globalAlpha = 1 / (i + 1); go(i * 2.4 - 6); } q.globalAlpha = 1; } else { go(0); rolling(q, 1); }
  g.drawImage(PICS.tmp, 0, 0, SW, SH, 0, 0, W, H); if (!R.gamma.when()) return; const s = W / 8, X = W - s * 1.5, Y = s * .4, u = round(255 * .5 ** (10 / R.gamma.v)); for (let i = 0; i < s; i += 2) { g.fillStyle = i % 4 ? "#000" : "#fff"; g.fillRect(X, Y + i, s, 2); } g.fillStyle = `rgb(${u},${u},${u})`; g.fillRect(X + s * .25, Y + s * .25, s * .5, s * .5);   // the middle melts into its lines when the gamma is right
}
function figures() {   // what the timing itself counts. Off and V-Sync have less to say
  const low = R.flip.when() && R.flip.v < 0 || tv() && R.wait.v < 3, c = S.count, v = SYNCS(), n = c.frames.toLocaleString("en-US"), late = c.late + " late", timed = tv() || v === 3 || v === 2 && R.vrrdelay.v || R.beam.v, ms = [4, 21, R.vrrdelay.v ? 5 : 7, 5][v] + (timed ? 0 : [[2.4, 9.5, 2.6][v], .4, 0][R.reflex.v]) + (tv() ? R.budget.v * 1.2 - 1.2 : 0);
  return [`${n} frames   ${late}` + (v === 3 ? `   ${c.torn} torn` : ""), v === 2 ? (R.display.v ? "VRR: working" : "VRR: not working in a window") : v === 0 ? "Tears are not counted here." : S.row === R.reflex && timed ? "Reflex: not working with this Sync" : low ? "Look at the very bottom." : c.last >= 0 ? `Last tear: line ${c.last}` : tv() ? "Hide red, show green." : "No tear.", `Input to flip: ${ms.toFixed(1)} ms`];
}
function scene(g, W, H) {   // Screen: the picture as this display gets it
  const pic = (x, y, w, h) => g.drawImage(art, 47, 0, 484, SH, x, y, w, h); if (tv()) { pic(0, 0, W, H); g.fillStyle = R.lines.v ? "rgba(0,0,0,.6)" : "rgba(0,0,0,.16)"; const s = H / 240; for (let i = R.lines.v ? 0 : floor(T / 2) % 2; i < 240; i += R.lines.v ? 1 : 2) g.fillRect(0, (i + (R.lines.v ? .5 : 0)) * s, W, s * (R.lines.v ? .5 : 1)); return; }
  const k = min(1, R.display.e); if (k >= .98) return pic(0, 0, W, H); g.fillStyle = "rgb(22,28,46)"; g.fillRect(0, 0, W, H); g.fillStyle = "rgb(44,56,88)"; for (let x = 40; x < W; x += 80) g.fillRect(x, 0, 2, H); for (let y = 40; y < H; y += 80) g.fillRect(0, y, W, 2);
  const [w0, h0] = sizes()[min(R.window.v, sizes().length - 1)], sc = lerp(.34, .88, R.window.e / max(1, R.window.n - 1)), h1 = min(H * sc, W * .9 * h0 / w0), w = lerp(h1 * w0 / h0, W, k), h = lerp(h1, H, k), x = lerp(60, 0, k), y = lerp(70, 0, k);
  if (k < .5) { g.fillStyle = "rgb(150,162,164)"; g.fillRect(x - 5, y - 36, w + 10, h + 41); g.fillStyle = "rgb(190,40,34)"; g.fillRect(x + w - 30, y - 30, 26, 22); } pic(x, y, w, h);
}
function overPicture(g, W, H) {   // Picture's two that sharpness does not show: a renderer changed draws everything again; a shader made late leaves a hole
  if (R.renderer.k < 26) { const n = floor(R.renderer.k * 60 / 24); g.fillStyle = "rgb(10,10,16)"; for (let i = n; i < 60; i++) g.fillRect(i % 10 * W / 10, floor(i / 10) * H / 6, W / 10 + 1, H / 6 + 1); }
  if (S.row === R.shaders && R.shaders.v === 0 && T % 75 < 38) { g.fillStyle = "rgb(16,16,24)"; g.fillRect(W * .72, H * .07, W * .2, H * .3); g.strokeStyle = "rgb(120,120,134)"; g.lineWidth = 5; g.setLineDash([24, 18]); g.strokeRect(W * .72, H * .07, W * .2, H * .3); g.setLineDash([]); }
}
const RISKY = new Set(["output", "display", "lines", "tvtype", "clock", "renderer"]), KEEP = 15 * 60, DARK_FOR = 40;   // the display's own modes: tried when A is pressed, not on the way
const asks = r => !LIVE.has(r.id) && !r.tool && r !== R.tear;   // kept only when the player says so
const PAINT = {screen: scene, sync: (g, W, H) => bars(g, W, H, T), shape: grid, picture: (g, W, H) => { g.drawImage(sharp(W, H), 0, 0); overPicture(g, W, H); }, motion: moving};
const cost = () => .9 + (locked(R.resolution) ? 1 : R.resolution.v || 3) * .22 + (locked(R.aa) ? 0 : R.aa.v) * .35 + R.textures.v * .05 + [0, 1.6, .1][R.shaders.v] + [.1, 0, .3][R.renderer.v] + R.deflicker.v * .1;
const drawnAt = () => { const v = locked(R.resolution) ? 1 : R.resolution.v; return v ? 640 * v + " x " + 528 * v : sizes()[min(R.window.v, sizes().length - 1)].join(" x "); };
const here = () => R.display.v ? ["", "the whole screen, as a window", "the whole screen, alone"][R.display.v] : sizes()[R.window.v].join(" x ") + ", in a window";
const LINES = {   // what the program finds out, not what was asked for
  screen: () => pc() ? ["The display: 2560 x 1440, 144 Hz", "The game: " + here(), R.sync.v !== 2 ? "" : R.display.v ? "VRR: working" : "VRR: not working in a window"] :
    [`The TV: ${crt() && !R.clock.v ? 2560 : 640} x ${R.lines.v ? "240p" : "480i"}, 59.94 Hz`, S.row === R.display || S.row === R.window ? "On this PC: " + here() : "15.73 kHz, " + ["for most televisions", "for an arcade monitor", "strict NTSC"][R.tvtype.v], mist() ? `192.168.1.50${R.mister.v ? "" : ", found"}: sent in ${R.lz4.v ? "2.1 ms, 3 MB/s" : "0.9 ms, 37 MB/s"}` : ""],
  sync: () => figures(), shape: () => ["The circle must be round, and the", "green line must show on all sides.", crt() ? "" : `The shape now: ${["", "73:60", "4:3", "16:9", "the whole window"][R.aspect.v] || (R.wide.v ? "16:9" : "73:60")}${R.aspect.v ? "" : ", from Widescreen"}`], picture: () => [...(S.row === R.shaders ? ["Watch for a hole in the picture."] : S.row === R.renderer ? ["The picture must look the same."] : ["Look at the slanted lines and the floor."]), `Drawn at ${drawnAt()}`, `in ${cost().toFixed(1)} ms of the 16.7 a frame has`],
  motion: () => tv() ? ["Follow a fighter with your eyes."] : S.row === R.gamma ? ["The grey square melts into its", "lines when the gamma is right."] : S.row === R.timing ? (R.timing.v ? ["Every frame is 5 refreshes, exactly.", "The display sets the game's speed."] : ["Some frames get 4 or 6 refreshes.", "The game keeps its own speed."]) : ["Follow a fighter with your eyes."],
};
const LIVE = new Set(["flip", "reflex", "top", "bottom", "wait", "budget", "room"]);   // these change while the picture runs
// id: [what it does, a line for each choice (or advice), what the whole screen shows]
const ABOUT = {
  output: ["Where the game is shown.", ["A normal PC display.", "A CRT on this PC's AMD card, with CRT Emudriver. It must be Windows' main display.", "Sent over the network to a MiSTer with the Groovy core, which drives the CRT."], "The picture as that display gets it."],
  mister: ["Which MiSTer gets the picture. A looks for one on the network, and picks the next when there are several.", ["Finds one each time the game starts.", "Always this one."], "The address, and how long a picture takes to send."],
  lz4: ["Packs each picture before it is sent to the MiSTer.", ["Sent as it is. The lowest latency on a wired gigabit network.", "Sends much less, for a slow network. Packing takes a little time."], "How long a picture takes to send."],
  lines: ["How the CRT draws the picture's lines.", ["All of the game's lines, in two halves that take turns. The game's own picture.", "Every other line is left out. Steadier, with dark gaps, as many players prefer."], "The lines on your own TV."],
  tvtype: ["The timing sent to the TV. If the picture rolls or is off to one side, try another.", ["Suits most televisions.", "For 15 kHz arcade monitors.", "The exact broadcast standard."], "The mode the TV runs in now."],
  clock: ["How wide the picture is when it leaves the PC. It looks the same on the TV.", ["Lands the refresh rate closest to the game's 59.94 Hz.", "For a graphics driver that cannot do 2560."], "The mode the TV runs in now."],
  display: ["How the game sits on the PC's screen.", ["In a window of the size you choose.", "Fills the screen, and other windows can still open over it.", "The game has the screen to itself."], "The picture, and the size it is really shown at."],
  window: ["The size of the game's window. The sizes follow Aspect, so the window has no black bars.", ["It only matters when Display is on Window."], "The window at its real size."],
  sync: ["How finished frames reach the screen. A tear is a frame that changes while it is being drawn.", ["Shown at once. It tears.", "No tearing, the most latency.", "The screen waits for the game. Needs a G-Sync or FreeSync display.", "Each frame starts late and lands between two refreshes. No tearing, the lowest latency on a normal display."], "tears, as breaks in the moving bars."],
  vrrdelay: ["With VRR: each frame starts as late as its work allows, so your buttons are read later, and the frames are evenly spaced.", ["The frame starts right away and is shown when ready.", "The frame starts just in time. Needs fullscreen."], "The time from your buttons to the screen."],
  flip: ["The moment a frame is handed to the screen. Auto learns it by itself. Change it only when you see a tear that stays.", ["Tear at the top: go lower.", "Tear at the bottom: go higher."], "tears, and which way they move."],
  reflex: ["NVIDIA cards only. Starts each frame as late as the card allows. Frame Delay, VRR Delay, a CRT and CRT Beam do this themselves, so it is not used with them.", ["Frames can wait in line for the card.", "No line, so lower latency.", "Also keeps the card at full speed. Uses more power."], "The time from your buttons to the screen."],
  top: ["How many lines at the top your TV hides behind its edge. A late frame that tears there is never seen.", ["Raise it until red just shows, then go back one."], "red lines are the hidden ones. Green must show."],
  bottom: ["The same at the bottom of the TV. At 0, an early frame waits until the whole picture is drawn.", ["Raise it until red just shows, then go back one."], "red lines are the hidden ones. Green must show."],
  wait: ["How many lines the PC waits after the picture's end before it changes frames. Some drivers count a little early.", ["Raise it if the very bottom tears."], "tears at the bottom edge."],
  budget: ["How much time each frame keeps for its work, from how long the last frames took.", ["Covers 95 of 100 frames. Lowest latency, most tears.", "The usual choice.", "Fewer tears.", "Fewest tears, most latency."], "Late frames and tears, counted as they happen."],
  room: ["Online, the game sometimes plays frames again when a button arrives late. This keeps time for it.", ["Lowest latency. A rollback tears.", "Room for short ones.", "Room for most.", "Room for the longest, 7 frames."], "the timing strip. Rollbacks only happen online.", "Drawing"],
  tear: ["Opens the whole screen test for Sync. Every section has one: press Y.", [], "tears, as breaks in the moving bars."],
  load: ["Keeps the processor busy for this long, once a second, so one frame is late. It stands for a heavy moment in a match, or a rollback. It does not test your graphics card.", ["It turns off when you leave this screen."], "the slow frame is made on purpose. Where it lands is real.", "Simulated"],
  aspect: ["The shape of the picture in the window.", ["73:60, or 16:9 when Widescreen is on.", "The shape Melee's camera draws.", "Slightly wider than the game's own.", "Only right with Widescreen on, or it is stretched.", "Fills the window, whatever its shape."], "The circle is round when the shape is right."],
  width: ["How wide the picture is on the TV.", ["Set it so the circle is round and the green edge just shows."], "Your TV's own edges."],
  wide: ["Slippi's widescreen code: the camera sees more at both sides.", ["The game's own view.", "A 16:9 view. Set Aspect to Auto or 16:9 with it."], "the new shape. The wider view is seen in a match."],
  hpos: ["Moves the picture on the TV.", ["Lower goes left, higher goes right."], "Your TV's own edges."],
  vpos: ["Moves the picture on the TV, a line at a time.", ["Lower goes up, higher goes down."], "Your TV's own edges."],
  resolution: ["How many pixels the game is drawn with. More is sharper, and more work for the graphics card.", ["Auto takes the largest that fits the window. 1X is 640 x 480."], "Steps on the slanted lines, and the real drawing time."],
  aa: ["Smooths the stepped edges of fighters and stages. More work for the graphics card.", ["Edges as they are.", "A little smoother.", "Smooth.", "Smoothest, and the most work."], "Steps on the slanted lines, and the real drawing time."],
  textures: ["Keeps floors and walls sharp when you see them at an angle.", ["Higher is sharper far away. It costs very little on most cards."], "The far end of the floor."],
  shaders: ["What happens when something new appears and the graphics card is not ready to draw it.", ["It is left out or drawn plainly for a frame or two.", "One big program draws everything. Nothing is ever late, but the card works harder.", "The big program draws it until its own is ready."], "The first time something new is drawn: a hole, or none."],
  renderer: ["What draws the game. They should all look the same.", ["The main one.", "For a PC where Vulkan does not start or runs poorly.", "For a PC without Direct3D 12."], "The same picture, and the real drawing time."],
  deflicker: ["Blends each line a little with the ones beside it, as the GameCube does for a television.", ["Sharper.", "Softer, and thin lines stop flickering on a 480i TV."], "Thin lines in the picture."],
  beam: ["Shows each frame as a moving band of light, as a CRT does. Much less blur when things move.", ["The whole picture stays lit, and your eyes smear it.", "For displays at 120 Hz to 960 Hz in steps of 60. Turn off the display's own strobing and HDR."], "blur. Follow a fighter with your eyes."],
  bright: ["Light against clarity. Lower is clearer in motion, and darker.", ["About 70% suits 240 Hz and up. About 50% suits 120 Hz."], "blur and brightness."],
  gamma: ["Your display's own gamma, usually 2.2 or 2.4. Wrong, it shows as faint bands that move.", ["Set it so the grey square melts into its lines."], "The grey square, on your own display."],
  scan: ["The way the band of light moves.", ["No band: the whole picture flashes each frame.", "As a CRT. Suits most displays.", "For a display turned over.", "For a display on its side.", "For a display on its other side."], "the motion. The band itself is too fast to see."],
  start: ["Where the band of light starts. 0% is the top, as on a CRT.", ["Change it if a band or a tear stays in one place."], "where such a band sits."],
  lcd: ["Keeps an LCD from holding a faint picture. Only needed at 120, 240 or 360 Hz.", ["For an OLED.", "For an LCD."], "it takes minutes to build up.", "Cannot be shown"],
  timing: ["How frames fit the display with Frame Delay.", ["The game keeps its own speed. Now and then a frame is a refresh longer or shorter.", "Every frame is the same length. Needs a display set to a multiple of 59.94 Hz."], "How many refreshes each frame gets."],
};
const wrap = (s, w, sc) => { const out = []; let l = ""; for (const t of s.split(" ")) { const n = l ? l + " " + t : t; if (l && SIS.width(n, {sc: [sc, sc]}) * .0521 > w) { out.push(l); l = t; } else l = n; } return l ? [...out, l] : out; };
function details(r) {   // the lines, laid out once: [text, x, colour]
  const [what, each, shows, kind] = ABOUT[r.id], sc = .5, L = [], put = (s, x, w, col) => wrap(s, w, sc).forEach(t => L.push([t, x, col])), named = r.words && each.length === r.n && each.length > 1; put(what, -13, 26, WHITE); L.push(null);
  each.forEach((e, i) => { if (i) L.push(0); if (!named) return put(e, -13, 26, GREY); const name = r.words[i][0] + r.words[i].slice(1).toLowerCase(); L.push([name.replace(/hz|ms$|d3d|ntsc|crt|vrr|sync/g, q => q.toUpperCase()).replace("SYNC", "Sync").replace("Mister", "MiSTer").replace("D3D", "Direct3D").replace("Vrr", "VRR").replace("Crt", "CRT").replace("Ntsc", "NTSC"), -13, i === r.v ? [1, .8, .3, 1] : GOLDEN, 1]); const at = L.length - 1, t = wrap(e, 19.4, sc); t.forEach((q, j) => j ? L.push([q, -6.6, GREY]) : L[at].push(q)); });
  if (each.length) L.push(null); put((kind || "Real") + " on full screen: " + shows[0].toLowerCase() + shows.slice(1), -13, 26, kind ? [1, .6, .45, 1] : [.6, .85, .95, 1]); return L;
}
function aboutPage() {
  const r = S.row, L = details(r), y0 = 8.9; flat(slab(1420, 1060), 0, -.4, 14.2, 10.6, [1, 1, 1, 1], {rgb: 1});
  const F = within(r, [-13.2, -9.2, 5.8, 9.4], .8); S.now = r; solidAt(model(r), F.x - F.s * F.mx, F.y - F.s * F.my, F.s, 1); S.now = null;
  flat(side(r.side), -4.6, 8.6, 3.9, .46, [1, 1, 1, 1]); say2(r.tool ? "Test only: never saved." : r === R.tear ? "Opens a test. Nothing is changed." : LIVE.has(r.id) ? "Setting: changes at once, and is saved." : r.id === "output" ? "Setting: starts the game again, then asks." : "Setting: restarts the picture, then asks.", -8.4, 7.4, 21.4, r.tool || r === R.tear ? [.6, .85, .95, 1] : GOLDEN, .5, 0);
  flat(-1, 0, 5.42, 13, .035, [.62, .62, .68, 1]); let y = 5.1; for (const q of L) { if (!q) { const part = q === null, gap = part ? .62 : .26; flat(-1, 0, y - gap / 2 - .02, 13, part ? .035 : .02, part ? [.62, .62, .68, 1] : [.27, .27, .31, 1]); y -= gap; continue; } say2(q[0], q[1], y, 27, q[2], .5, 0); if (q[4]) say2(q[4], -6.6, y, 20, GREY, .5, 0); y -= .9; } S.aboutEnd = y; flat(-1, 0, -7.72, 13, .035, [.62, .62, .68, 1]);
  say2("The small pictures on the menus are drawings.", -13, -7.95, 26, [.6, .6, .6, 1], .46); say2("Stick: Next setting   B: Back", -13, -9.05, 26, GOLDEN, .54);
}
let big, bigTex;
const slab = (w, h) => once("slab" + w + "," + h, () => { const c = mk(w, h), k = c.getContext("2d"); k.fillStyle = "rgba(0,0,0,.95)"; k.beginPath(); k.roundRect(5, 5, w - 10, h - 10, 34); k.fill(); k.lineWidth = 8; k.strokeStyle = "rgb(150,150,160)"; k.stroke(); return HSD.addTex(w, h, new Uint8Array(k.getImageData(0, 0, w, h).data.buffer)); });
const say2 = (t, x, yy, w, col, sc, al) => text(t, x, yy, w, {sc: sc || .56, col, z: 17.8, al}), GREY = [.8, .8, .8, 1], GOLDEN = [.86, .68, .3, 1], WHITE = [.95, .95, .95, 1];
function keepPage() {   // a change tried, and shown: it stays only on a yes
  const left = max(0, KEEP - S.keep.t), n = "" + ceil(left / 60), c = ink(n), tx = pic["count" + n] = pic["count" + n] || (() => { const im = tinted(c.c, "#ffcb4b"); return HSD.addTex(im.width, im.height, new Uint8Array(im.getContext("2d").getImageData(0, 0, im.width, im.height).data.buffer)); })();
  flat(slab(960, 360), 0, -5.6, 9.6, 3.6, [1, 1, 1, 1], {rgb: 1}); say2("Keep this change?", -9, -2.75, 18, WHITE, .7); const b = S.keep.t % 60 < 10 ? 1 + .12 * (1 - S.keep.t % 60 / 10) : 1; flat(tx, 0, -5.35, c.w * .062 * b, .85 * b, [1, 1, 1, 1], {rgb: 1});
  flat(-1, 0, -6.75, 6, .06, [.3, .3, .3, 1]); flat(-1, -6 + 6 * left / KEEP, -6.75, 6 * left / KEEP, .12, [1, .8, .3, 1]); say2("A: Keep   B: Undo", -9, -7.6, 18, GOLDEN, .6);
}
function over() {   // what lies on a section, menu or full screen: the dark of a new mode, its question, the details
  if (S.dark < DARK_FOR) { flat(-1, 0, 0, 20, 15, [0, 0, 0, 1]); return; } if (S.keep) { if (!S.full) keepPage(); return; } if (S.about) aboutPage();
}
const cells = L => { const n = L.filter(r => !r.tool).length, tool = n < L.length, w = min(3.7, (tool ? 22.2 : 25.4) / n), mid = tool ? min(0, 8.9 - n * w / 2) : 0; return L.map((r, i) => r.tool ? [11.3, 3.7] : [mid + (i - (n - 1) / 2) * w, w]); };
function fullPage() {
  const W = 1280, H = 960, e = KIT.scenes[M].cam.eye, z = 17.65, hh = Math.tan(KIT.scenes[M].cam.p[0] * PI / 360) * (e[2] - z) * 1.002, hw = hh * 4 / 3, id = SECTIONS[S.sec][0], r = S.row, L = live(id), i = L.indexOf(r);
  if (S.at < 6) return panel(inner(99), {hide: NOBAY}); if (!big) { big = mk(W, H); bigTex = HSD.addTex(W, H, null); } const g = big.getContext("2d");
  const held = S.grab && RISKY.has(r.id), q = [r.v, r.e]; if (held) r.v = r.e = S.from; PAINT[id](g, W, H); if (held) [r.v, r.e] = q;   // a risky one is tried when A is pressed, not on the way
  if (S.dark < DARK_FOR) { g.fillStyle = "#000"; g.fillRect(0, 0, W, H); }
  refresh(bigTex, big); flat(bigTex, e[0], e[1], hw, hh * MO.rise(S.at - 6), [1, 1, 1, 1], {rgb: 1}); if (S.dark < DARK_FOR || S.at < 12 || S.about) return; const o = MO.rise(S.at - 12);
  if (S.keep) return keepPage();
  if (S.hide) return; flat(slab(1420, 500), 0, -6, 14.2, 5 * o, [1, 1, 1, 1], {rgb: 1}); if (o < 1) return;
  flat(side(SECTIONS[S.sec][1].toUpperCase()), 0, -1.75, 3.1, .37, [1, .82, .36, 1]); more2(-3.9, 0, -1.75); more2(3.9, 1, -1.75);
  const sel = 1.06, nudge = 2.4 * MO.shiver(S.no); cells(L).forEach(([x, w], j) => {   // every setting's object, side by side
    const p = L[j], on = p === r, F = within(p, [x - w / 2 + .15, x + w / 2 - .15, -5.02, -2.72], .6), s = F.s * (on ? S.grab ? HELD : sel : 1); S.now = p; solidAt(model(p), F.x - s * F.mx + (on ? nudge : 0), F.y - s * F.my, s, (on ? 1 : S.grab ? .3 : .55) * (locked(p) ? .55 : 1)); S.now = null; if (on) aim([x - w / 2 + .06, x + w / 2 - .06, -5.2, -2.55]); });
  cursor(); const ti = L.findIndex(p => p.tool); if (ti >= 0) { const [x, w] = cells(L)[ti]; flat(-1, x - w / 2 - .3, -3.85, .04, 1.2, [.4, .4, .4, 1]); say2("Test only", x - 2.5, -1.35, 5, [.6, .85, .95, 1], .42); }
  const X = -9.6, s = min(.72, (S.grab ? 2.75 : 3.6) / wordHalf(r)); flat(side(r.side), X, -6.15, 3.3, .39, [.9, .9, .9, 1]); lamp(r, X, -7.25, s, 1, undefined, 3.7 / wordHalf(r) / s); gauge(r, X, -8.2, 2.6, 1); if (S.grab) hands(X, -7.25, s);
  const film0 = id === "sync"; if (film0) { filmstrip(); flat(filmTex, -.9, -7.1, 4.4, 1.12, [.9, .9, .9, 1], {rgb: 1}); }
  const told = LINES[id]().filter(Boolean); told.forEach((t, j) => say2(t, film0 ? 4 : -4.6, -5.7 - j * .88, film0 ? 9.7 : 18, /not work/.test(t) ? [1, .55, .4, 1] : GREY, .46, 0));
  say2(locked(r) ? (r === R.beam ? "A CRT does this by itself." : "The CRT sets this.") : r.say(r), -13.4, -8.55, 26.8, GREY, .56);
  const d = doing(r); say2((d ? d + "   " : "") + (S.grab ? "START: Hide" : "X: Details   Y: Menu   L, R: Section   START: Hide"), -13.4, -9.65, 26.8, GOLDEN, .54);
}
function apply(r) { if (asks(r) && r.v !== S.from) { S.dark = 0; S.keep = {r, from: S.from, size: S.size, t: 0}; } }   // the display starts again, dark for a moment
function back(r, v, size) { change(r, v, -1); if (r !== R.window && size < R.window.n) { R.window.v = R.window.e = size; R.window.k = 99; } }   // the window's size as it was, too
function undo() { const k = S.keep; S.keep = null; back(k.r, k.from, k.size); k.r.k = 99; k.r.e = k.r.v; S.dark = 0; if (k.r.sec === "sync") count(); if (!live().includes(S.row)) S.row = live()[0]; }
function enter(i) { S.sec = i; const id = SECTIONS[i][0]; S.row = live(id)[0]; S.on = 0; S.no = 99; S.hide = false; S.ring = 0; S.top = S.roll = undefined; S.shut = pc() && R.beam.v ? 1 : 0; S.wa = undefined; count(); return id; }
function whole2(on) { S.full = on; S.at = 0; S.visit++; S.hide = false; S.on = 0; count(); const L = live(); if (!L.includes(S.row)) S.row = S.row === R.load ? R.tear : R.sync; }   // the same setting, on the menu or over the whole screen
function filmstrip() {   // time running left: the screen's flips above, the game's frames below, and what is left between them is the latency
  const g = film.getContext("2d"), W = 1040, H = 260, v = tv() ? 3 : R.sync.v, st = 230, o = -(T * 2 % (st * 4)), late = v === 3 ? 1 : v === 2 ? R.vrrdelay.e : 0; g.clearRect(0, 0, W, H); g.fillStyle = "#000"; g.beginPath(); g.roundRect(3, 3, W - 6, H - 6, 46); g.fill(); g.save(); g.clip();
  g.drawImage(tinted(ink("SCREEN").c, "#777"), 34, 24, 130, 26); g.drawImage(tinted(ink("GAME").c, "#777"), 34, 210, 92, 26); if (S.full) g.drawImage(tinted(ink("DRAWING").c, "#777"), 860, 24, 146, 26);
  for (let i = 0; i < 9; i++) { const j = i, drift = v === 0 ? (j * 53 % 190) : v === 2 ? 26 * sin(j * 1.57) : 0, x = o + i * st + (v === 2 ? drift : 0), w = 96 + ((floor(T * 2 / (st * 4)) * 4 + i) % 4 === 1 ? LOADS[R.load.v] * 8 : 0), extra = tv() ? [0, 1, 2, 4][R.room.v] : 0, slack = tv() ? 8 + R.budget.v * 12 + R.wait.e * 1.5 : 14, b = v === 0 ? o + i * st + drift : x + lerp(16, st - w - slack - extra * 14, late);
    g.fillStyle = "#e9e9e9"; g.fillRect(x - 4, 62, 8, 78); g.beginPath(); g.moveTo(x - 20, 62); g.lineTo(x + 20, 62); g.lineTo(x, 88); g.fill();
    g.fillStyle = "rgba(190,40,34,.8)"; const e = x + st + (v === 2 ? 26 * sin((j + 1) * 1.57) - drift : 0), wt = v === 0 ? 0 : max(0, e - (b + w + extra * 14)); if (wt > 1) g.fillRect(b + w + extra * 14, 172, wt, 8);
    for (let q = 0; q < extra; q++) { g.fillStyle = "rgb(110,84,34)"; g.beginPath(); g.roundRect(b + q * 14, 148, 11, 54, 4); g.fill(); } g.fillStyle = "rgb(214,168,62)"; g.beginPath(); g.roundRect(b + extra * 14, 148, w, 54, 10); g.fill(); }
  g.restore(); g.lineWidth = 8; g.strokeStyle = "#fff"; g.beginPath(); g.roundRect(5, 5, W - 10, H - 10, 44); g.stroke(); refresh(filmTex, film);
}
M_.shape = k => {   // the picture in its own frame; its controls stand where they pull
  const L = live("shape"), W = [R.wide.v ? 16 / 9 : 73 / 60, 73 / 60, 4 / 3, 16 / 9, 2.02], A = R.aspect, h = 6.5 * k, t = tv(), a0 = t && !mist() ? 4 / 3 : W[A.v]; S.wa = move("wa" + S.visit, a0, 5, MO.rise); const a = crt() ? 4 / 3 : S.wa, w = h * a, y = t ? 2.7 : 1.1;
  const g = dynCanvas.getContext("2d"), see = lerp(73 / 60, 16 / 9, R.wide.e), sw = SH * see, sx = SW / 2 - sw / 2 - 0; g.fillStyle = "#000"; g.fillRect(0, 0, FW, SH);
  if (t) { const ww = SW * R.width.e / 100, x = (SW - ww) / 2 + R.hpos.e * 1.6, yy = R.vpos.e * 1.9; g.drawImage(art, sx, 0, sw, SH, x, yy, ww, SH); } else g.drawImage(art, sx, 0, sw, SH, 0, 0, SW, SH); refresh(dyn, dynCanvas);
  const grab = [R.aspect, R.width].includes(S.row), u = 1 / 1.17, P = [[cut(w * u + .3, .5, .9), [0, (h / 2 + .25) * u, 0]], [cut(w * u + .3, .5, .9), [0, -(h / 2 + .25) * u, 0]], [bar(1, 1, .1, DARK), [0, 0, -.3], null, [w * u, h * u, 1]]];
  for (const d of [-1, 1]) P.push([cut(.5, h * u + 1, 1.1), [d * (w / 2 + .25) * u, 0, 0]], [once("grip", () => solid([[0, -.45], [.62, 0], [0, .45]], .5, .08, RED)), [d * ((w / 2 + .55) * u + (grab ? .35 * out1(S.row) : 0)), 0, .3], [0, 0, d < 0 ? PI : 0], grab ? [.8, 1.7, 1] : [.4, 1.1, 1]]);
  solidAt({p: P}, 0, y, 1, 1); flat(dyn, 0, y, w / 2, h / 2, [.92, .92, .92, 1], {uv: [0, 0, SW / FW, 1], rgb: 1, z: 18.3});
  const at5 = {aspect: tall(-11, t ? 2.6 : .8, .7), width: tall(-11, 2.6, .7), wide: tall(11, t ? 2.6 : .8, .7), hpos: flatp(-13.7, -4.95, .55, 13), vpos: flatp(.7, -4.95, .55, 13)};
  if (mist()) { at5.aspect = tall(-11.2, 5.2, .45); at5.width = tall(-11.2, -.2, .45); }
  L.forEach(r => part(r, at5[r.id]));
};
M_.picture = k => {   // a ring of objects: up and down turn it, the one in front is set
  const L = live("picture"), n = L.length, i = L.indexOf(S.row) < 0 ? 0 : L.indexOf(S.row); if (S.ringI === undefined || S.ringV !== S.visit) { S.ringI = i; S.ringV = S.visit; S.ringN = i; } if (S.ringI !== i) { S.ringN += ((i - S.ringI) % n + n * 1.5) % n - n / 2; S.ringI = i; } S.ring = move("ring" + S.visit, S.ringN, 10, MO.turn);   // the dial's curve
  const at = L.map((r, j) => { const a = (j - S.ring) / n * 2 * PI; return {r, a, c: cos(a)}; }).sort((p, q) => p.c - q.c), put = q => { const s = lerp(.3, .74, (1 + q.c) / 2) * k, x = 11.2 * sin(q.a), y = lerp(1.9, -1.67, (1 + q.c) / 2), F = within(q.r, [-3.25, 3.25, -4.2, .9], .74), size = F.s * s / .74, on = q.r === S.row ? 1 : lerp(.16, .62, (1 + q.c) / 2); S.now = q.r; solidAt(model(q.r), x - size * F.mx, y - size * F.my, size, on * (locked(q.r) ? .55 : 1) * (S.grab && q.r !== S.row ? .5 : 1)); S.now = null; if (q.c > .2 && q.r !== S.row) { flat(side(q.r.side), x, y - 2.5 * s - .55, 2.4, .31, [.45, .45, .45, 1]); lamp(q.r, x, y - 2.5 * s - 1.25, .5, .5); } };
  at.filter(q => q.c < -.2).forEach(put); const r = S.row.sec === "picture" ? S.row : L[0];
  framed(g => { const f = locked(r) ? null : FX[r.id]; if (f) f(g, r); else if (r === R.resolution) FX.resolution(g, {v: 1}); else FX.aa(g, {v: 0}); }); const d = 24 * (1 - k); flat(setTex, d, 4.85, 6.7, 3.46, [.9, .9, .9, 1], {rgb: 1});
  at.filter(q => q.c >= -.2).forEach(put);
  if (r === S.row && S.page === "picture") { flat(side(r.side), 0, -6.6, 3.2, .38, [.85, .85, .85, 1]); const LS = min(.84, (3.4 - (r.n === 2 ? .12 : .95)) / wordHalf(r)); lamp(r, 0, -4.85, LS, 1, undefined, 3.4 / wordHalf(r) / LS); gauge(r, 0, -5.85, 2.8, 1); aim([-3.5, 3.5, -7.1, 1.05]); if (S.grab) hands(0, -4.85, LS); else { more2(-4.1, 0, -2.5); more2(4.1, 1, -2.5); } }
};
M_.motion = k => {   // a television: its picture, its power switch, and a shutter that rolls up off the knobs
  const L = live("motion"), o = S.shut = move("shut" + S.visit, pc() && R.beam.v ? 1 : 0, 10, f => clamp(f / 10, 0, 1)), lift = 32 * (1 - k), u = 1 / 1.17, B = (w, h, d, x, y, z, c) => [cut(w * u, h * u, d, c), [x * u, y * u, z || 0]];
  solidAt({p: [B(27, .45, 1, 0, 7.45, 0), B(27, .45, 1, 0, -6.7, 0), B(.45, 14.2, 1, -13.3, .37, 0), B(.45, 14.2, 1, 13.3, .37, 0), B(.4, 13.8, .9, 1.9, .37, 0), B(14.8, .35, .9, -5.7, -1.95, 0), B(14.8, 9, .1, -5.7, 2.7, -.3, DARK), B(11, 13.8, .1, 7.6, .37, -.3, [9, 9, 12]), B(14.8, 4.4, .1, -5.7, -4.3, -.3, [9, 9, 12])]}, lift, 0, 1, 1);
  flat(-1, 7.6 + lift, .37, 5.35, 6.7, [.03, .03, .05, 1]); flat(-1, -5.7 + lift, -4.3, 7.15, 2.05, [.03, .03, .05, 1]);
  const g = dynCanvas.getContext("2d"); g.clearRect(0, 0, FW, SH); if (R.lcd.when() && S.row === R.lcd) FX.lcd(g, R.lcd); else FX.beam(g, tv() ? {v: 0} : R.beam); refresh(dyn, dynCanvas); flat(dyn, -5.7 + lift, 2.72, 7.1, 4.3, [.92, .92, .92, 1], {uv: [0, 0, SW / FW, 1], rgb: 1});
  part(R.beam, {x: -10.9, y: -4.4, s: .58, lx: -4, ly: -4.6, ls: .85, nx: -4, ny: -3.1, gx: -4, gy: -5.9, box: [-12.8, 1.35, -6.3, -2.4]});
  const c = gl.canvas, X = v => round((320 + v * 18.9) * c.width / 640), Y = v => round(c.height * (1 - (241 - v * 18.7) / 480)); gl.enable(gl.SCISSOR_TEST); gl.scissor(X(2.15), Y(-6.35), X(13) - X(2.15), Y(7.15) - Y(-6.35));
  if (o > .05) L.filter(r => r !== R.beam).forEach((r, j) => part(r, Object.assign(tall([4.85, 10.3][j % 2], 4.85 - floor(j / 2) * 4.5, .36), {nw: 2.45, box: [[2.3, 7.75][j % 2], [7.4, 12.85][j % 2], 2.72 - floor(j / 2) * 4.5, 6.98 - floor(j / 2) * 4.5]})));
  if (o < .99) { const P = []; for (let i = 0; i < 13; i++) P.push(B(11, 1.02, .4, 7.6, 6.9 - i * 1.08 + o * 15, .4, [128, 104, 52])); P.push(B(3, .5, .8, 7.6, 6.9 - 12.1 * 1.08 + o * 15, .6, RED)); solidAt({p: P}, lift, 0, 1, .85); } gl.disable(gl.SCISSOR_TEST);
};

// ---- drawing
const panel = (f, o) => KIT.model(M, "MenMainPanel_Top", Object.assign({f: 0, jf: Object.assign({4: T % 800, 41: f}, o && o.bay)}, o));
function more(y, up, x) {   // the balance's arrow, small: there are more that way
  const so = KIT.scenes[M].models.MenMainConSo_Top, q = MO.pulse(T);
  HSD.draw(made.more = made.more || [joint(-1, [0, 0, 0], [so[13].d[0]])], {f: 0, t: [x, y, 17.4], s: [.34 * q, .7 * q, 1], jr: {0: [0, 0, up ? -PI / 2 : PI / 2]}, tint: [1, 1.9, .7, 1]});
}
const more2 = (x, right, y) => HSD.draw(made.more = made.more || [joint(-1, [0, 0, 0], [KIT.scenes[M].models.MenMainConSo_Top[13].d[0]])], {f: 0, t: [x, y, 17.8], s: [.34 * MO.pulse(T), .7 * MO.pulse(T), 1], jr: {0: [0, 0, right ? PI : 0]}, tint: [1, 1.9, .7, 1]});
const two = (a, b) => { text(a, -9.45, -7.92, 18.9, {sc: .7}); text(b, -9.45, -9.03, 18.9, {sc: .7, col: [.86, .68, .3, 1]}); };
const does = r => { const s = doing(r); return S.grab ? s : r === R.tear ? "A: Start   X: Details" : (s ? s + "   " : "") + "Y: Full screen   X: Details"; }, doing = r => locked(r) ? "" : S.grab ? "Stick: Move   A: Done   B: Undo" : r === R.mister ? (r.v ? "A: Automatic" : "A: Look") : r.n === 2 ? "A: " + (r.words[0] === "OFF" ? "On / Off" : r.words.join(" / ")) : "A: Change";
const inner = t => t < 50 ? 3600 + t : loop(t - 50, 3700, 3799, 3720), NOBAY = new Set([60, 65, 70, 71, 72, 73, 74, 75, 76]);
function section(id, k) { const rowsOf = live(id); M_[id](k); }
function screenPage() {   // a section
  const [id, title] = SECTIONS[S.sec]; panel(inner(S.at), {hide: S.at < 10 ? PAGEONLY : NOBAY, bay: bay(S.at), im: {84: KIT.pictures.titleVideo, 85: KIT.pictures["title" + title]}});
  S.boxes = {}; section(id, MO.slide(S.at - 2)); cursor(); const line = locked(S.row) ? (S.row === R.beam ? "A CRT does this by itself." : "The CRT sets this.") : S.row.say(S.row); does(S.row) ? two(line, does(S.row)) : say(line);
}

const PLATES = [0, 1, 2, 4, 5];
function plates(t, start, hover, since, pictures) {   // MenMainConTop_Top's plates (their frame is the number of rows), a MenMainCursor_Top on each
  const m = KIT.scenes[M].models.MenMainConTop_Top, jf = {3: start + Math.min(19, t)}, own = !!pictures, at50 = own ? 1400 : 1300 + 50 * PLATES[hover], gone = start === 340 || start === 380;
  for (let k = 4; k < 14; k++) jf[k] = 5; jf[14] = loop(gone ? 60 : Math.min(t, since[hover]), at50, at50 + 49, at50 + 20);
  const o = {f: 0, jf, hide: new Set(gone ? [14] : []), im: own ? {40: drawing(SECTIONS[hover][0])} : undefined}, at = HSD.pose(m, o).X; HSD.draw(m, o);
  const cur = KIT.scenes[M].models.MenMainCursor_Top, label = cur[3].d[0].tex[0];
  for (let k = 0; k < 5; k++) {
    const on = k === hover, frame = 80 + 2 * PLATES[k], ti = label.an.tr.filter(q => q.t === 1).map(q => HSD.ev(q.k, frame) | 0)[0], n = since[k], hide = new Set(on ? [11] : [11, 9]); if (!on || n > 10) hide.add(9);
    HSD.draw(cur, {f: 0, root: at[4 + k], hide, im: {3: own ? pictures[k] : k === 2 ? KIT.pictures.labelVideo : label.tb[ti + ",0"]}, jf: {2: (on ? 50 : 0) + T % 50, 3: on ? 1 : 0, 4: on ? loop(n, 50, 250, 50) : Math.min(49, n), 9: Math.min(10, n)}});
  }
}
const sectionPlates = () => SECTIONS.map(s => KIT.pictures["label" + s[1]]);
// The window on the right is the panel's own (joints 60 and 74); in it the plates' joint 40, a white line drawing of the page to come.
// Its frame and its row of icons are Screen Display's, off the disc; what is inside is drawn here, a pixel a line, dim where Melee dims.
function drawing(id) {
  return once("next" + id, () => {
    const [w, h, px] = KIT.pixels[KIT.scenes[M].models.MenMainConTop_Top[40].d[0].tex[0].tb["6,0"]], c = mk(w, h), g = c.getContext("2d"), d = g.createImageData(w, h); d.data.set(px); g.putImageData(d, 0, 0); g.clearRect(6, 18, w - 12, h - 24);
    const W = "#fff", D = "rgba(255,255,255,.42)", B = (x, y, a, b, col, t) => { g.strokeStyle = col || W; g.lineWidth = t || 1; const o = (t || 1) % 2 / 2; g.strokeRect(x + o, y + o, a - 2 * o, b - 2 * o); }, F = (x, y, a, b, col) => { g.fillStyle = col || W; g.fillRect(x, y, a, b); };
    const P = (col, ...p) => { g.fillStyle = col; g.beginPath(); p.forEach(q => g.lineTo(...q)); g.fill(); }, C = (x, y, r, col, t) => { g.strokeStyle = col || W; g.lineWidth = t || 1; g.beginPath(); g.arc(x, y, r, 0, 7); g.stroke(); };
    const arrow = (x, y, s, col) => { F(s > 0 ? x : x - 6, y - 1, 6, 3, col); P(col || W, [x + 6 * s, y - 4.5], [x + 11 * s, y + .5], [x + 6 * s, y + 5.5]); };
    const plate = (word, x, y, a, col) => { g.fillStyle = col || W; g.beginPath(); g.roundRect(x, y, a, 9, 2); g.fill(); g.globalCompositeOperation = "destination-out"; g.drawImage(ink(word).c, x + 3, y + 2, a - 6, 5); g.globalCompositeOperation = "source-over"; };
    const gear = (x, y, r, n, col) => { g.strokeStyle = col || W; g.lineWidth = 1.5; g.beginPath(); for (let i = 0; i <= n * 4; i++) { const a = i / n / 2 * PI, q = i % 4 < 2 ? r : r - 4; g.lineTo(x + q * cos(a), y + q * sin(a)); } g.stroke(); C(x, y, r * .55, col); C(x, y, 3, col); };
    ({
      screen() {   // the monitor, changed for a television: two cards and the arrows between them, as Screen Display's own
        B(11, 23, 44, 70, W, 2); B(73, 23, 44, 70, D, 2);
        B(16, 34, 34, 24, W, 2); F(30, 58, 6, 4); F(24, 62, 18, 2); B(20, 38, 15, 11); F(20, 38, 15, 3); plate("PC", 20, 78, 26);
        B(78, 38, 34, 26, D, 2); B(82, 42, 19, 18, D); C(107, 45, 2.5, D); C(107, 53, 2.5, D); g.strokeStyle = D; g.lineWidth = 1; g.beginPath(); g.moveTo(88, 28); g.lineTo(94, 38); g.lineTo(101, 28); g.stroke(); plate("CRT", 81, 78, 28, D);
        arrow(58, 42, 1); arrow(70, 74, -1);
      },
      sync() {   // the two wheels, and the film with its flips
        gear(48, 43, 20, 12); gear(80, 48, 13, 8, D); B(10, 72, 108, 21, W, 2); for (let i = 0; i < 5; i++) { P(W, [16 + i * 21, 75], [22 + i * 21, 75], [19 + i * 21, 80]); F(23 + i * 21, 84, 11, 5, D); } F(12, 81, 104, 1, D);
      },
      shape() {   // the picture, and how far it can be pulled
        B(40, 32, 48, 42, W, 2); B(44, 36, 40, 34, D); g.setLineDash([3, 2]); B(24, 32, 80, 42, D); g.setLineDash([]); arrow(35, 52, -1); arrow(93, 52, 1); F(28, 86, 72, 1); F(63, 82, 3, 9); for (let i = 0; i < 7; i++) F(28 + i * 12, 84, 1, 5, D);
      },
      picture() {   // the ring: a stair and a chequered tile behind, Melee's cube in front
        g.strokeStyle = D; g.lineWidth = 1; g.beginPath(); g.ellipse(64, 54, 45, 17, 0, 0, 7); g.stroke(); for (const [x, y, r] of [[25, 46, 13], [103, 46, 13], [64, 60, 25]]) { g.globalCompositeOperation = "destination-out"; g.beginPath(); g.arc(x, y, r, 0, 7); g.fill(); g.globalCompositeOperation = "source-over"; }
        C(25, 46, 13, D); C(103, 46, 13, D); C(64, 60, 25, W, 2); g.strokeStyle = D; g.beginPath(); for (const q of [[17, 53], [17, 49], [22, 49], [22, 45], [27, 45], [27, 41], [33, 41], [33, 53], [17, 53]]) g.lineTo(q[0] + .5, q[1] + .5); g.stroke(); for (let i = 0; i < 4; i++) for (let k = 0; k < 4; k++) if ((i + k) % 2) F(95 + i * 4, 38 + k * 4, 4, 4, D);
        B(50, 54, 20, 20); B(53, 57, 14, 14); B(56, 60, 8, 8); g.strokeStyle = W; g.beginPath(); g.moveTo(50.5, 54); g.lineTo(58.5, 46.5); g.lineTo(78, 46.5); g.lineTo(70, 54); g.moveTo(77.5, 46.5); g.lineTo(77.5, 66); g.lineTo(70, 73.5); g.stroke(); arrow(36, 90, -1); arrow(92, 90, 1);
      },
      motion() {   // the television: the beam's line down its picture, the knobs beside it
        B(9, 23, 110, 71, W, 2); B(14, 28, 60, 46, W); F(15, 52, 58, 2); for (let i = 0; i < 6; i++) F(15, 49 - i * 4, 58, 1, `rgba(255,255,255,${.5 - i * .075})`); plate("ON", 34, 80, 20); F(79, 25, 1, 67, D);
        for (let i = 0; i < 6; i++) { const x = 89 + i % 2 * 19, y = 36 + floor(i / 2) * 22, a = -2.4 + i * .8; C(x, y, 6, i ? D : W); g.strokeStyle = i ? D : W; g.beginPath(); g.moveTo(x, y); g.lineTo(x + 5 * cos(a), y + 5 * sin(a)); g.stroke(); F(x - 5, y + 9, 11, 2, i ? D : W); }
      },
    })[id]();
    return HSD.addTex(w, h, new Uint8Array(g.getImageData(0, 0, w, h).data.buffer));
  });
}
const PAGEONLY = new Set([65, 70, 71, 72, 73, 75, 76]), bay = t => { const f = t < 50 ? 850 + t : loop(t - 50, 900, 999, 920); return {60: f, 74: f}; };   // the window shuts in 10 frames and opens in 10 when the menu changes
const window_ = (from, t) => ({hide: from && t < 10 ? NOBAY : PAGEONLY, bay: bay(t)});   // from: a page without a window, so it only opens
function videoList() { panel(inner(S.back ? 90 + S.at : S.at), Object.assign(window_(S.back, S.at), {im: {85: KIT.pictures.titleVideo}})); plates(S.at, S.back ? 360 : 320, S.sec, S.since, sectionPlates()); say(SECTIONS[S.sec][2]); }
function options() { const t = S.at; panel(t < 50 ? 3650 + t : loop(t - 50, 900, 999, 920), t < 50 ? Object.assign(window_(false, t), {im: {85: KIT.pictures.titleVideo}}) : {}); plates(t, 360, S.hover, S.since); say(OPTIONS[S.hover]); }
function leaving() {   // the page just left, for the frames its going takes
  const t = S.outAt; if (S.out === "options" && t < 20) plates(t, 340, 2, [999, 999, 999, 999, 999]);
  else if (S.out === "video" && t < 20) plates(t, S.page === "options" ? 380 : 340, S.sec, [999, 999, 999, 999, 999], sectionPlates());
  else if (M_[S.out] && t < 6) { section(S.out, 1 - MO.leave(t)); want = null; }
}

// ---- what the buttons do
function open(page, back) { S.out = S.page; S.outAt = 0; S.page = page; S.at = 0; S.cool = 5; S.back = !!back; S.visit = (S.visit || 0) + 1; S.on = 99; S.box = null; S.grab = null; S.since.fill(999); }
function set(r, v, d) {
  if (v === r.v) return; if (r.id === "scan") r.from = [0, -PI / 2, PI / 2, 0, PI][r.v]; if (r === R.output) { S.was.set = r.v; S.setAt = 0; } r.f = r.e; r.v = v; r.k = 0; r.way = d; if (r.id === "beam" || r.id === "sync") R.flip.k = 99;
}
function press(b) {
  if (S.cool > 0) return; const ud = b === "up" || b === "down";
  if (S.page === "options") {
    if (S.at < 20) return; if (ud) { S.since[S.hover] = 0; S.hover = (S.hover + (b === "up" ? 4 : 1)) % 5; S.since[S.hover] = 0; }
    if ((b === "a" || b === "start") && S.hover === 2) { S.sec = 0; open("video"); } return;
  }
  if (S.page === "video") {
    if (b === "b") { S.hover = 2; return open("options", 1); } if (S.at < 20) return;
    if (ud) { S.since[S.sec] = 0; S.sec = (S.sec + (b === "up" ? 4 : 1)) % 5; S.since[S.sec] = 0; }
    if (b === "a" || b === "start") { S.full = false; open(enter(S.sec)); } return;
  }
  const r = S.row, dir = {left: [-1, 0], right: [1, 0], up: [0, 1], down: [0, -1]}[b];
  if (S.at < 16 || S.dark < DARK_FOR && b !== "b") return;
  if (S.keep) { if (b === "a" || b === "start") S.keep = null; else if (b === "b") undo(); return; }
  if (S.about) { if (b === "b" || b === "x") S.about = false; else if (dir) { const L = live(); S.row = L[(L.indexOf(r) + (dir[0] || -dir[1]) + L.length) % L.length]; S.on = 0; } return; }
  if (b === "start" && S.full) { S.hide = !S.hide; return; }
  if (S.grab) {   // held: the stick works the part; A leaves it there, B puts it back
    if (b === "a" || b === "start") { S.grab = null; S.tap = 0; return apply(r); } if (b === "b") { back(r, S.from, S.size); S.grab = null; return; }
    if (!dir || S.did === T) return; S.run = T - S.ran <= 6 && S.runB === b ? S.run + 1 : 0; S.ran = S.did = T; S.runB = b;
    const d = dir[0] || dir[1] * (r.up || 1), fast = r.lo !== undefined && S.run > 8 ? 3 : 1, v = r.lo !== undefined ? clamp(r.v + r.step * d * fast, r.lo, r.hi) : clamp(r.v + d, 0, r.n - 1); if (v === r.v) S.no = 0; else { change(r, v, d); if (r.sec === "sync") count(); } return;
  }
  if (b === "b") { if (S.hide) { S.hide = false; return; } return S.full ? whole2(false) : open("video", 1); }
  if (b === "x") { S.about = true; S.hide = false; return; } if (b === "y") return whole2(!S.full);
  if (!S.full && (b === "l" || b === "r")) return;
  if (b === "l" || b === "r") { S.page = enter((S.sec + (b === "r" ? 1 : 4)) % 5); return; }
  const L = live(), i = L.indexOf(r); if (dir && !S.full) { const to = toward(r, dir); if (to && to !== r) { S.row = to; S.on = 0; } return; } if (dir) { S.hide = false; S.row = L[(i + (dir[0] || -dir[1]) + L.length) % L.length]; S.on = 0; S.no = 99; return; }
  if (locked(r)) { S.no = 0; return; } if (r === R.tear) return whole2(true);
  S.from = r.v; S.size = R.window.v; if (r.n === 2) { change(r, 1 - r.v, r.v ? -1 : 1); if (r.sec === "sync") count(); return apply(r); } S.grab = r; S.tap = 0; r.way = 0;
}
// the part the stick points at: the nearest that way, straight ahead before off to the side; past the last one, round to the far side
function toward(r, [dx, dy]) {
  const L = live(), n = L.length, i = L.indexOf(r); if (r.sec === "picture") return L[(i + (dx || -dy) + n) % n];
  if (r.sec === "screen") return dy ? L[(i - dy + n) % n] : null;   // one column, that rolls when it is long
  const me = S.boxes[r.id]; if (!me) return L[0]; const mid = (b, k) => (b[2 * k] + b[2 * k + 1]) / 2, a = dx ? 0 : 1, o = 1 - a, s = dx || dy; let best = null, far = null;
  for (const q of L) { const b = S.boxes[q.id]; if (q === r || !b) continue; const along = (mid(b, a) - mid(me, a)) * s, side = max(0, max(b[2 * o], me[2 * o]) - min(b[2 * o + 1], me[2 * o + 1])), off = abs(mid(b, o) - mid(me, o));
    const beyond = s > 0 ? b[2 * a] - me[2 * a + 1] : me[2 * a] - b[2 * a + 1];
    if (beyond > -.6) { const w = along + side * 3 + off * .3; if (!best || w < best[0]) best = [w, q]; } else if (along < -1 && side < .2) { const w = along + off * .3; if (!far || w < far[0]) far = [w, q]; } }
  return (best || far || [])[1];
}
function change(r, v, d) {
  const size = sizes()[R.window.v]; set(r, v, d);
  if (r === R.aspect || r === R.wide) { const s = sizes(); R.window.n = s.length; R.window.f = R.window.e; R.window.k = 0; R.window.v = s.reduce((k, q, i) => abs(q[1] - size[1]) < abs(s[k][1] - size[1]) ? i : k, 0); }   // the size nearest in height, as in our settings
}
return {
  S, ROWS, R, press, live, SECTIONS,
  tick() {
    T++; S.at++; S.dark++; if (R.load.v && !(S.full && S.page === "sync")) R.load.v = R.load.e = R.load.f = 0; if (S.keep && S.dark > DARK_FOR && ++S.keep.t >= KEEP) undo(); if (S.full && S.page === "sync" && S.count) loaded(); S.outAt++; S.setAt++; S.no++; S.tap++; S.on++; if (S.cool) S.cool--; for (let k = 0; k < 5; k++) S.since[k]++;
    for (const r of ROWS) { r.k++; const a = r.k >= took(r) ? 1 : along(r); r.e = a >= 1 || r.f === undefined ? r.v : lerp(r.f, r.v, a); }
  },
  draw() {
    S.n = clamp(T - (S.last || 0), 0, 60); S.last = T; if (!KIT.scenes[M].full) setup();
    gl.clearColor(0, 0, 25 / 255, 1); gl.clear(gl.COLOR_BUFFER_BIT);
    KIT.model(M, "MenMainBack_Top", {f: T % 800});
    if (S.page === "options") options(); else if (S.page === "video") videoList(); else { S.full ? fullPage() : screenPage(); over(); }
    if (S.outAt < 20) leaving();
  },
};
})();
