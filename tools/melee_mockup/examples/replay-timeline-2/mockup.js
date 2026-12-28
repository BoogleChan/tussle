// The replay page's Timeline tab, second version (the user, 2026-12-23): said with Melee's own pictures and words.
// Each player has a lane: their stocks one after another, their damage climbing in it, KO where a stock went and who took it.
// The controls, moments, zoom, cut and "Use this part" window are the built page's (launcher.cpp, draw_timeline). 640x480, y down.
"use strict";
const cv = document.getElementById("c"), c = cv.getContext("2d"); c.scale(2, 2);
const LOADS = [], im = s => { const i = new Image(); i.src = s; LOADS.push(i.decode()); return i; }, png = "data:image/png;base64,";
const fontImg = im(png + FONT_PNG), art = {}, icon = {}; for (const k in ART) art[k] = im(ART[k]); for (const k in TLICONS) icon[k] = im(png + TLICONS[k]);
const FIRST = -123, NAME = {2: "Fox", 3: "Game & Watch", 4: "Kirby", 5: "Bowser", 10: "Mewtwo", 12: "Peach"};
const PC = [[230, 60, 60], [70, 110, 240], [240, 200, 40], [60, 190, 80]];
const rgb = (p, a = 1) => `rgba(${p[0]},${p[1]},${p[2]},${a})`, mix = (p, q, k) => p.map((v, i) => Math.round(v + (q[i] - v) * k));
const GOLD = [255, 204, 51], VALUE = [255, 214, 90], LABEL = [214, 214, 240], WHITE = [255, 255, 255], DIM = [150, 150, 180], NIGHT = [8, 7, 20];
const MOVE = {1: "Item", 2: "Jab", 3: "Jab", 4: "Jab", 5: "Rapid jab", 6: "Dash attack", 7: "Forward tilt", 8: "Up tilt", 9: "Down tilt", 10: "Forward smash", 11: "Up smash", 12: "Down smash", 13: "Neutral air", 14: "Forward air", 15: "Back air", 16: "Up air", 17: "Down air", 18: "Neutral B", 19: "Side B", 20: "Up B", 21: "Down B", 50: "Getup attack", 51: "Getup attack", 52: "Pummel", 53: "Forward throw", 54: "Back throw", 55: "Up throw", 56: "Down throw", 57: "Cargo throw", 58: "Cargo throw", 59: "Cargo throw", 60: "Cargo throw", 61: "Ledge attack", 62: "Ledge attack"};
// ---- text: the game's own font, spaced as launcher.cpp's Font
const tints = new Map();
function tinted(img, col, op = "source-in") {   // source-in: the shape in that colour; multiply: as the game's material colour does
  const k = img.src.length + ":" + img.src.slice(-60) + col.join() + op; let t = tints.get(k); if (t) return t;
  t = document.createElement("canvas"); t.width = img.width; t.height = img.height; const g = t.getContext("2d"); g.drawImage(img, 0, 0);
  g.globalCompositeOperation = op; g.fillStyle = rgb(col); g.fillRect(0, 0, t.width, t.height);
  if (op === "multiply") { g.globalCompositeOperation = "destination-in"; g.drawImage(img, 0, 0); } tints.set(k, t); return t;
}
const width = (s, px) => { let w = 0; for (const ch of s) { const g = FONT[ch]; w += (g ? 34.5 - (g[1] + g[2] - 2) : 13) * px / 32; } return w; };
function raw(s, x, y, px, col, a, skew) { const t = tinted(fontImg, col), k = px / 32; c.save(); c.globalAlpha *= a; c.transform(1, 0, -skew, 1, skew * (y + px), 0); for (const ch of s) { const g = FONT[ch]; if (g) { c.drawImage(t, g[0] % 16 * 32, (g[0] >> 4) * 32, 32, 32, x - (g[1] - 1) * k, y, px, px); x += (34.5 - (g[1] + g[2] - 2)) * k; } else { if (ch === "-") { c.fillStyle = rgb(col); c.fillRect(x + k, y + 16 * k, 10 * k, 3.4 * k); } x += 13 * k; } } c.restore(); }
function text(s, x, y, px, col = WHITE, o = {}) { if (o.fit) while (px > 7 && width(s, px) > o.fit) px -= .5; if (o.al) x -= width(s, px) * o.al; if (o.sh !== 0) raw(s, x + px * .07, y + px * .07, px, [0, 0, 16], .8, o.sk ?? .1); raw(s, x, y, px, col, o.a ?? 1, o.sk ?? .1); return x + width(s, px); }
const rect = (x0, y0, x1, y1, col, a = 1) => { c.fillStyle = rgb(col, a); c.fillRect(x0, y0, x1 - x0, y1 - y0); };
const rr = (x0, y0, x1, y1, r) => { c.beginPath(); c.roundRect(x0, y0, Math.max(0, x1 - x0), y1 - y0, r); };
// ---- the disc's pictures
const wide = (k, h) => art[k].width * h / art[k].height;
function pic(k, x, y, h, o = {}) { const w = wide(k, h); if (o.al) x -= w * o.al; const i = o.tint ? tinted(art[k], o.tint, "multiply") : art[k]; c.save(); c.globalAlpha *= o.a ?? 1; if (o.add) c.globalCompositeOperation = "lighter"; c.drawImage(i, x, y, w, h); c.restore(); return x + w; }
const stock = (p, x, y, s, a = 1) => { c.save(); c.globalAlpha *= a; c.drawImage(icon[p.ch + "_" + p.col], x, y, s, s); c.restore(); };
// The damage display's digits, in its own colours (ifstatus.c: white at 0%, to 80,0,0 at 300%)
const heat = v => { const k = Math.min(300, v) / 300; return [255 - 175 * k, 255 - 255 * k, 255 - 255 * k].map(Math.round); };
function digits(v, x, y, h, o = {}) {
  const s = String(Math.floor(v)), g = h / 36, lap = 3.5 * g, sign = o.sign !== 0, col = o.sign === 0 ? WHITE : heat(v), ph = h * .72;
  const W = [...s].reduce((w, q) => w + art[q].width * g - lap, 0) + (sign ? wide("%", ph) : lap); if (o.al) x -= W * o.al; if (o.draw === 0) return W;
  for (const q of s) { pic(q, x, y, h, {tint: col}); x += art[q].width * g - lap; }
  return sign ? pic("%", x, y + h * .23, ph, {tint: col}) : x + lap;
}
const PADS = {A: 1, B: 1, C: 1, X: 1.1, Y: 1.1, Z: .72, L: .72, R: .72, updown: 1.42, stick: 1.05};
function button(b, x, y, z = 1, a = 1) { const h = 15 * PADS[b] * z; return pic("btn" + b, x, y - h / 2, h, {a}); }   // Camera Mode's buttons; y: the middle
const buttonWide = (b, z = 1) => wide("btn" + b, 15 * PADS[b] * z);
// ---- the match
const at = (arr, f) => { let lo = 0, hi = arr.length - 1; while (lo < hi) { const m = (lo + hi + 1) >> 1; arr[m][0] <= f ? lo = m : hi = m - 1; } return arr[lo]; };
function doing(a) {   // an action: its kind and its word
  if (a <= 10) return ["gone", "KO"]; if (a <= 13) return ["gone", "Back"]; if (a >= 322 && a <= 324) return ["gone", ""];
  if (a === 14) return ["", "Stand"]; if (a <= 19) return ["", "Walk"]; if (a <= 23) return ["", "Run"]; if (a <= 28) return ["", "Jump"]; if (a <= 37) return ["", "Fall"]; if (a === 38) return ["hit", "Hit"]; if (a <= 41) return ["", "Crouch"]; if (a <= 43) return ["", "Land"];
  if (a <= 69) return ["attack", a <= 49 ? "Jab" : a === 50 ? "Dash attack" : a <= 55 ? "Forward tilt" : a === 56 ? "Up tilt" : a === 57 ? "Down tilt" : a <= 62 ? "Forward smash" : a === 63 ? "Up smash" : a === 64 ? "Down smash" : ["Neutral air", "Forward air", "Back air", "Up air", "Down air"][a - 65]];
  if (a <= 74) return ["lag", "Landing"]; if (a <= 91) return ["hit", "Hit"]; if (a >= 341) return ["special", "Special"];
  if (a >= 178 && a <= 182) return ["shield", "Shield"]; if (a >= 183 && a <= 198) return ["hit", "Down"]; if (a >= 199 && a <= 204) return ["dodge", "Tech"]; if (a >= 205 && a <= 211) return ["hit", "Dazed"];
  if (a === 217) return ["grab", "Pummel"]; if (a >= 219 && a <= 222) return ["grab", ["Forward throw", "Back throw", "Up throw", "Down throw"][a - 219]]; if (a >= 212 && a <= 218) return ["grab", "Grab"]; if (a >= 223 && a <= 232) return ["hit", "Grabbed"];
  if (a === 233 || a === 234) return ["dodge", "Roll"]; if (a === 235) return ["dodge", "Spot dodge"]; if (a === 236) return ["dodge", "Air dodge"]; if (a >= 239 && a <= 244) return ["hit", "Thrown"]; if (a >= 252 && a <= 263) return ["ledge", "Ledge"]; return ["", ""];
}
const KCOL = {"": [66, 66, 92], special: [226, 150, 40], attack: [226, 88, 40], lag: [128, 84, 60], hit: [196, 44, 122], shield: [52, 130, 220], grab: [140, 80, 210], dodge: [40, 164, 150], ledge: [176, 150, 50], gone: [34, 32, 46]};
const KART = {hit: "spark", shield: "shield", grab: "fist", attack: "slash", lag: "dust"};
const good = k => k.kill || k.m.length >= 4, CLIP = 480, START = m => m.clip ? m.s : m.s - 30;
const clock = f => { f = Math.max(0, f - FIRST); const s = Math.floor(f / 60); return Math.floor(s / 60) + ":" + String(s % 60).padStart(2, "0"); };
let G, C, P, byPort, moments, LAST, SPAN, SHOT, EVERY, page, TOP, match = "";
const PAGES = {two: im(png + PAGE_PNG), four: im(png + FOUR_PNG)};
// Made up, to see a self-destruct: Fox's second stock goes without a hit near it.
const alone = () => { const g = structuredClone(GAME); g.conv = g.conv.filter(k => !(k.d === 0 && k.e > 1000 && k.e < 1300)); const p = g.players[0], q = f => (f - FIRST) >> 2; for (let i = q(1000); i <= q(1267); i++) p.pct[i] = p.pct[q(1000)]; return g; };
function load(name) {
  full = false; big = 0;
  match = name; const four = name === "four"; G = four ? TLDATA.four : name === "sd" ? alone() : GAME; SHOT = four ? TLDATA.four.shots : SHOTS; EVERY = four ? G.every : 4; page = four ? PAGES.four : PAGES.two;
  hold.clear(); lastShot = null; LAST = G.last; P = G.players; byPort = {}; SPAN = [LAST - FIRST, 1200, 240]; TOP = Math.max(120, ...P.map(p => Math.max(...p.pct)));
  C = structuredClone(four ? COMBOS.four : COMBOS.two); if (name === "sd") C = C.filter(k => !(k.d === 0 && k.e > 1000 && k.e < 1300));   // the combo finder's (replay_combos.h)
  for (const p of P) for (const d of p.deaths) { const near = k => k.kill && k.d === p.port && Math.abs(k.e - d) < 30; if (!C.some(near) && G.conv.some(near)) { const l = C.filter(k => k.d === p.port && k.e <= d).pop(); if (l) { l.kill = 1; l.e = d; } } }   // out of its reach (a fall later): what sent them, then the KO
  moments = []; for (const k of C) if (good(k)) moments.push({s: k.s, e: k.e, a: k.a, d: k.d, k});
  P.forEach((p, i) => { p.i = i; byPort[p.port] = p; p.lives = []; let s = FIRST;
    p.deaths.forEach((d, j) => { const k = G.conv.find(k => k.kill && k.d === p.port && Math.abs(k.e - d) < 30); p.lives.push({s, e: d, n: 4 - j, by: k ? k.a : -1, top: Math.max(...p.pct.slice(Math.max(0, ((d - FIRST) >> 2) - 8), ((d - FIRST) >> 2) + 1))}); s = d; if (!k) moments.push({s: d - 90, e: d, a: -1, d: p.port, sd: 1}); });
    if (4 - p.deaths.length > 0) p.lives.push({s, e: LAST, n: 4 - p.deaths.length});
    p.runs = []; p.act.forEach(([f, a], j) => { const [kind, say] = doing(a), e = (p.act[j + 1] || [LAST])[0], z = p.runs[p.runs.length - 1]; if (z && z.kind === kind && z.say === say) z.e = e; else p.runs.push({s: f, e, kind, say}); }); });
  const f = four ? G.clip : 2345; moments.push({s: Math.max(FIRST, f - CLIP), e: f, clip: 1, a: -1, d: -1}); moments.sort((a, b) => START(a) - START(b));
  play = false; speed = 1; zoom = plain ? -1 : 0; simp = plain ? 1 : 0; sel = cut = win = fade = null; msgT = -1e9; const m = name === "sd" ? moments.find(m => m.sd) : moments[0]; now = Math.max(FIRST, START(m)); sel = m; aim(); view0 = want0; view1 = want1; tabs();
}
// ---- state and controls: the built page's
let now = 0, play = false, acc = 0, speed = 1, zoom = -1, plain = true, simp = 1, mouse = null, full = false, big = 0, pressed = 0, light = 1, view0 = 0, view1 = 1, want0 = 0, want1 = 1, sel = null, cut = null, win = null, msg = "", msgT = -1e9, T = 0, fade = null;
const LIT = 150, DIMMED = .45;   // full screen: playing (at once on A, else 2.5 seconds after the last button) the timeline is dim and the words are gone; paused it stays lit
const SPD = [.125, .25, .5, 1, 2, 4], note = s => { msg = s; msgT = T; };
const inside = m => now >= START(m) && now <= m.e, cur = () => sel && inside(sel) ? sel : moments.filter(m => !m.clip && inside(m)).pop() || moments.filter(inside).pop();
function aim() { if (zoom < 1) { want0 = FIRST; want1 = LAST; return; } const s = SPAN[zoom]; want0 = Math.max(FIRST, Math.min(LAST - s, now - s / 2)); want1 = want0 + s; }
function go(f) { now = Math.max(FIRST, Math.min(LAST, f)); if (cut) { const e = cut.end ? "e" : "s"; cut[e] = now; if (cut.s > cut.e) { [cut.s, cut.e] = [cut.e, cut.s]; cut.end ^= 1; } } aim(); }
function press(b) {
  pressed = T;
  if (fade) { if (b === "b" || b === "a") fade = null; return; }
  if (win) {
    const two = P.length === 2;
    if (b === "up" || b === "down") win.i = (win.i + (b === "up" ? 4 : 1)) % 5;
    else if ((b === "left" || b === "right" || b === "a") && win.i === 0) { if (two) win.you ^= 1; }
    else if ((b === "left" || b === "right" || b === "a") && win.i === 1) win.other ^= 1;
    else if (b === "b") win = null;
    else if (b === "a") { const len = cut.e - cut.s;
      if (win.i === 4) { note("Saved " + clock(FIRST + len) + " as a clip"); win = cut = null; }
      else if (!two) note("The Lab takes matches of two players"); else if (len > 3600) note("The Lab records a minute at most");
      else if (win.i === 3) { note("Saved to the Lab's recordings"); win = cut = null; }
      else fade = {t: T, you: P[win.you], he: P[win.you ^ 1], other: win.other}; }
    return;
  }
  if (b === "y") { full = !full; return; }
  const step = zoom === 2 ? 10 : zoom === 1 ? 30 : 60;
  if (b === "left") go(now - step); else if (b === "right") go(now + step);
  else if (b === "fl") { play = false; go(now - 1); } else if (b === "fr") { play = false; go(now + 1); }
  else if (b === "slow" || b === "fast") speed = SPD[Math.max(0, Math.min(5, SPD.indexOf(speed) + (b === "fast" ? 1 : -1)))];
  else if (b === "z") { zoom = zoom === 2 ? -1 : zoom + 1; plain = zoom < 0; aim(); }
  else if (b === "l" || b === "r") { if (cut) { cut.end = b === "r" ? 1 : 0; now = cut.end ? cut.e : cut.s; aim(); } else if (!full) note("The other tabs stay as they are"); }
  else if (b === "down") { const m = moments.find(m => START(m) > now + 1); if (m && !cut) { go(START(m)); sel = m; } }
  else if (b === "up") { const m = moments.filter(m => START(m) < now - (play ? 45 : 1)).pop(); if (m && !cut) { go(START(m)); sel = m; } }
  else if (b === "x") { if (cut) return; const m = cur(); play = false; cut = m && m.clip ? {s: m.s, e: m.e, end: 0} : m ? {s: Math.max(FIRST, m.s - 60), e: Math.min(LAST, m.e + 60), end: 0} : {s: now, e: Math.min(LAST, now + 300), end: 1}; now = cut.end ? cut.e : cut.s; aim(); }
  else if (b === "b") { if (cut) cut = null; else if (zoom > 0) { zoom = 0; aim(); } else if (full) full = false; else note("B goes back to the list"); }
  else if (b === "a") { if (cut) { if (cut.e - cut.s < 60) { note("At least a second is needed"); return; } const m = cur(); win = {i: 2, you: m && m.a >= 0 ? byPort[m.a].i : 0, other: 0, t: T}; return; } play = !play; if (play) pressed = -1e9; if (play && now >= LAST) now = FIRST; }
}
// ---- the lanes
const X0 = 86, X1 = 606, Y0 = 338, Y1 = 404, R0 = 365, R1 = 377, fx = f => X0 + (X1 - X0) * (f - view0) / (view1 - view0), sees = (s, e) => fx(e) >= X0 - 40 && fx(s) <= X1 + 40;
const hold = new Map(); let lastShot = null;
function shot(f) { const i = Math.max(0, Math.min(SHOT.length - 1, Math.round((f + 125) / EVERY) - 1)); let g = hold.get(i); if (!g) { g = new Image(); g.src = "data:image/jpeg;base64," + SHOT[i]; hold.set(i, g); if (hold.size > 90) hold.delete(hold.keys().next().value); } if (g.complete && g.naturalWidth) lastShot = g; return lastShot; }
const hurt = (p, f) => p.pct[Math.max(0, Math.min(p.pct.length - 1, Math.floor((f - FIRST) / 4)))];
const place = i => P.length > 2 ? [[338.5, 351.5, 377.5, 390.5][i], 12.5] : [[339, 377][i], 26];
function head(p, y, h) {   // what the match's own display says at the cursor: stocks and damage
  const life = p.lives.find(l => now < l.e) || (p.deaths.length < 4 ? p.lives[p.lives.length - 1] : null), n = life ? life.n : 0;
  if (h > 20) { for (let i = 0; i < Math.max(1, n); i++) stock(p, 28 + i * 12.5, y - .5, 13, n ? 1 : .3); if (n) digits(hurt(p, now), 79, y + 12, 15, {al: 1}); }
  else { stock(p, 27, y, 12.5, n ? 1 : .3); if (n) { text("x" + n, 39.5, y + 2, 9, WHITE, {sk: 0}); digits(hurt(p, now), 82.5, y + (hurt(p, now) > 99 ? 1.4 : .8), hurt(p, now) > 99 ? 9.6 : 11, {al: 1}); } }
}
function lane(p, y, h, m) {
  const col = PC[p.port], two = h > 20, close = view1 - view0 < 700, near = view1 - view0 < 2400, yb = close ? (two ? y + 12.5 : y) : y + h, mh = yb - y;
  c.save(); c.beginPath(); c.rect(X0 - 1, y - 6, X1 - X0 + 2, h + 12); c.clip();
  // one plate for each stock
  for (const l of p.lives) if (sees(l.s, l.e)) { rr(fx(l.s) + (l.s > FIRST ? 1 : 0), y + .4, fx(l.e) - 1, y + h - .4, 3.5); c.fillStyle = rgb(mix(col, NIGHT, .76)); c.fill(); c.strokeStyle = rgb(mix(col, NIGHT, .42)); c.lineWidth = .8; c.stroke(); }
  // the damage taken, climbing; brighter while somebody is hitting them
  if (mh > 4) {
    const top = f => yb - 1.2 - (mh - 2.5) * Math.min(1, hurt(p, f) / TOP);
    const hill = (a, b, fill, line) => { a = Math.max(a, X0); b = Math.min(b, X1); if (b <= a) return; const F = x => view0 + (view1 - view0) * (x - X0) / (X1 - X0); c.beginPath(); c.moveTo(a, yb - 1); for (let x = a; x < b; x += .5) c.lineTo(x, top(F(x))); c.lineTo(b, top(F(b - .01))); c.lineTo(b, yb - 1); c.closePath(); c.fillStyle = fill; c.fill(); if (line) { c.beginPath(); for (let x = a; x < b; x += .5) c.lineTo(x, top(F(x))); c.strokeStyle = line; c.lineWidth = 1; c.stroke(); } };
    for (const l of p.lives) if (sees(l.s, l.e)) hill(fx(l.s) + 1.5, fx(l.e) - 1.5, rgb(mix(col, NIGHT, .38)), rgb(mix(col, WHITE, .2)));
    for (const k of C) if (k.d === p.port && good(k) && sees(k.s, k.e)) { const a = fx(k.s), b = Math.max(a + 2, fx(k.e) - 1.5); rect(a, y + 1, b, yb - 1, WHITE, .07); hill(a, b, rgb(mix(col, WHITE, .16)), rgb(mix(col, WHITE, .6))); }
  }
  // close up: what they are doing, in words
  if (close) { const y0 = two ? y + 13.5 : y + 1, y1 = y + h - 1, z = two ? 9 : 8.5;
    for (const r of p.runs) { if (r.e < view0 || r.s > view1 || !r.say) continue; const a = Math.max(X0, fx(r.s)), b = Math.min(X1, fx(r.e) - .6), k = KART[r.kind]; if (b - a < .5) continue; rr(a, y0, b, y1, Math.min(2.5, (b - a) / 2)); c.fillStyle = rgb(KCOL[r.kind], r.kind ? 1 : .55); c.fill();
      let x = a + 2, w = b - a - 3; const full = width(r.say, z), iw = k ? 11 : 0; if (k && (w >= full + iw || w < full && w >= 9)) { pic(k, a + 1.5, y0 + .2, y1 - y0 - .4, k === "fist" ? {} : {add: 1}); x += iw; w -= iw; }
      if (w >= full * .82) text(r.say, x + Math.max(0, (w - full) / 2), y0 + (y1 - y0 - z) / 2 - .3, z, r.kind ? WHITE : LABEL, {sk: 0, fit: w + .5}); } }
  // a hit: the game's own spark
  if (mh > 4) for (const k of G.conv) if (k.d === p.port && sees(k.s, k.e)) for (let i = 0, was = -99; i < k.m.length; i++) { const h1 = k.m[i]; if (fx(h1[0]) - was < (two ? 4 : 5)) continue; was = fx(h1[0]); const s = (two ? 15 : near ? 11 : 8), v = Math.max(y + 3, yb - 1.2 - (mh - 2.5) * Math.min(1, hurt(p, h1[0] + 4) / TOP)); pic("spark", fx(h1[0]) - s / 2, v - s / 2, s, {add: 1}); }
  const hh = two ? 10.5 : 9.5, ko = (k, f) => { const w = wide(k, hh), x = Math.min(fx(f) - w / 2, X1 - w); return [x, x + w]; };
  // what is written on a stock: how many are left, and the damage it went at
  if (!close) for (const l of p.lives) if (sees(l.s, l.e)) { const a = fx(l.s) + (l.s > FIRST ? ko("KO", l.s)[1] - fx(l.s) + 1 : 2), b = l.by === undefined ? fx(l.e) - 3 : ko(l.by < 0 ? "SD" : "KO", l.e)[0], s = two ? 11.5 : 11, room = b - a, dw = l.top ? digits(l.top, 0, 0, two ? 12.5 : 10.5, {draw: 0}) : 0;
    const show = !two ? 1 : Math.min(l.n, Math.max(1, Math.floor((room - s) / 9) + 1)); if (room > 9) for (let i = 0; i < show; i++) stock(p, a + i * 9, two ? y + 1 : y + .7, s);
    if (!two && room > 26) text("x" + l.n, a + 11.5, y + 1.6, 8.5, WHITE, {sk: 0});
    if (l.top && l.by !== undefined && fx(l.e) <= X1 + 1 && room > (two ? dw : dw + 28)) digits(l.top, b, two ? y + 12.5 : y + 1, two ? 12.5 : 10.5, {al: 1}); }
  if (near && !close && two) for (const k of C) if (k.d === p.port && hits(k) > 1 && fx(k.e) - fx(k.s) > 44) text(hits(k) + " hits", (fx(k.s) + fx(k.e)) / 2, y + 1.5, 9.5, WHITE, {al: .5, sk: 0});
  for (const l of p.lives) if (l.by !== undefined && sees(l.e, l.e)) { const k = l.by < 0 ? "SD" : "KO", [x, x1] = ko(k, l.e); if (x1 > X0) pic(k, x, close ? y - 1 : y + (h - hh) / 2, hh, {tint: l.by < 0 ? WHITE : mix(PC[l.by], WHITE, .3)}); }
  if (m && !m.clip && !cut && m.d === p.port) { c.strokeStyle = rgb(GOLD, .7 + .3 * Math.sin(T / 12)); c.lineWidth = 1.6; rr(Math.max(X0, fx(m.s) - 2), y - .4, Math.min(X1, Math.max(fx(m.s) + 5, fx(m.e) + 1)), y + h + .4, 3.5); c.stroke(); }
  c.restore();
}
const hits = k => k.m.reduce((n, m) => n + m[2], 0);
function finder(a, b, y0, y1, col, w = 1.8) {   // Camera Mode's viewfinder corners, around what is kept
  const n = Math.min(9, (b - a) / 3); c.strokeStyle = "rgba(0,0,0,.75)"; for (const pass of [w + 1.6, w]) { c.lineWidth = pass; for (const [x, s] of [[a, 1], [b, -1]]) for (const [y, t] of [[y0, 1], [y1, -1]]) { c.beginPath(); c.moveTo(x + s * n, y); c.lineTo(x + s * 2.5, y); c.quadraticCurveTo(x, y, x, y + t * 2.5); c.lineTo(x, y + t * n); c.stroke(); } c.strokeStyle = rgb(col); }
}
function ruler(m) {
  const span = view1 - view0, step = span > 6000 ? 1800 : span > 3000 ? 900 : span > 700 ? 300 : 60, x = fx(now), used = [];
  c.save(); c.beginPath(); c.rect(X0 - 2, R0 - 4, X1 - X0 + 4, R1 - R0 + 8); c.clip(); rect(X0, 370.6, X1, 371.4, WHITE, .16);
  if (!cut && fx(FIRST) > X0 - 40) used.push([fx(FIRST), pic("Go", fx(FIRST), R0 - 1.5, 15) + 2]); if (!cut && fx(LAST) < X1 + 50) { const w = wide("Game", 14); pic("Game", fx(LAST) - w, R0 - 1, 14); used.push([fx(LAST) - w - 2, fx(LAST)]); }
  if (!cut) for (const q of moments) if (q.clip && sees(q.s, q.e)) { const w = width("Your clip", 9), e = Math.min(X1, fx(q.e)); if (fx(q.e) - fx(q.s) > w - 30 && (x + 15 < e - w - 4 || x - 15 > e)) { text("Your clip", e - 4, 366, 9, VALUE, {al: 1, sk: 0}); used.push([e - w - 8, e + 2]); } }
  if (cut) used.push([fx(cut.s) - 30, fx(cut.s) + 2], [fx(cut.e) - 2, fx(cut.e) + 30]); else used.push([x - 14, x + 14]);
  for (let f = FIRST + Math.ceil((view0 - FIRST) / step) * step; f < view1; f += step) { const q = fx(f), s = clock(f), w = width(s, 9) / 2; rect(q - .4, R0 + .5, q + .4, R0 + 2.5, WHITE, .5); rect(q - .4, R1 - 2.5, q + .4, R1 - .5, WHITE, .5); if (q - w > X0 && q + w < X1 && !used.some(([a, b]) => q + w > a && q - w < b)) text(s, q, 366.2, 9, DIM, {al: .5, sk: 0}); }
  c.restore();
}
function marks(m) {
  for (const q of moments) if (q.clip && !cut && sees(q.s, q.e)) { const on = q === m; c.save(); c.beginPath(); c.rect(X0 - 2, Y0 - 3, X1 - X0 + 4, Y1 - Y0 + 6); c.clip(); if (on) rect(fx(q.s), Y0, fx(q.e), Y1, GOLD, .12); finder(fx(q.s), fx(q.e), Y0 + .5, Y1 - .5, on ? GOLD : mix(GOLD, NIGHT, .25), on ? 2.2 : 1.4); c.restore(); }
  if (cut) { const a = Math.max(X0, Math.min(X1, fx(cut.s))), b = Math.max(X0, Math.min(X1, fx(cut.e))); rect(X0 - 1, Y0 - 1, a, Y1 + 1, NIGHT, .7); rect(b, Y0 - 1, X1 + 1, Y1 + 1, NIGHT, .7);
    c.save(); c.beginPath(); c.rect(X0 - 40, Y0 - 3, X1 - X0 + 48, Y1 - Y0 + 6); c.clip(); finder(fx(cut.s), fx(cut.e), Y0 + .5, Y1 - .5, GOLD, 2.2); c.restore();
    const y = (R0 + R1) / 2, w = buttonWide("L", 1), pulse = 1.08 + .08 * Math.sin(T / 10);   // the button that takes each end stands beside it
    for (const [k, x, on] of [["L", a, !cut.end], ["R", b, cut.end]]) { rect(x - 1, Y0, x + 1, Y1, on ? WHITE : GOLD, on ? 1 : .8); const z = on ? pulse : .85, ww = w * z; let q = k === "L" ? x - 4 - ww : x + 4; if (k === "R" && q + ww > X1 + 4) q = X1 + 4 - ww; if (k === "L" && b + 4 + w * pulse > X1 + 4) q = Math.min(q, X1 - w * pulse - ww); button(k, q, y, z, on ? 1 : .7); if (on) button(k, q, y, z); } }
  else { const x = fx(now), s = clock(now), w = width(s, 10) / 2 + 3.5, q = Math.max(X0 + w - 4, Math.min(X1 - w + 4, x)); rect(x - 1.6, Y0 - 1, x + 1.6, Y1 + 1, [0, 0, 0], .7); rect(x - .8, Y0 - 1, x + .8, Y1 + 1, WHITE); rr(q - w, R0 - .5, q + w, R1 + .5, 3); c.fillStyle = "rgb(240,240,248)"; c.fill(); text(s, q, 365.8, 10, [16, 14, 40], {al: .5, sk: 0, sh: 0}); }
}
// ---- the line under them: what is at the cursor
function who(p, x, y, fit = 86) { stock(p, x, y - 1, 24); const n = NAME[p.ch]; let px = 15; while (px > 7 && width(n, px) > fit) px -= .5; text(n, x + 27, y + 11 - px / 2, px, mix(PC[p.port], WHITE, .45)); return x + 27 + width(n, px); }
function card(m, y = 411) {
  const right = 606, end = right;
  if (cut) { const L = cut.e - cut.s; let x = text(`${clock(cut.s)} to ${clock(cut.e)}`, 30, y + 4, 15, VALUE) + 18; x = text(`${(L / 60).toFixed(1)} seconds`, x, y + 4, 15) + 24; button(cut.end ? "R" : "L", x, y + 11.5); text(`Moving the ${cut.end ? "end" : "start"}`, x + buttonWide("L") + 6, y + 5, 13, LABEL); return; }
  if (!m) {   // the whole match: everybody's KOs
    let x = 30; for (const p of P) { const n = G.conv.filter(k => k.kill && k.a === p.port).length; stock(p, x, y, 21); x = pic("KOs", x + 23, y + 4.5, 13) + 1; x = digits(n, x, y + 1, 20, {sign: 0}) + (P.length > 2 ? 9 : 20); }
    const some = (n, s) => `${n} ${s}${n === 1 ? "" : "s"}`, say = some(moments.filter(q => q.k && !q.k.kill).length, "combo") + "   " + some(moments.filter(q => q.clip).length, "clip"); text(say, end, y + 5.5, 12, LABEL, {al: 1, sk: 0, fit: end - x}); return; }
  if (m.clip) { finder(31, 57, y + 1, y + 22, GOLD, 1.8); c.beginPath(); c.arc(44, y + 11.5, 4, 0, 7); c.fillStyle = "rgb(235,50,50)"; c.fill(); const x = text("Your clip", 66, y + 4, 15, VALUE) + 14; text(`The ${Math.round((m.e - m.s) / 60)} seconds before you pressed`, x, y + 5, 13, LABEL, {fit: end - x}); return; }
  const d = byPort[m.d];
  if (m.sd) { let x = who(d, 30, y) + 14; x = pic("SD", x, y + 1, 21) + 14; x = text("Self-Destruct", x, y + 4, 15, VALUE) + 14; text("at", x, y + 5, 13, LABEL); digits(hurt(d, m.e - 8), x + 24, y, 22); return; }
  const k = m.k, four = P.length > 2; let x = who(byPort[k.a], 30, y, 80) + 7; x = pic("arrow", x, y + 5, 13, {tint: GOLD}) + 5; stock(d, x, y - 1, 24); x += 27;
  x = digits(k.p0, x, y + 1, 21) + 3; x = pic("arrow", x, y + 8, 8, {tint: LABEL}) + 3; x = digits(k.p1, x, y - .5, 24) + 13;
  x = digits(hits(k), x, y - .5, 24, {sign: 0}) + 3; x = (hits(k) > 1 && !k.combo ? text("hits, a string", x + 2, y + 4.5, 13) : hits(k) > 1 ? pic("Hits", x, y + 1.5, 20) : text("hit", x + 2, y + 4, 15)) + 14;
  const last = MOVE[k.m[k.m.length - 1][1]] || "", kw = k.kill ? wide("KO", 22) + 6 : 0, fit = end - x - kw; if (last && fit > 24) { text("Last hit", x, y - 1.5, 9, DIM, {sk: 0}); x = text(last, x, y + 8, 14, k.kill ? VALUE : WHITE, {fit}) + 6; }
  if (k.kill) pic("KO", Math.min(x, end - kw + 6), y + .5, 22, {tint: mix(PC[k.a], WHITE, .3)});
}
function hints(list, y) {   // and at the right end, the speed and the frame when they matter
  const side = cut ? [] : [speed !== 1 ? "Speed x" + (speed < 1 ? "1/" + 1 / speed : speed) : "", zoom === 2 ? "Frame " + (now - FIRST | 0) : ""].filter(Boolean), sw = side.length ? Math.max(...side.map(s => width(s, 9.5))) + 12 : 0;
  side.forEach((s, i) => text(s, 606, y + (side.length > 1 ? -10.5 : -5) + i * 10.5, 9.5, VALUE, {al: 1, sk: 0}));
  let x = 30; const one = 11, w = list.reduce((s, [b, t]) => s + b.reduce((q, k) => q + buttonWide(k, .9) + 1.5, 0) + 2.5 + width(t, one), 0), gap = Math.min(15, (576 - sw - w) / (list.length - 1)); for (const [b, s] of list) { for (const k of b) x = button(k, x, y, .9) + 1.5; x = text(s, x + 2.5, y - 6, one, LABEL, {sk: 0}) + gap; } }
