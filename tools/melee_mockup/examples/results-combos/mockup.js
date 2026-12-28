// The Highlights reel with the match's biggest combos among its KOs, and their caption (docs/results-highlights-2026-12-21.md,
// "Combos in the reel"). Made from the results screen's first mockup; its Timeline and manager tabs are left out. Mockup only. Under it: the real game's results screen,
// filmed (base*.mp4, cards*.mp4). Over it, drawn here from GmRst.usd's own parts: the highlights' card, its caption, the hint.
"use strict";
const RISE = 160, SETTLED = 200, HOLD = 329, OPEN = 330, LISTS = 346;      // frames of the screen's own clock, as filmed
// ---- films: kept whole in memory (the page's server can't seek); a film plays by itself and is put right when it drifts
const FILM = {}, LOADS = [];
function film(name, src) {
  const v = document.createElement("video"), o = FILM[name] = {v, seen: -9}; v.muted = true; v.playsInline = true; v.preload = "auto";
  LOADS.push(fetch(src).then(r => { if (!r.ok) throw Error(src + " is missing"); return r.blob(); }).then(b => new Promise((ok, no) => { v.onloadeddata = ok; v.onerror = () => no(Error(src + " can't be played")); v.src = URL.createObjectURL(b); })));
}
function tie(o) {
  if (o.t === undefined) o.t = HSD.addTex(1, 1, new Uint8Array([0, 0, 0, 255])) ?? HSD.tex.length - 1;
  gl.bindTexture(gl.TEXTURE_2D, HSD.tex[o.t].t); gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, gl.UNSIGNED_BYTE, o.v);
  for (const [p, q] of [[gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE], [gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE], [gl.TEXTURE_MIN_FILTER, gl.LINEAR], [gl.TEXTURE_MAG_FILTER, gl.LINEAR]]) gl.texParameteri(gl.TEXTURE_2D, p, q);
}
// frame f of a film, in a box; uv: the part of the picture; moving: it is playing forwards
function show(name, f, box, o) {
  o = o || {}; const m = FILM[name], v = m.v, at = (Math.floor(f) + .5) / 60; m.seen = KIT.t;
  const play = o.moving && !KIT.paused;
  if (v.readyState >= 1 && !v.seeking && Math.abs(v.currentTime - at) > (play ? .1 : .009)) { v.currentTime = Math.min(at, v.duration - .005); }
  if (play && v.paused) v.play().catch(() => {}); if (!play && !v.paused) v.pause();
  if (v.readyState >= 2 && (!v.seeking || m.t === undefined) && (m.last !== v.currentTime || m.t === undefined)) { tie(m); m.last = v.seeking ? -1 : v.currentTime; }   // only a new picture is sent
  if (m.t !== undefined) rects(m.t, [[...box, ...(o.uv || [0, 0, 1, 1])]], [1, 1, 1, o.a === undefined ? 1 : o.a], {rgb: 1, add: o.add});
}
// ---- the two matches: their films, cards, and reel. A highlight: who KO'd whom, when, how long, where in the reel
// (hits and damage: a combo that took no stock; its film is the match's other one)
const reel = l => { let at = 0, seen = 0; const more = {}; return l.map(([by, who, time, n, film, hits, damage]) => { const src = more[film] || 0; more[film] = src + n; const h = {by, who, time, n, at, film, src, hits, damage}; at += n; return h; }); };
const MATCH = {
  two: {base: "base2", cards: "side2", hud: {1: HUD2[0], 2: HUD2[1]}, humans: [1, 2], ko: {1: "-:--", 2: "3:50"}, list: reel(REEL2)},
  four: {base: "base4", hud: {1: HUD4[0], 2: HUD4[1], 3: HUD4[2], 4: HUD4[3]}, humans: [1], all: [1, 2, 3, 4], ready: {1: [0, 12]}, list: reel(REEL4)},
};
for (const n of ["base2", "side2a", "side2b", "reel2", "combo2", "base4", "faces4", "reel4", "combo4"]) film(n, FILMS[n.replace(/(side\d+)[ab]$/, "$1")]);
// stills cut from the game's own screen: places, crown, laurel, names, the READY words, NO ENTRANT
const PLACES = {v: new Image()}; LOADS.push(new Promise((ok, no) => { PLACES.v.onload = ok; PLACES.v.onerror = () => no(Error("places4.png is missing")); PLACES.v.src = FILMS.places; }));
// two players' cards, filmed with one standing on each side: which frames of the film are which page and READY's turn (left, right)
const SIDE0 = 148, PAGES2 = [[345, 379], [385, 559], [575, 749]], READY2 = [[760, 786], [850, 876]];
for (const m of [MATCH.two]) { m.pages = PAGES2; m.ready = {[m.humans[0]]: READY2[0], [m.humans[1]]: READY2[1]}; }
// ---- state
const S = {m: "two", f: 0, open: 0, reel: 0, up: 0, big: 0, want: 0, load: 0, plain: false, p: {}, out: 0, sinceOpen: 0, pic: 0, cap: 0, late: false};
const M = () => MATCH[S.m];
function reset(m, late, plain) {
  Object.assign(S, {tab: 0, tl: 0, rm: 0, seen: 0, page: 0, m, f: 0, open: 0, reel: 0, up: 0, big: 0, want: 0, plain: !!plain, late: !!late, load: late ? 420 : 100, out: 0, sinceOpen: 0, pic: 0, p: {}});
  for (const n of M().all || M().humans) S.p[n] = {page: 0, scroll: 0, ready: 0, want: 0, hold: 0, t: 0};
}
const soft = u => { u = Math.max(0, Math.min(1, u)); return u * u * (3 - 2 * u); }, mix = (a, b, u) => a + (b - a) * u;
// ---- the card's places: outside edges
// (true 640x480 of the picture). WAIT: clear of the table's columns; with the stats open: slots 3 and 4, as wide as two cards
const card = (x0, x1, y1) => [x0, y1 - 22 - (x1 - x0 - 18) * .75, x1, y1];
// the highlights stand in the middle for two, three and four players alike; Y: nearly the whole picture
const WAIT = card(188, 454, 392), BIG = card(60, 580, 444);     // BIG: its tabs stand above it
const corners = () => !!M().all;
const WIDE = 1.33333 / 1.216667;      // the game shows this screen's camera this much wider than its own shape
const FADE_OUT = 24, FADE_IN = 14, GAP = 6;      // a highlight fades out, a breath of black, the next fades in
function now() {                                 // which highlight, how far in, how bright
  const l = M().list; let h = l[0];
  for (const x of l) if (S.reel >= x.at) h = x;
  const k = S.reel - h.at, left = h.n - k;
  return {h, bright: soft(k / FADE_IN) * soft((left - GAP) / FADE_OUT)};
}
function tick() {
  if (S.out) { S.out++; if (S.out > 80) reset(S.m, S.late, S.plain); return; }
  if (!S.open) S.f = Math.min(S.f + 1, HOLD); else S.f = Math.min(S.f + 1, corners() ? 640 : LISTS);
  if (S.open) S.sinceOpen++;
  if (S.f >= RISE && !S.plain) S.up = Math.min(S.up + 1, 24);
  // the reel: loaded while the winner poses; it starts when its card has risen
  if (S.load > 0) S.load--;
  if (S.up >= 16 && S.load === 0) { S.pic = Math.min(S.pic + 1, 14); const l = M().list; let k = l.length - 1; while (k && S.reel < l[k].at) k--; if (!S.tab) S.reel = Math.max(S.reel + 1, l[0].at); if (S.reel >= l[k].at + l[k].n) S.reel = l[(k + 1) % l.length].at; }
  S.tl = Math.max(0, Math.min(10, S.tl + (S.tab === 1 ? 1 : -1))); S.rm = Math.max(0, Math.min(10, S.rm + (S.tab === 2 ? 1 : -1)));
  S.seen = S.page ? Math.min(20, S.seen + 1) : Math.max(0, S.seen - 1);
  S.big = Math.max(0, Math.min(14, S.big + (S.want ? 1 : -1)));
  for (const n in S.p) {
    if (corners()) { corner(+n); continue; }
    const p = S.p[n], [a, b] = M().ready[n];
    p.ready = Math.max(0, Math.min(b - a, p.ready + (p.want ? 1 : -1)));
    if (p.hold) { const [x, y] = M().pages[p.page]; p.scroll = Math.max(0, Math.min(y - x - 18, p.scroll + p.hold)); p.moved = p.hold; p.hold = 0; } else p.moved = 0;
  }
  if (S.open && M().humans.every(n => S.p[n].want && S.p[n].ready >= 12)) S.out = 1;
}
function press(b, who) {
  if (S.out) return;
  if (S.page) { if (b === "b") S.page = 0; else if (b === "r" || b === "l") S.page = (S.page - 1 + (b === "r" ? 1 : 3)) % 4 + 1; return; }
  if (S.want && S.big > 7) {
    if (b === "y") { S.want = 0; return; }
    if (b === "l" || b === "r") return;      // (the other tabs aren't in this mockup)
  }
  if (b === "y") { if (!S.plain && S.up >= 16) { S.want = 1; S.tab = S.tl = S.rm = 0; } return; }
  if (["z", "l", "r", "fl", "fr", "slow", "fast"].includes(b)) return;
  if (S.want) { if (b === "b") S.want = 0; else if (b !== "start") return; if (b === "b") return; }
  if (!S.open) { if (S.f >= SETTLED && S.up !== 1) { S.open = 1; S.f = OPEN; } return; }     // vanilla: any button
  who = M().humans[who - 1]; const p = S.p[who]; if (!p || S.sinceOpen < 20 || !M().humans.includes(who)) return;
  if (b === "start") { p.want ^= 1; return; }
  if (p.want) return;
  if (corners()) { const n = LISTS4[who].length;
    if ((b === "a" || b === "right") && p.page < n - 1) { p.page++; p.scroll = 0; } else if ((b === "b" || b === "left") && p.page) { p.page--; p.scroll = 0; }
    else if (b === "down") p.hold = 12; else if (b === "up") p.hold = -12; return; }
  if (b === "a" || b === "right") { if (p.page < M().pages.length - 1) { p.page++; p.scroll = 0; } }
  else if (b === "b" || b === "left") { if (p.page > 0) { p.page--; p.scroll = 0; } }
  else if (b === "down" && p.page) p.hold = 5; else if (b === "up" && p.page) p.hold = -5;
}
// ---- three and four players: a card in each corner, the highlights in the middle. y1: the frame's bottom, waiting and open
const CORNER = {1: [35, 268], 2: [465.5, 268], 3: [35, 426], 4: [465.5, 426]}, CW = 141, HIGH = [118.5, 130], ROW = 14.5, VIEW = 76;
const TINT = {1: [1.35, .28, .28]}, FILL = {1: [40 / 255, 8 / 255, 8 / 255]}, GREY = [.62, .62, .66], DARK = [20 / 255, 20 / 255, 20 / 255];
const most = n => Math.max(0, LISTS4[n][S.p[n].page].length * ROW - VIEW + 2);
function corner(n) {                         // one card's list and READY; the CPUs' turn and scroll by themselves, as in the game
  const p = S.p[n]; if (!S.open || S.sinceOpen < 20) return; p.t++;
  if (M().humans.includes(n)) { p.ready = Math.max(0, Math.min(12, p.ready + (p.want ? 1 : -1))); if (p.hold) { const d = Math.sign(p.hold) * 3; p.scroll = Math.max(0, Math.min(most(n), p.scroll + d)); p.hold -= d; } }
  else if (p.t > 90 + n * 7) { if (p.scroll < most(n)) p.scroll = Math.min(most(n), p.scroll + .35); else if ((p.rest = (p.rest || 0) + 1) > 90 && p.page < LISTS4[n].length - 1) { p.page++; p.scroll = 0; p.t = p.rest = 0; } }
}
const still = (x0, y0, x1, y1, box, a) => { if (PLACES.t === undefined) tie(PLACES); rects(PLACES.t, [[...box, x0 / 1200, y0 / 460, x1 / 1200, y1 / 460]], [a, a, a, a], {rgb: 1, add: 1}); };
function tri(x, y, w, h, a) { for (let i = 0; i < Math.abs(h); i++) { const k = w * (1 - i / Math.abs(h)), q = h < 0 ? y - i - 1 : y + i; rects(-1, [[x - k / 2, q, x + k / 2, q + 1.05]], [.95, .8, .25, a]); } }
function corners4() {
  const up = S.up; if (S.plain || up <= 0) return;
  const four = [1, 2, 3, 4], u = soft((S.sinceOpen - 2) / 12) * (S.open ? 1 : 0), face = (KIT.t % 590), L4 = M().all;
  const k = soft(up / 14), slide = 1 - soft(up / 7), a = soft((up - 1) / 7);
  for (const n of four) {
    const [x, base] = CORNER[n], i = n - 1;
    if (!L4.includes(n)) { still(300, 320, 584, 404, [x - 1, base - 41, x + 141, base + 1], a); continue; }
    const p = S.p[n], turn = Math.cos(Math.PI * p.ready / 12), side = turn >= 0, mid = x + CW / 2, w = Math.max(.02, Math.abs(turn));
    const X = q => mid + (x + q - mid) * w, y1 = base + slide * 60, y0 = y1 - mix(34, mix(HIGH[0], HIGH[1], u), k);
    if (!side) { still(0, 320, 265, 445, [mid - 66 * w, y0 + 34, mid + 66 * w, y0 + 96], 1); continue; }
    rects(-1, [[X(4), y0 + 4, X(CW - 4), y1 - 6]], [0, 0, 0, .55 * a]); rects(-1, [[X(4), y0 + 4, X(CW - 4), y1 - 6]], [...(FILL[n] || DARK), .5 * a]);
    if (w > .5) frame(X(0), y0, X(CW), y1, a, TINT[n] || GREY); else rects(-1, [[X(0), y0, X(CW), y1]], [...(FILL[n] || DARK), a]);
    const s = mix(1, .42, u), hx = mix(0, 5, u), hy = y0 + mix(0, 5, u), on = soft((up - 10) / 8);
    // the header: portrait (it moves), place, crown; full size while waiting, small over the open list
    const fx = 13.5 * s + hx, fy = 12.5 * s;
    rects(-1, [[X(fx - 1.2), hy + fy - 1.2, X(fx + 49 * s + 1.2), hy + fy + 67 * s + 1.2]], [.55, .55, .55, on]);
    if (on > 0) show("faces4", face, [X(fx), hy + fy, X(fx + 49 * s), hy + fy + 67 * s], {moving: true, keep: n > 1, uv: [i / 4 + .002, 0, (i + 1) / 4 - .002, 1], a: on});
    still(i * 300, 0, i * 300 + 300, 250, [X(hx), hy - 12.5 * s, X(hx + 150 * s), hy + 112.5 * s], on);
    still(i * 300, 252, i * 300 + 260, 312, [X(0), y1, X(130), y1 + 30], a);
    if (w < .5) continue;
    // whose card, and when they were KO'd: under the portrait while waiting, beside the place over the list
    const px = u < .5 ? 27 : 104, py = u < .5 ? y0 + 96 : y0 + 13, kx = u < .5 ? 82 : 84, ky = u < .5 ? y0 + 96 : y0 + 28, z = .8;
    if (up > 12) { const b = soft((up - 12) / 10) * Math.abs(2 * u - 1); plate(n, X(px), py, z, b); rects(KOD, [[X(kx - 17), ky - 6, X(kx + 17), ky + 7.6]], [1, 1, 1, b], {rgb: 1}); KIT.text(KOTIME[n], X(kx + 19), ky, {w: 29, align: 2, size: [.42, .44], col: [1, 1, 1, b]}); }
    if (u > .98) {                            // the list: the game's lines, name and number on one line here
      const top = y0 + 42, bot = top + VIEW, b = soft((S.sinceOpen - 15) / 6), l = LISTS4[n][p.page];
      rects(-1, [[X(8), top - 2, X(CW - 8), top - .8], [X(8), bot, X(CW - 8), bot + 1.2]], [.6, .6, .62, b]);
      l.forEach(([name, v], q) => { const y = top + 8.5 + q * ROW - p.scroll; if (y < top - 9 || y > bot + 9) return;
        const o = {size: [.42, .44], col: [1, 1, 1, b], clip: [0, top, 640, bot]};
        KIT.text(name, X(name[0] === "P" && name.length === 3 ? 18 : 11), y, {...o, w: v === "" ? 118 : 84}); if (v !== "") KIT.text(v, X(93), y, {...o, w: 36, align: 2}); });
      if (p.scroll > 0) tri(X(CW - 16), top - 3, 7, -4, b); if (p.scroll < most(n)) tri(X(CW - 16), bot + 2, 9, 6, b);
    }
  }
}
// ---- two players: vanilla's own cards at full height, one on each side whatever the ports; the lower port on the left
function sides() {
  if (S.f < SIDE0) return;
  M().humans.forEach((n, i) => {
    const p = S.p[n], x = i ? 465.5 : 35, r = M().ready[n], a0 = M().pages[p.page][0], t = S.f - RISE;
    const f = !S.open || S.sinceOpen <= 15 ? S.f : p.ready ? r[0] + p.ready : a0 + (p.page ? 15 + p.scroll : 0);
    // the card's glass, dark over the winner: where the game has it on this frame
    const w = Math.max(0, Math.cos(Math.PI * Math.min(1, p.ready / 12))), g = S.open ? Math.min(1, Math.max(0, S.sinceOpen - 1) / 5) : 0;
    if (t > 0 && w > .05) { const y1 = 426 + 87 * (1 - Math.min(1, t / 5)), y0 = y1 - 118.5 + 87 * (1 - Math.min(1, t / 10)) - 130.5 * g, m = x + CW / 2, h = (CW / 2 - 4) * w; rects(-1, [[m - h, y0 + 4, m + h, y1 - 6]], [0, 0, 0, .55]); }
    show(M().cards + (i ? "b" : "a"), f - SIDE0, i ? [464, 160, 628, 444] : [34, 160, 194, 444], {uv: i ? [320 / 648, 0, 1, 284 / 292] : [0, 0, 320 / 648, 284 / 292], add: 1});
    // whose card and when they were KO'd: in the card's empty foot while waiting, over it once it has grown
    const u = S.open ? soft((S.sinceOpen - 2) / 12) : 0, b = soft((S.up - 12) / 10) * Math.abs(2 * u - 1), y = u < .5 ? 403.5 : 152;
    if (S.up > 12) { plate(n, x + 27, y, .8, b); rects(KOD, [[x + 65, y - 6, x + 99, y + 7.6]], [1, 1, 1, b], {rgb: 1}); KIT.text(M().ko[n], x + 103, y, {w: 28, align: 2, size: [.42, .44], col: [1, 1, 1, b]}); }
  });
}
// ---- drawing. The player card's frame (GmRst panel, joint 0x1E) at any size: its 32x32 picture, corners kept, middles stretched
let CARD, KOD, PLATE;
function frame(x0, y0, x1, y1, a, col) {
  const c = 33, t = 14.5, b = 17.3, xs = [x0, x0 + c, x1 - c, x1], U = [[0, 1], [1, 1], [1, 0]], q = [];
  for (let i = 0; i < 3; i++) { const [u, w] = U[i];
    q.push([xs[i], y0, xs[i + 1], y0 + t, u, 0, w, .469], [xs[i], y0 + t, xs[i + 1], y1 - b, u, .469, w, .5], [xs[i], y1 - b, xs[i + 1], y1, u, .5, w, 1]); }
  rects(CARD, q, [...(col || [.62, .62, .66]), a], {rgb: 1});
}
// this screen's own P1 to P4 plate, with the fighter's icon
function plate(n, x, y, s, a) {
  const u = 2 * 112 * Math.tan(25 * Math.PI / 360) / 480;
  HSD.scene(KIT.scenes.pnl); HSD.setFog(false);
  const only = new Set(); PLATE[n].forEach((j, i) => { if (i !== 1) only.add(i); });
  HSD.draw(PLATE[n], {f: M().hud[n], t: [(x - 320) / WIDE * u, (240 - y) * u, .3], s: [s, s, 1], tint: [1, 1, 1, a]});
  HSD.scene(KIT.camera); HSD.setFog(false);
}
function caption(h, cx, y, s, a) {            // [icon P1] KO'd [icon P2]  0:17, or [icon P1] 6 hits [icon P2] +56%  2:46
  const far = h.damage >= 100 ? 8 : 0, L = cx - (h.hits ? 117 + far / 2 : 91) * s;
  plate(h.by, L + 11 * s, y, .92 * s, a); plate(h.who, L + (h.hits ? 117 : 109) * s, y, .92 * s, a);
  if (h.hits) {
    KIT.text(h.hits + " hits", L + 53 * s, y, {w: 44 * s, align: 1, size: [.44 * s, .46 * s], col: [1, 1, 1, a]});
    KIT.text("+" + h.damage + "%", L + 161 * s, y, {size: [.46 * s, .46 * s], col: [1, 214 / 255, 90 / 255, a]});
    KIT.text(h.time, L + (209 + far) * s, y, {size: [.46 * s, .46 * s], col: [1, 1, 1, a]}); return;
  }
  rects(KOD, [[L + 56 * s, y - 6.4 * s, L + 92 * s, y + 8.2 * s]], [1, 1, 1, a], {rgb: 1});
  KIT.text(h.time, L + 157 * s, y, {size: [.46 * s, .46 * s], col: [1, 1, 1, a]});
}
function place() {
  const u = soft(S.big / 14); return WAIT.map((v, i) => mix(v, BIG[i], u));
}
function highlights() {
  const u = soft(S.big / 14);
  if (S.plain || S.up <= 0) return;
  const gone = 0;
  if (gone >= 1) return;
  let [x0, y0, x1, y1] = place(), a = 1 - soft((gone - .5) * 2);
  // up with the other cards: from under the picture in 5 frames, to its height in 10 (joints 0x1D and 0x20)
  if (S.up < 14 && !u) { const k = soft(S.up / 14), r = soft(S.up / 7); y0 = mix(y1 - 34, y0, k); const d = (1 - r) * 60; y0 += d; y1 += d; a *= soft((S.up - 3) / 8); }
  if (gone) y1 = mix(y1, y0 + 34, soft(gone));
  const v = soft(S.tl / 10), w = soft(S.rm / 10), B = [150, 52, 490, 307];
  const px0 = mix(x0 + 9, B[0], v), px1 = mix(x1 - 9, B[2], v), py0 = mix(y0 + 9, B[1], v), py1 = py0 + (px1 - px0) * .75, clip = Math.min(1, Math.max(0, (y1 - 13 - py0) / (py1 - py0)));
  // big: the rest of the screen's inside goes dark behind it, and the names under its caption with it
  if (u) rects(-1, [[-10, -10, 650, 490]], [0, 0, 0, .88 * u]);
  tabs(2 * u - 1);
  rects(-1, [[x0 + 4, y0 + 4, x1 - 4, y1 - 6]], [0, 0, 0, .8 * a + .2 * a * u]);
  if (clip > 0) {
    const {h, bright} = now(), on = soft(S.pic / 14) * a;
    frame(x0, y0, x1, y1, a);
    if (v + w > 0) rects(-1, [[x0 + 9, y0 + 9, x1 - 9, y1 - 15]], [0, 0, 0, Math.min(1, v + w)]);
    rects(-1, [[px0, py0, px1, mix(py0, py1, clip)]], [0, 0, 0, a * soft((S.up - 12) / 8)]);
    if (S.pic) show(h.film, h.src + Math.max(0, S.reel - h.at), [px0, py0, px1, mix(py0, py1, clip)], {moving: true, uv: [0, 0, 1, clip], a: on * bright * (1 - v) * (1 - w)});
    else if (S.up >= 16) KIT.text("Loading", px0, (py0 + py1) / 2, {w: px1 - px0, align: 1, size: [.55, .54], col: [1, 1, 1, (.55 + .35 * Math.sin(KIT.t / 9)) * soft((S.up - 14) / 10)]});
    if (S.pic && !gone) { const s = mix(1, 1.15, u), cy = y1 + 9; caption(h, (x0 + x1) / 2, cy, s, on * bright * a * Math.max(0, 1 - 2 * Math.max(v, w))); }
  } else frame(x0, y0, x1, y1, a);
}
// ---- the big window's tabs: the card's own frame, the most of it behind the card, so that only their heads show
const TABS = [["Highlights", 88, 214], ["Timeline", 220, 334], ["View in replay manager", 336, 556]], SHEET = [{}, {}];
function tabs(a) {
  if (a <= 0) return;
  for (const i of [0, 1, 2].filter(i => i !== S.tab).concat(S.tab)) {
    const [s, x0, x1] = TABS[i], on = i === S.tab, y = on ? 17 : 21;
    rects(-1, [[x0 + 4, y + 4, x1 - 4, 60]], [...(on ? [.13, .1, .03] : DARK), a]); frame(x0, y, x1, y + 64, a, on ? [1.25, 1, .42] : [.42, .42, .46]);
    KIT.text(s, x0, on ? 35 : 37, {w: x1 - x0, align: 1, size: [.46, .46], col: on ? [1, .82, .3, a] : [.62, .62, .68, a]});
  }
}
function sheet(n, f, a) {                      // the canvas of timeline.js, over what is drawn
  const c = TL.c; c.save(); c.setTransform(1, 0, 0, 1, 0, 0); c.clearRect(0, 0, 1280, 960); c.restore(); f(); const s = SHEET[n]; s.v = TL.cv; tie(s); rects(s.t, [[0, 0, 640, 480]], [1, 1, 1, a], {rgb: 1});
}
const picture = (o, box, a) => { if (o.t === undefined) tie(o); rects(o.t, [box], [1, 1, 1, a], {rgb: 1}); };
function over() {                              // the big window's buttons
  const a = 2 * soft(S.big / 14) - 1;
  if (a > 0) sheet(0, () => { TL.button("L", 62, 35); TL.button("R", 559, 35); TL.hints([["Y", "Back"]], 64, 576, 456); }, a);
}
function draw() {
  HSD.setFog(false);
  const m = M(), F = [0, 0, 640, 480];
  if (S.out > 24) return;
  show(m.base, S.f, F, {moving: S.open ? S.f < (corners() ? 640 : LISTS) : S.f < HOLD});
  if (corners()) corners4();
  if (!corners() && !S.plain) sides();
  highlights();
  if (!S.plain && S.up >= 14) { const a = soft((S.up - 14) / 10) * .85, u = soft(S.big / 14), o = {w: 190, align: 2, size: [.46, .46]};
    const b = place(); if (u < .33) sheet(0, () => { const w = 27 + TL.width("View replay", 14.7), x = (b[0] + b[2] - w) / 2; TL.text("View replay", TL.button("Y", x, b[3] + 28) + 5, b[3] + 20, 14.7, [219, 219, 230]); }, a * Math.max(0, 1 - 3 * u)); over(); }
  if (S.out) rects(-1, [[-10, -10, 650, 490]], [0, 0, 0, soft((S.out - 10) / 14)]);
}
const settle = async () => { for (let i = 0; i < 90; i++) { KIT.redraw(); if (!Object.values(FILM).some(o => o.v.seeking)) break; await new Promise(r => setTimeout(r, 15)); } KIT.redraw(); };
// ---- jumps, for what can't be reached at once: each plays the screen up to that moment
const run = n => { for (let i = 0; i < n; i++) { KIT.t++; tick(); } };
// a highlight of the list from its start, `on` frames in (before it: negative)
const to = (m, i, on) => { reset(m); run(178); S.reel = M().list[i].at + on; run(1); }, big = j => { j(); S.want = 1; S.big = 13; run(1); };
const nth = m => MATCH[m].list.findIndex(h => h.hits);
const JUMP = {
  combo: () => to("two", nth("two"), 0), ko: () => to("two", 0, 0), change: () => to("two", nth("two") + 1, -60), second: () => to("two", 5, 0),
  bigcombo: () => big(JUMP.combo), bigko: () => big(JUMP.ko),
  rise: () => { reset("two"); run(152); }, stats: () => { to("two", nth("two"), 0); run(60); press("a", 1); },
  four: () => to("four", nth("four"), 0), fourko: () => to("four", nth("four") + 1, 0), fourbig: () => big(JUMP.four), fourstats: () => { to("four", nth("four"), 0); run(60); press("a", 1); },
};
reset("two");
const MOCKUP = {tick, press, draw, ready() {
  KIT.camera = {cam: {proj: 1, eye: [0, 0, 106], at: [0, 0, 0], near: .1, far: 32768, p: [25, 1.333333, 0, 0], vp: [0, 640, 0, 480]}, lights: KIT.scenes.pnl.lights, fog: null};
  const p = KIT.scenes.pnl.models[0]; CARD = p[0x1e].d[0].tex[0].im; KOD = p[0x12].d[1].tex[0].im;
  PLATE = {}; for (let n = 1; n <= 4; n++) { const j = p[0x18 + n]; PLATE[n] = [Object.assign({}, j, {p: -1, an: null, r: [0, 0, 0], s: [1, 1, 1]})]; }
}};
