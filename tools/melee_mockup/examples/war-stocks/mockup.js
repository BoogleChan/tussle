// War Mode's stocks (docs/war-stocks-mockup-2026-12-25.md). The match display is vanilla's (IfAll.usd). A stock that is taken flies from
// the row it leaves to the row it joins: vanilla's own animation for a stock taken from a team-mate (ifStock_802F7EFC, 802F8298), with
// its two effects, then vanilla's "+1" (ScInfStc, third animation). A player down to one stock: that icon comes down on its place half as large
// again, as Tournament stamps its mark of a win, with LAST beside it and the emblem at full strength.
"use strict";
const MOCKUP = (() => {
const part = (s, i) => { const m = KIT.scenes[s].models; return Array.isArray(m) ? m[i || 0] : Object.values(m)[i || 0]; };
const AT = [-21, -7, 7, 21], Y = -21;                      // ifAll_GetPlayerHUDPosition: four places
const WHO = [[2, 0], [9, 0], [11, 0], [6, 0]];             // character, costume
const PORT = [[.93, .24, .24], [.30, .35, 1], [1, .72, .1], [.1, .62, .25]];
const SETS = [["Two players", [0, 1], [0, 1]], ["Three players", [0, 1, 2], [0, 1, 2]], ["Four players", [0, 1, 2, 3], [0, 1, 2, 3]], ["Teams", [0, 1, 2, 3], [0, 0, 1, 1]]];
const STOCKS = [["Four stocks each", [4, 4, 4, 4]], ["One player on the last stock", [2, 5, 1, 4]], ["Everyone on the last stock", [1, 1, 1, 1]], ["Many stocks", [12, 5, 9, 1]]];
let set = 2, start = 0, have, dmg, out, news, lastAt, wasLast, plus, burst, fly, bits, age, slow = 1, step = 0, turn = 0, vanilla = 0, says = "", over = 0, clock;
const people = () => SETS[set][1], side = i => SETS[set][2][i], foes = i => people().filter(j => side(j) !== side(i) && have[j] > 0);
const FLIGHT = 10, NEVER = -9999, BACK = 72;               // vanilla's flight; the percent comes back 72 frames after a KO (a replay's own frames)
function begin() {
  have = STOCKS[start][1].slice(); dmg = [64, 37, 112, 85]; out = [NEVER, NEVER, NEVER, NEVER]; news = [0, 0, 0, 0]; lastAt = [0, 0, 0, 0].map((_, i) => have[i] === 1 ? NEVER : null); wasLast = [NEVER, NEVER, NEVER, NEVER];
  plus = []; burst = []; fly = []; bits = [null, null, null, null]; age = 0; over = 0; clock = 5 * 3600; says = SETS[set][0] + ". " + STOCKS[start][0] + ".";
}
const JOINT = n => part("stc")[n].t;                       // joints 1-5: the row; 8: "x"; 15, 16: digits
const spot = (i, n) => [AT[i] + JOINT(n)[0], Y + JOINT(n)[1]];
const px = v => 320 + v / KIT.unit, py = v => 240 - v / KIT.unit;
// one KO: the stock goes to `to`. All of it is worked out from the frame it happened, so a rollback draws the same
function ko(i, to) {
  const n = have[i]; have[i]--; out[i] = age; scatter(i);
  if (vanilla) { if (n <= 5) burst.push(["lost", ...spot(i, n), age]); have[to]++; mark(i); mark(to); return; }   // as it is now
  const k = have[to], a = spot(i, n <= 5 ? n : 1), b = spot(to, k >= 1 && k < 5 ? k + 1 : 1);
  if (k <= 1 && lastAt[to] !== null) { wasLast[to] = age; lastAt[to] = null; }   // LAST goes while the stock is on its way
  fly.push({i, to, a, b, at: age}); burst.push(["taken", a[0], a[1], age]); mark(i);
}
function mark(i) { if (have[i] === 1 && lastAt[i] === null) lastAt[i] = age; else if (have[i] !== 1 && lastAt[i] !== null) { wasLast[i] = age; lastAt[i] = null; } }
function scatter(i) {                                       // ifStatus_PercentOnDeathAnimationThink: every figure its own way
  const way = q => (q ? -1 : 1) * (.6083 * Math.random() + .3041); let s = Math.random() < .5 ? 1 : 0;
  bits[i] = [0, 1, 2, 3].map(() => { s = 1 - s; return {vx: way(s), vy: .811 * Math.random() + 1.2165, x: 0, y: 0}; });
}
function hit(i) {
  if (over || have[i] <= 0) return; if (age - out[i] < BACK + 30) { says = "Player " + (i + 1) + " is still coming back."; return; }
  const f = foes(i); if (!f.length) return; const to = f[turn++ % f.length];
  says = "Player " + (to + 1) + " takes a stock from player " + (i + 1) + "." + (have[i] === 1 ? " Player " + (i + 1) + " is out." : have[i] === 2 ? " Player " + (i + 1) + " is on the last stock." : "");
  ko(i, to); end();
}
function trade() {
  const p = people(), a = p[0], b = p.find(j => side(j) !== side(a)); if (over || !have[a] || !have[b] || age - Math.max(out[a], out[b]) < BACK + 30) return;
  says = have[a] === 1 && have[b] === 1 ? "Both lose the last stock on the same frame: each takes the other's, and both play on." : "Players " + (a + 1) + " and " + (b + 1) + " KO each other on the same frame.";
  ko(a, b); ko(b, a);
}
function end() { const left = new Set(people().filter(j => have[j] > 0).map(side)); if (left.size === 1) over = age; }
function percent(i) {
  const m = part("num"), d = dmg[i], t = age - out[i], im = {}, hide = new Set(), jt = {};
  [d / 100 % 10 | 0, d / 10 % 10 | 0, d % 10].forEach((v, k) => { im[k + 1] = m[k + 1].d[0].tex[0].tb[v + ",0"] ?? m[k + 1].d[0].tex[0].im; });
  im[4] = m[4].d[0].tex[0].tb["0,0"]; if (d < 100) hide.add(1); if (d < 10) hide.add(2);
  const h = Math.min(1, d / 300), tint = [1 - .69 * h, 1 - h, 1 - h, 1];
  if (t >= BACK) { if (have[i] > 0) HSD.draw(m, {f: Math.min(30, t - BACK), t: [AT[i], Y, 0], im, hide, tint}); return; }
  const rest = HSD.pose(m, {f: 30}).X;                      // the figures as they stood, then each flies off
  bits[i].forEach((q, k) => { jt[k + 1] = [rest[k + 1][12] + q.x, rest[k + 1][13] + q.y, 0]; });
  HSD.draw(m.map(j => Object.assign({}, j, {an: null})), {f: 0, t: [AT[i], Y, 0], im, hide, jt, tint});
}
const only = n => new Set(part("stc").map((_, j) => j).filter(j => j && !n.includes(j)));
const icon = (who, x, y, z = 1, al = 1) => HSD.draw(part("stc"), {f: 0, t: [x - z * JOINT(1)[0], y - z * JOINT(1)[1], 0], s: [z, z, 1], tint: [1, 1, 1, al], im: {1: KIT.character("s", ...WHO[who])}, hide: only([1])});
function row(i) {
  const n = have[i], still = vanilla && n < 5 ? age - out[i] : 99;
  const t = age - lastAt[i], back = 1 - (age - wasLast[i]) / FLIGHT;
  if (n === 1 && !vanilla && (lastAt[i] !== null || back > 0)) {   // fn_801985D4: from three times its size down to its place in 10 frames
    const u = lastAt[i] !== null ? Math.min(1, t / 10) : 1, [x, y] = spot(i, 1);
    icon(i, x, y, 3 - 2 * u, u);
  } else if (n <= 5) for (let k = 1; k <= n; k++) icon(i, ...spot(i, k)); else {
    icon(i, ...spot(i, 1)); const m = part("stc"), tb = m[15].d[0].tex[0].tb, two = n > 9, hide = only(two ? [14, 15, 16] : [14, 16]);
    HSD.draw(m, {f: 0, t: [AT[i], Y, 0], hide, im: {15: tb[n % 10 + ",0"], 16: tb[(two ? n / 10 | 0 : n) + ",0"]}});
  }
  if (still < 10) HSD.draw(part("stc"), {f: still, t: [AT[i], Y, 0], im: {[n + 1]: KIT.character("s", ...WHO[i])}, hide: only([n + 1])});   // vanilla's lost stock: its own keyframes
}
const GOLD = [1, .8, 0];   // the gold of Tournament's selection box (GmTou2p 6), steady
function last(i) {
  if (vanilla) return; const on = lastAt[i] !== null, t = on ? age - lastAt[i] - 10 : 0, a = on ? 1 : 1 - (age - wasLast[i]) / 6; if (a <= 0 || t < 0) return;
  const [x, y] = spot(i, 1); KIT.sharp("LAST", px(x + 5.2) - 7.5, py(y), 14, {w: 62, plain: 1, col: GOLD, alpha: a, enter: on ? t : 99});   // letter by letter, as Tournament's "Round One"
}
const SIGN = (() => { let v; return {valueOf() { if (v === undefined) { const x = part("sg2")[1].d[0].mesh.flatMap(g => Array.from(g.pos).filter((_, q) => q % 3 === 0)); v = (Math.min(...x) + Math.max(...x)) / 2; } return v; }}; })();   // the "+1" drawing's own middle
let bg = -1;
function draw() {
  HSD.setFog(false);
  if (bg < 0 && window.BGPIX) bg = HSD.addTex(640, 480, window.BGPIX);
  if (bg >= 0) KIT.picture(bg, 0, -9, 640, 489);
  HSD.scene(KIT.scenes.hud); HSD.setFog(false);
  const s = clock / 60, c = [s / 60 | 0, s % 60 | 0, s % 1 * 100 | 0].flatMap(v => [v / 10 | 0, v % 10]), tm = part("tim"), im = {};
  [5, 6, 9, 10, 7, 8].forEach((j, k) => { im[j] = tm[j].d[0].tex[0].tb[c[k] + ",0"] ?? tm[j].d[0].tex[0].im; });
  HSD.draw(tm, {f: 0, t: [0, 17.65, 0], im, hide: new Set([1, 3, 4])});
  for (const i of people()) {
    if (have[i] <= 0 && age - out[i] > 200) continue;       // a player who is out keeps the emblem for 200 frames (ifStatus_802F5B48)
    const lit = !vanilla && lastAt[i] !== null ? Math.min(1, Math.max(0, (age - lastAt[i]) / 10)) : 0, col = SETS[set][0] === "Teams" ? PORT[side(i)] : PORT[i];
    HSD.draw(part("mrk"), {f: WHO[i][0] + .5, t: [AT[i], Y, 0], tint: [...col, .55 + .45 * lit]});
    percent(i); row(i); last(i);
  }
  for (const q of plus) if (age - q.at < 40) HSD.draw(part("sg2"), {f: age - q.at, t: [AT[q.to] - SIGN, Y, 0], hd: new Set(["1,1"])});   // its word SCORE left out
  for (const q of fly) {                                    // lbVector_8000DE38: through the start, a point 10 up half way, and the end
    const t = age - q.at + 1; if (t > FLIGHT) continue; const u = t / FLIGHT, mid = [(q.a[0] + q.b[0]) / 2, q.a[1] + 10], at = [0, 1].map(k => q.a[k] + (2 * q.a[k] - 4 * mid[k] + 2 * q.b[k]) * u * u + (4 * mid[k] - 3 * q.a[k] - q.b[k]) * u);
    icon(q.i, at[0], at[1]);
  }
  KIT.stage(() => { for (const [name, x, y, at] of burst) if (age >= at) KIT.effect(name, px(x), py(y), 1 / KIT.unit, age - at, {}); });
  HSD.scene(KIT.scenes.hud); HSD.setFog(false);
  if (over && age - over > 40) HSD.draw(part("cnt", 5), {f: Math.min(45, age - over - 40)});
  HSD.scene(KIT.camera); HSD.setFog(false);
}
return {
  ready() {
    const p = new Image(); p.onload = () => { const c = document.createElement("canvas"); c.width = 640; c.height = 480; const x = c.getContext("2d"); x.drawImage(p, 0, 0); window.BGPIX = new Uint8Array(x.getImageData(0, 0, 640, 480).data.buffer); KIT.redraw(); };
    p.src = BG; begin(); say();
  },
  tick() {
    if (++step % slow) return;
    age++; if (!over && clock > 0) clock--;
    for (const i of people()) { if (bits[i] && age - out[i] < BACK) bits[i].forEach(q => { if (Math.abs(q.x) < 100) q.x += q.vx; if (q.y > -100) q.y += q.vy; q.vy -= .2028; }); if (age - out[i] === BACK) dmg[i] = 0; }
    for (const q of fly) if (age - q.at === FLIGHT) { if (have[q.to] === 0) lastAt[q.to] = null; have[q.to]++; mark(q.to); plus.push({to: q.to, at: age}); burst.push(["lands", q.b[0], q.b[1], age]); }
    fly = fly.filter(q => age - q.at <= FLIGHT); plus = plus.filter(q => age - q.at < 40); burst = burst.filter(q => age - q[3] < 30);
    say();
  },
  press(b) {
    const who = "abxy".indexOf(b);
    if (who >= 0) { if (people().includes(who)) hit(who); }
    else if (b === "left" || b === "right") { set = (set + (b === "right" ? 1 : 3)) % 4; begin(); }
    else if (b === "down") { start = (start + 1) % 4; begin(); }
    else if (b === "up") trade();
    else if (b === "z") { slow = slow === 1 ? 6 : 1; says = slow === 1 ? "Full speed." : "Slow motion."; }
    else if (b === "r") { vanilla = 1 - vanilla; begin(); says = vanilla ? "As War Mode is now: the lost stock drops, and the taker's is suddenly there." : "The new look."; }
    else if (b === "start") begin();
    say();
  },
  draw,
};
function say() { const e = document.getElementById("says"); if (e && e.textContent !== says) e.textContent = says; }
})();