function detailed(m) {
  P.forEach((p, i) => { const [y, h] = place(i); head(p, y, h); lane(p, y, h, m); }); ruler(m);
  if (zoom > 0) { rr(X0, 405.4, X1, 408.4, 1.5); c.fillStyle = "rgba(255,255,255,.14)"; c.fill(); const g = f => X0 + (X1 - X0) * (f - FIRST) / (LAST - FIRST); rr(g(view0), 405, g(view1), 408.8, 1.8); c.fillStyle = rgb(LABEL); c.fill(); for (const p of P) for (const l of p.lives) if (l.by !== undefined) rect(g(l.e) - .7, 404.6, g(l.e) + .7, 409.2, l.by < 0 ? WHITE : PC[l.by]); }
  marks(m);
}
// ---- the simple timeline: the spectate window's bar (lobby_spectate_draw.inc, timeline): its box, its track, a stock's icon
// where it was lost, the clips' flags, the small picture under the mouse. One track for everybody.
const S0 = 28, S1 = 612, U0 = 345, U1 = 369, Q0 = 72, Q1 = 566, sx = f => Q0 + (Q1 - Q0) * (f - FIRST) / (LAST - FIRST), fromS = x => FIRST + (LAST - FIRST) * Math.max(0, Math.min(1, (x - Q0) / (Q1 - Q0)));
function boxed(x0, y0, x1, y1) { rr(x0, y0, x1, y1, 6); c.fillStyle = "rgba(5,5,10,.86)"; c.fill(); c.strokeStyle = "rgb(158,153,168)"; c.lineWidth = 1.6; c.stroke(); }
function simple(m) {
  const y = (U0 + U1) / 2, x = sx(now); boxed(S0, U0, S1, U1); text(clock(now), 36, y - 6.2, 12, WHITE, {sk: 0}); if (!cut) text(clock(LAST), 604, y - 6.2, 12, DIM, {al: 1, sk: 0});
  rect(Q0, y - 2, Q1, y + 2, WHITE, .25); rect(Q0, y - 2, x, y + 2, GOLD);
  if (m && m.k && !cut) { const a = sx(m.s), b = Math.max(a + 4, sx(m.e)); rr(a - 1, y - 4.5, b + 1, y + 4.5, 3); c.strokeStyle = rgb(WHITE, .7 + .3 * Math.sin(T / 12)); c.lineWidth = 1.5; c.stroke(); }
  if (cut) { const a = sx(cut.s), b = Math.max(a + 2, sx(cut.e)); rect(Q0, y - 2, Q1, y + 2, NIGHT, .55); rect(a, y - 2, b, y + 2, GOLD); }
  for (const p of P) for (const d of p.deaths) stock(p, sx(d) - 8.5, y - 8.5, 17, d <= now ? 1 : .6);
  for (const q of moments) if (q.clip) { const f = sx(q.e); if (q === m && !cut) rect(sx(q.s), y - 2, f, y + 2, WHITE, .6); rect(f - .7, U0 - 7, f + .7, U1 - 2, GOLD); c.fillStyle = rgb(GOLD); c.beginPath(); c.moveTo(f, U0 - 7); c.lineTo(f - 9, U0 - 3); c.lineTo(f, U0 + 1); c.fill(); }
  if (cut) { const a = sx(cut.s), b = sx(cut.e), w = buttonWide("L"); finder(a, Math.max(b, a + 5), U0 + 1.5, U1 - 1.5, GOLD, 2.2);
    for (const [k, q, on] of [["L", a, !cut.end], ["R", b, cut.end]]) { if (on) rect(q - 1, U0 + 1, q + 1, U1 - 1, WHITE); const z = on ? 1.05 + .06 * Math.sin(T / 10) : .85, ww = w * z, at = Math.max(S0 + 2, Math.min(S1 - ww - 2, k === "L" ? q - 4 - ww : q + 4)); button(k, at, y, z, on ? 1 : .7); if (on) button(k, at, y, z); } }
  else rect(x - 1.8, U0 + 3, x + 1.8, U1 - 3, WHITE);
}
function chain(m, y) {   // the combo's moves in their order
  if (cut || !m || !m.k) return; const l = m.k.m.map(q => MOVE[q[1]] || "A hit"); if (l.length < 2) return;
  let z = 13; const long = (n, more) => l.slice(0, n).reduce((w, s) => w + width(s, z) + 18, more); while (z > 9.5 && long(l.length, -18) > 576) z -= .5;
  let n = l.length, x = 30; if (long(n, -18) > 576) while (n > 1 && long(n, 12) > 576) n--;
  l.slice(0, n).forEach((s, i) => { x = text(s, x, y + (13 - z) / 2, z, i === l.length - 1 && m.k.kill ? VALUE : WHITE, {sk: 0}); if (i < l.length - 1) x = pic("arrow", x + 6, y + 3, 8, {tint: GOLD}) + 6; }); if (n < l.length) text("+" + (l.length - n), x, y + (13 - z) / 2, z, DIM, {sk: 0});
}
function small(q) {   // the spectate window's small picture
  const f = fromS(q), i = Math.max(0, Math.min(SHOT.length - 1, Math.round((f + 125) / EVERY) - 1)), k = i; let g = hold.get(k); if (!g) { g = new Image(); g.src = "data:image/jpeg;base64," + SHOT[i]; hold.set(k, g); if (hold.size > 90) hold.delete(hold.keys().next().value); } if (!g.complete || !g.naturalWidth) return;
  const x = Math.max(S0, Math.min(S1 - 108, sx(f) - 54)); boxed(x, U0 - 92, x + 108, U0 - 4); c.drawImage(g, x + 4, U0 - 88, 100, 75); rect(x + 4, U0 - 24, x + 104, U0 - 13, [0, 0, 0], .55); text(clock(f), x + 54, U0 - 23.5, 10, WHITE, {al: .5, sk: 0});
}
function draw() {
  const m = cur(), e = simp * simp * (3 - 2 * simp), f = big * big * (3 - 2 * big), s = shot(now), bw = (a, b) => a + (b - a) * f;
  c.drawImage(page, 0, 0, 640, 480); rect(424, 318, 606, 334, [10, 9, 24]); text("Y  Full screen     B  Back", 610, 321, 11, [200, 200, 220], {al: 1, sk: 0, a: .8});
  if (T - msgT < 240) { rect(330, 33, 612, 53, [8, 50, 22]); text(msg, 608, 36, 13, VALUE, {al: 1, fit: 270}); }
  rect(27, 337, 613, 471, [7, 6, 20]); c.strokeStyle = "rgba(170,175,190,.8)"; c.lineWidth = 1.2; c.save(); c.beginPath(); c.rect(20, 440, 600, 32); c.clip(); rr(24.5, 316, 615.5, 466, 8); c.stroke(); c.restore();
  // the match: in its place on the page, or over everything
  if (f > 0) rect(0, 0, 640, 480, [0, 0, 0], f); const x0 = bw(162, 0), y0 = bw(64, 0), x1 = bw(478, 640), y1 = bw(301, 480); if (s) c.drawImage(s, x0, y0, x1 - x0, y1 - y0);
  if (f < 1) { c.strokeStyle = rgb([14, 210, 65], 1 - f); c.lineWidth = 4; rr(x0 - 2, y0 - 2, x1 + 2, y1 + 2, 6); c.stroke(); }
  const lit = 1 - f + f * light, over = 1 - f + f * (DIMMED + (1 - DIMMED) * light), list = cut ? [[["L", "R"], "Start or end"], [["stick"], "Move it"], [["C"], "One frame"], [["A"], "Use it"], [["B"], "Cancel"]] : [[["A"], play ? "Pause" : "Play"], [["updown"], "KOs and combos"], [["X"], "Cut out"], [["Z"], zoom < 0 ? "More detail" : zoom === 2 ? "Simple" : "Zoom"], [["C"], "Frame, speed"]];
  if (f > 0) { const shade = (y0, y1, a) => { const g = c.createLinearGradient(0, y0, 0, y1); g.addColorStop(0, `rgba(0,0,8,${a})`); g.addColorStop(1, "rgba(0,0,8,0)"); c.fillStyle = g; c.fillRect(0, Math.min(y0, y1), 640, Math.abs(y1 - y0)); }; shade(0, 66, .85 * f * light); if (e < 1) shade(480, 380, .7 * f * over * (1 - e)); }
  if (e > 0) { c.save(); c.globalAlpha = e * over; c.translate(0, (1 - e) * 14 + 103 * f); simple(m); c.restore(); if (f < 1) { c.save(); c.globalAlpha = e * Math.max(0, 1 - 4 * f); chain(m, 416); c.restore(); } }
  if (e < 1) { c.save(); c.globalAlpha = (1 - e) * over; c.translate(0, -e * 10 + 63 * f); detailed(m); c.restore(); }
  // the words: under the timeline, or along the top over the full picture, where the match shows nothing
  if (f < .25) { c.save(); c.globalAlpha = 1 - 4 * f; card(m, 411 - 28 * e); hints(list, 450.5); c.restore(); }
  else if (light > 0 && f > .5) { c.save(); c.globalAlpha = (2 * f - 1) * lit; card(m, 9); hints([...list, ...(cut ? [] : [[["B"], "Back"]])], 43); if (T - msgT < 240) text(msg, 320, 440, 13, VALUE, {al: .5}); c.restore(); }
  if (e === 1 && mouse !== null && !win && !fade) { c.save(); c.translate(0, 103 * f); small(mouse); c.restore(); }
  if (win) window_();
  if (fade) { const k = Math.min(1, (T - fade.t) / 20); rect(0, 0, 640, 480, [0, 0, 0], k * .94); if (k === 1) { text("Training CE opens on this frame", 320, 180, 24, WHITE, {al: .5}); text(`You play ${NAME[fade.you.ch]}. ${NAME[fade.he.ch]} ${fade.other ? "stands still." : "repeats the match."}`, 320, 222, 18, VALUE, {al: .5}); text("B  Back to the replay", 320, 270, 14, LABEL, {al: .5}); } }
}
function window_() {   // unchanged
  const k = Math.min(1, (T - win.t + 1) / 9), x0 = 150, x1 = 490, y0 = 118, y1 = 292; rect(0, 0, 640, 480, [0, 0, 0], .45 * k); c.save(); c.translate(320, 205); c.scale(k, k); c.translate(-320, -205);
  rr(x0, y0, x1, y1, 12); c.fillStyle = "rgba(6,4,20,.96)"; c.fill(); c.strokeStyle = "rgb(14,210,65)"; c.lineWidth = 4; c.stroke(); text("Use this part", x0 + 16, y0 + 9, 18, WHITE, {sk: .18}); text(`${((cut.e - cut.s) / 60).toFixed(1)} seconds`, x1 - 16, y0 + 12, 13, VALUE, {al: 1});
  ["You play", "Opponent", "Practice in Training CE", "Save to the Lab", "Save as a clip"].forEach((r, i) => { const y = y0 + 37 + i * 25 + (i > 1 ? 6 : 0), on = i === win.i; if (on) { rr(x0 + 9, y - 2, x1 - 9, y + 19, 8); c.fillStyle = "rgb(255,204,51)"; c.fill(); } const col = on ? [50, 32, 0] : WHITE; text(r, x0 + 20, y + 1, 15, col, {sh: on ? 0 : 1});
    const v = i === 0 ? NAME[P[win.you].ch] : i === 1 ? (win.other ? "Stands still" : "Repeats the match") : ""; if (v) text((on ? "< " : "") + v + (on ? " >" : ""), x1 - 20, y + 1, 15, on ? [50, 32, 0] : VALUE, {al: 1, sh: on ? 0 : 1}); }); c.restore();
}
FONT["<"] = FONT["<"] || FONT["("];
// ---- time and input
function tick() { T++; big = Math.max(0, Math.min(1, big + (full ? 1 : -1) / 14)); const on = !play || cut || win || mouse !== null || T - pressed < LIT; light = Math.max(0, Math.min(1, light + (on ? 1 / 5 : -1 / 20))); simp = Math.max(0, Math.min(1, simp + (zoom < 0 ? 1 : -1) / 12)); if (play && !win && !fade) { now = Math.min(LAST, now + speed); if (now >= LAST) play = false; if (zoom) aim(); } view0 += (want0 - view0) * .25; view1 += (want1 - view1) * .25; if (Math.abs(view0 - want0) < .5 && Math.abs(view1 - want1) < .5) { view0 = want0; view1 = want1; } }
let prev = 0; function loop(t) { if (!auto) return; acc += Math.min(100, t - (prev || t)); prev = t; while (acc >= 16.6) { pads(); tick(); acc -= 16.667; } draw(); requestAnimationFrame(loop); }
const KEY = {ArrowLeft: "left", ArrowRight: "right", ArrowUp: "up", ArrowDown: "down", a: "a", Enter: "a", s: "b", b: "b", Escape: "b", x: "x", z: "z", ",": "fl", ".": "fr", "[": "slow", "]": "fast", q: "l", w: "r", y: "y"};
function tabs() { document.getElementById("go").innerHTML = [["two", "Two players"], ["four", "Four players"], ["sd", "A self-destruct (made up)"]].map(([v, n]) => `<button data-v="${v}" aria-pressed="${v === match}">${n}</button>`).join(""); }
document.getElementById("go").onclick = e => { if (e.target.dataset.v) load(e.target.dataset.v); };
onkeydown = e => { const b = KEY[e.key.length > 1 ? e.key : e.key.toLowerCase()]; if (b) { e.preventDefault(); press(b); } };
const PADB = ["a", "x", "b", "y", "l", "r", "", "z", "", "", "", "", "up", "down", "left", "right"]; let was = {};
function pads() { const g = [...(navigator.getGamepads?.() || [])].find(Boolean); if (!g) return; const n = {}; g.buttons.forEach((b, i) => { if (PADB[i] && b.pressed) n[PADB[i]] = 1; }); const [a, b, cx, cy] = g.axes; if (a < -.5) n.left = 1; if (a > .5) n.right = 1; if (b < -.5) n.up = 1; if (b > .5) n.down = 1; if (cx < -.5) n.fl = 1; if (cx > .5) n.fr = 1; if (cy < -.5) n.fast = 1; if (cy > .5) n.slow = 1; for (const k in n) { was[k] = (was[k] || 0) + 1; if (was[k] === 1 || was[k] > 22 && was[k] % 5 === 0 && ["left", "right", "fl", "fr"].includes(k)) press(k); } for (const k in was) if (!n[k]) delete was[k]; }
const pos = e => { const r = cv.getBoundingClientRect(); return [(e.clientX - r.left) * 640 / r.width, (e.clientY - r.top) * 480 / r.height - (full ? zoom < 0 ? 103 : 63 : 0)]; }; let drag = false;
cv.onpointerdown = e => { const [x, y] = pos(e); if (!win && !fade && y > 335 && y < (zoom < 0 ? 376 : 411) && x > 20) { drag = true; cv.setPointerCapture(e.pointerId); go(zoom < 0 ? fromS(x) : view0 + (view1 - view0) * (x - X0) / (X1 - X0)); } };
cv.onpointerleave = () => mouse = null;
cv.onpointermove = e => { const [mx, my] = pos(e); mouse = zoom < 0 && !drag && my > U0 - 6 && my < U1 + 6 && mx >= Q0 && mx <= Q1 ? mx : null; if (drag) go(zoom < 0 ? fromS(mx) : view0 + (view1 - view0) * (pos(e)[0] - X0) / (X1 - X0)); }; cv.onpointerup = () => drag = false;
let auto = true; load("two"); Promise.all(LOADS).then(() => { window.isReady = true; if (auto) requestAnimationFrame(loop); });
// For checks: FUZZ(5000) presses at random and draws; TEST("four", 20, "x", 30) picks a match, presses and steps without the clock.
window.TEST = async (...s) => { auto = false; for (const q of s) typeof q === "number" ? Array.from({length: q}, tick) : ["two", "four", "sd"].includes(q) ? load(q) : q.startsWith("@") ? go(+q.slice(1)) : press(q); shot(now); await new Promise(r => setTimeout(r, 120)); draw(); };
window.FUZZ = async n => { auto = false; const B = ["up", "down", "left", "right", "a", "b", "x", "y", "z", "l", "r", "fl", "fr", "slow", "fast"]; let bad = 0; for (let i = 0; i < n; i++) { if (i % 900 === 0) load(["two", "four", "sd"][i / 900 % 3]); press(B[Math.random() * B.length | 0]); tick(); draw(); if (!(now >= FIRST && now <= LAST) || view1 <= view0 || cut && cut.s > cut.e) bad++; } const t = performance.now(); for (let i = 0; i < 200; i++) draw(); return {bad, ms: (performance.now() - t) / 200}; };
