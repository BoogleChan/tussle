// SPDX-License-Identifier: GPL-2.0-or-later
// The main menu with Online Play between 1-P Mode and VS. Mode, and the online page (mnmain.c: MenMainConTop_Top's plates
// and preview on MenMainPanel_Top over MenMainBack_Top). Frames are the game's own; Online Play borrows 1-P Mode's.
// What is new: the list in the preview, the page's color, and the title in Melee's letters.
"use strict";
const MOCKUP = (() => {
const M = "menu", loop = (t, a, b, l) => t <= b - a ? a + t : l + (t - (b - a)) % (b - l);
// light: the point light's color (vanilla's five: mn_804D4B50); card: the tint of the preview's card (joint 15's material)
const COLORS = {
  pink: {name: "Pink", light: [255, 70, 170], card: [1, .45, .8]},
  rose: {name: "Rose", light: [255, 60, 110], card: [1, .5, .65]},
  magenta: {name: "Magenta", light: [235, 50, 235], card: [1, .45, 1]},
  lavender: {name: "Lavender", light: [200, 150, 255], card: [.88, .72, 1]},
  sky: {name: "Sky", light: [60, 180, 255], card: [.4, .8, 1]},
  aqua: {name: "Aqua", light: [20, 215, 205], card: [.3, 1, .85]},
  mint: {name: "Mint (chosen)", light: [120, 255, 190], card: [.6, 1, .8]},
  lime: {name: "Lime", light: [160, 235, 20], card: [.75, 1, .35]},
  orange: {name: "Orange", light: [255, 125, 20], card: [1, .6, .25]},
  peach: {name: "Peach", light: [255, 165, 125], card: [1, .75, .6]},
  silver: {name: "Silver", light: [205, 210, 225], card: [.85, .88, 1]},
  white: {name: "White", light: [255, 255, 255], card: [1, 1, 1]},
  blue: {name: "Blue (before)", light: [0x5A, 0x73, 0xFF], card: [.3, 1, 1]},
  own: {name: "Your own", light: [255, 70, 170], card: [1, .45, .8]},
};
const V = {blue: [0x5A, 0x73, 0xFF], red: [255, 0x5A, 0x41], green: [0x0E, 0xD2, 0x41], yellow: [0xF0, 0xC8, 0x5A], purple: [0x9B, 0x41, 255]};
// a row: label (its place in the label animation's pictures), preview frames, description, light
const PAGES = {
  main: [
    {label: 0, view: 0, say: "Solo Smash!", light: V.blue},
    {label: 7, view: 0, say: "Compete against online opponents.", online: 1, list: 1},
    {label: 1, view: 50, say: "Multiplayer battles!", light: V.red},
    {label: 2, view: 100, say: "View trophies.", light: V.green},
    {label: 3, view: 150, say: "Game setup.", light: V.yellow},
    {label: 4, view: 200, say: "View game records.", light: V.purple}],
  online: [
    {label: 34, view: 2050, say: "Play unranked matches.", online: 1},
    {label: 58, view: 2100, say: "Play a specific person.", online: 1},
    {label: 62, view: 3150, say: "Play teams games.", online: 1},
    {label: 63, view: 3200, say: "Play FFA games with items.", online: 1},
    {label: "lobby", view: 2100, say: "Play with friends. Make a lobby or enter its code.", online: 1}],
};
const S = {page: "main", hover: 1, at: 999, since: Array(6).fill(999), prev: Array(6).fill(0), cool: 0, old: null, back: 0, color: "mint", title: "melee", light: null, lerp: 0, want: null, T: 0};
const row = () => PAGES[S.page][S.hover], color = r => r.online ? COLORS[S.color].light : r.light;
const cards = {};
function tinted(name) {   // the preview model with its card in another color: joint 15's material color tracks (4 to 6) left out
  if (cards[name]) return cards[name];
  const c = COLORS[name].card.map(v => Math.round(v * 255));
  return cards[name] = KIT.scenes[M].models.MenMainConTop_Top.map((j, i) => i !== 15 ? j : Object.assign({}, j, {d: j.d.map(d => Object.assign({}, d, {dif: c, an: d.an && Object.assign({}, d.an, {tr: d.an.tr.filter(t => t.t < 4 || t.t > 6)})}))}));
}
function setup() {
  const s = KIT.scenes[M]; s.full = true;
  s.lights.forEach(l => { if ((l.fl & 3) === 2) l.k = .000337; });
  S.light = color(row()).slice(); S.want = color(row());
}
function text(s, x, y, w) {   // HSD_SisLib's, at z 17
  const sc = [.7, .7], u = .0521, z = 17, fit = SIS.width(s, {sc}) > w / u ? 1 : 0, a = [];
  for (const [x0, y0, x1, y1, u0, v0, u1, v1] of SIS.quads(s, {x: 0, y: 0, bw: w / u, al: 1, fit, sc})) { const X = q => x + q * u - (fit ? .06 : 0), Y = q => y - q * u, A = [X(x0), Y(y0), z, u0, v0], B = [X(x1), Y(y0), z, u1, v0], C = [X(x1), Y(y1), z, u1, v1], D = [X(x0), Y(y1), z, u0, v1]; a.push(...A, ...B, ...C, ...A, ...C, ...D); }
  HSD.quads(FONT, a, [.75, .75, .75, 1]);
}
function plates(page, hover, t, enter, leaving) {
  const rows = PAGES[page], h = rows[hover], m = h.online ? tinted(S.color) : KIT.scenes[M].models.MenMainConTop_Top;
  // joint 3's frames: mn_803EB39C going in, B3B4 coming back; B3C0 and B3A8 for the page that leaves
  const base = leaving ? (S.back ? 380 : 340) : enter ? (S.back ? 360 : 320) : 0, jf = {3: base ? base + Math.min(19, t) : 339};
  for (let k = 4; k < 14; k++) jf[k] = rows.length;
  jf[14] = loop(Math.min(t, S.since[hover]), h.view, h.view + 49, h.view + 20);
  const o = {f: 0, jf, hide: new Set(leaving ? [14] : []), im: h.list && S.color !== "now" ? {22: KIT.pictures.list} : undefined}, at = HSD.pose(m, o).X;
  HSD.draw(m, o);
  const cur = KIT.scenes[M].models.MenMainCursor_Top, label = cur[3].d[0].tex[0];
  rows.forEach((r, k) => {
    const on = k === hover, n = leaving ? 999 : S.since[k], hide = new Set(on && n <= 10 ? [11] : [11, 9]);
    HSD.draw(cur, {f: 0, root: at[4 + k], hide, im: {3: typeof r.label === "string" ? KIT.pictures[r.label] : label.tb[r.label + ",0"]}, jf: {2: (on ? 50 : 0) + S.T % 50, 3: on ? 1 : 0, 4: on ? loop(n, 50, 250, 50) : Math.min(49, n), 9: Math.min(10, n)}});
  });
}
function panel() {   // the title's frames (mn_803EAE8C): Online Play has 1-P Mode's
  const t = S.at, f = t < 50 ? (S.back ? 250 : S.page === "online" ? 200 : 100) + t : S.page === "online" ? 300 + (t - 50) % 100 : 100 + (t - 50) % 100;
  const tb = KIT.scenes[M].models.MenMainPanel_Top[85].d[0].tex[0].tb;
  KIT.model(M, "MenMainPanel_Top", {f: 0, jf: {4: S.T % 800, 41: f}, im: {84: S.title === "melee" ? KIT.pictures.title : tb["2,0"]}});
}
function press(b) {
  if (S.cool > 0) return;
  const n = PAGES[S.page].length, go = (page, hover, back) => { S.old = {page: S.page, hover: S.hover}; S.page = page; S.hover = hover; S.back = back; S.at = 0; S.cool = 5; S.since.fill(999); S.since[hover] = 0; };
  if (b === "up" || b === "down") { S.since[S.hover] = 0; S.hover = (S.hover + (b === "up" ? n - 1 : 1)) % n; S.since[S.hover] = 0; }
  else if ((b === "a" || b === "start") && S.page === "main" && S.hover === 1) go("online", 0, 0);
  else if (b === "b" && S.page === "online") go("main", 1, 1);
  else if (b === "x" || b === "y") { const k = Object.keys(COLORS); set({color: k[(k.indexOf(S.color) + (b === "x" ? 1 : k.length - 1)) % k.length]}); }
}
function own(hex) {   // any color; its card is the same color, lighter, as vanilla's cards are
  const c = [1, 3, 5].map(i => parseInt(hex.substr(i, 2), 16)), m = Math.max(...c, 1);
  COLORS.own.light = c; COLORS.own.card = c.map(v => .35 + .65 * v / m); delete cards.own; set({color: "own"});
}
function set(o) { Object.assign(S, o); if (S.changed) S.changed(); }
return {
  S, COLORS, press, set, own,
  tick() {
    S.T++; S.at++; if (S.cool) S.cool--; for (let k = 0; k < 6; k++) S.since[k]++;
    if (!S.light) return;
    const want = color(row());   // fn_8022C128: 16 frames from one color to the next
    if (want !== S.want) { S.want = want; S.lerp = 16; }
    if (S.lerp) { S.lerp--; for (let k = 0; k < 3; k++) S.light[k] = S.lerp ? S.light[k] + Math.trunc((want[k] - S.light[k]) / S.lerp) : want[k]; }
  },
  draw() {
    const s = KIT.scenes[M]; if (!s.full) setup();
    s.lights[1].c = [...S.light, 255]; HSD.scene(s);
    gl.clearColor(0, 0, 25 / 255, 1); gl.clear(gl.COLOR_BUFFER_BIT);
    KIT.model(M, "MenMainBack_Top", {f: S.T % 800});
    panel();
    if (S.old && S.at < 20) plates(S.old.page, S.old.hover, S.at, 0, 1);
    plates(S.page, S.hover, S.at, S.at < 20, 0);
    text(row().say, -9.5, -9.1, 19);
  },
};
})();
