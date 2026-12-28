// Tennis Mode at game point: the agreed score board (examples/tennis-score) with the challenger screen's warning (NtAppro).
// Tennis Mode's score board: the match display is vanilla's and untouched. When a stock is taken the game freezes, and the
// results screen's own player cards (GmRst.usd) rise over it; the number where "1st" stands is the points, and it changes there.
"use strict";
const MOCKUP = (() => {
const S = KIT.scenes, part = (s, i) => { const m = KIT.scenes[s].models; return Array.isArray(m) ? m[i] : Object.values(m)[i]; };
const AT = [-21, -7, 7, 21], Y = -21;                       // ifAll_GetPlayerHUDPosition: four places
const WHO = [[2, 0], [9, 0], [11, 0], [6, 0]];              // portraits' order: character, costume
const SETS = [["Singles", [0, 1], [0, 1]], ["Three players", [0, 1, 2], [0, 1, 2]], ["Four players", [0, 1, 2, 3], [0, 1, 2, 3]], ["Teams", [0, 1, 2, 3], [0, 1, 0, 1]], ["Three teams", [0, 1, 2, 3], [0, 1, 2, 0]]];   // name, ports, each port's side (a team's number in teams)
const CUSTOM = [[255, 96, 176], [0, 208, 208], [150, 90, 255], [255, 128, 0]];   // example profile colours
const inTeams = () => nSides() < people().length;
const teamColor = s => [0, 1, 3][s];                       // red, blue, green: the results screen's own (gm_80160854)
let custom = 0, winner = -1;
const SIDE = [[.93, .24, .24], [.30, .35, 1], [1, .72, .1], [.1, .62, .25]];   // the emblems' port colours
let set = 0, pts = [0, 0, 0, 0], ad = [0, 0, 0, 0], dmg = [0, 0, 0, 0], dead = [0, 0, 0, 0], from = null;   // from: the board as it stood before this point
let phase = "ready", age = 0, clock = 120 * 60, says = "", bg = -1, dropped = 0;
const sides = () => SETS[set][2], people = () => SETS[set][1], nSides = () => new Set(sides()).size;
// The last side standing takes the point. 0-3 read 0 15 30 40. At 40 the next point wins the match, unless another side is
// at 40 too: then it gives Ad, and the point after that wins. Someone else's point takes Ad away. With Ad the Break the Targets
// song plays; when it is lost, the stage's
const others = s => [0, 1, 2, 3].filter(q => q < nSides() && q !== s);
const reads = s => ad[s] ? "Ad" : ["0", "15", "30", "40"][pts[s]];
const gamePoint = s => !!ad[s] || (pts[s] === 3 && !others(s).some(q => pts[q] === 3));
const called = s => nSides() === people().length ? "Player " + (s + 1) : TEAM[s];
const TEAM = ["Red team", "Blue team", "Green team"];
function begin() { pts.fill(0); ad.fill(0); clock = 120 * 60; winner = -1; says = "First point."; fresh("ready"); }
function fresh(p) { dmg.fill(0); dead.fill(0); phase = p; age = 0; }
function point(s) {   // side s is the last one standing
  if (phase !== "play") return;
  people().forEach(i => { dead[i] = sides()[i] === s ? 0 : 1; });
  const every = [0, 1, 2, 3].filter(q => q < nSides()), had = ad.some(q => q), lost = others(s).find(q => ad[q]);
  from = {read: every.map(reads), gp: every.map(gamePoint), s, game: 0};
  says = called(s) + " is the last one standing. ";
  if (gamePoint(s)) { winner = s; from.game = 1; says += "Game, and the match, to " + called(s) + "."; }
  else {
    if (lost !== undefined) { ad[lost] = 0; says += called(lost) + " loses the advantage. "; }
    if (pts[s] < 3) pts[s]++; else if (lost === undefined) { ad[s] = 1; says += "Advantage " + called(s) + "."; }
    if (!ad[s] && gamePoint(s)) says += "Game point " + called(s) + ".";
    else if (nSides() === 2 && pts[0] === 3 && pts[1] === 3 && !ad[0] && !ad[1]) says += "Deuce.";
    const has = ad.some(q => q); if (has !== had) says += has ? " Music: Break the Targets." : " Music: the stage's own again.";
  }
  from.warn = !from.game && every.some(q => gamePoint(q) && !from.gp[q]) ? 1 : 0;
  says += ad[s] && from.read[s] !== "Ad" && !from.game ? " Sound: the warning siren." : " Sound: a trophy picked up.";
  phase = "freeze"; age = 0; people().forEach(i => { if (sides()[i] === s) poses[i]++; }); waitForPose();
}
function timeUp() {
  if (phase !== "play") return;
  phase = "time"; age = 0;
  if (!dmg.some(q => q)) people().forEach(i => dmg[i] = [84, 37, 61, 112][i]);   // sample percents: nobody fights here
  // the most players left, then the lowest percent (a team's added up), then the points
  const n = nSides(), here = q => people().filter(i => sides()[i] === q && !dead[i]), sum = q => here(q).reduce((t, i) => t + dmg[i], 0), worth = q => pts[q] + ad[q];
  const cmp = (a, b) => here(b).length - here(a).length || sum(a) - sum(b) || worth(b) - worth(a), rank = [...Array(n).keys()].sort(cmp), a = rank[0], b = rank[1];
  says = "Time up. " + (!cmp(a, b) ? "Level: Sudden Death follows." : called(a) + (here(a).length > here(b).length ? " wins with more players left." : sum(a) < sum(b) ? " wins with the lowest percent." : " wins on points, level on percent."));
}
const digits = v => [v % 10, (v / 10 | 0) % 10, (v / 100 | 0) % 10];
function percent(i, seen) {
  const m = part("num", 0), d = digits(dmg[i]), im = {}, hide = new Set();
  // joints 1-4: hundreds, tens, ones, sign
  [2, 1, 0].forEach((q, k) => { im[k + 1] = m[k + 1].d[0].tex[0].tb[d[q] + ",0"] ?? m[k + 1].d[0].tex[0].im; });
  if (dmg[i] < 100) hide.add(1); if (dmg[i] < 10) hide.add(2);
  const h = Math.min(1, dmg[i] / 150);   // white to red with the damage
  HSD.draw(m, {f: 30, t: [AT[i], Y, 0], im: Object.assign(im, {4: m[4].d[0].tex[0].tb["0,0"]}), hide, tint: [1, 1 - .85 * h, 1 - .9 * h, seen]});
}
function draw() {
  HSD.setFog(false);
  if (bg < 0 && window.BGPIX) bg = HSD.addTex(640, 480, window.BGPIX);
  if (bg >= 0) KIT.picture(bg, 0, -9, 640, 489);
  HSD.scene(KIT.scenes.hud); HSD.setFog(false);
  const seen = phase === "freeze" && from ? 1 - soft((age - IN) / 8) * (1 - soft((age - OUT - 4) / 10)) : 1;
  const sec = Math.max(0, clock / 60), c = [sec / 60 | 0, sec % 60 | 0, (sec % 1) * 100 | 0].flatMap(v => [v / 10 | 0, v % 10]), tm = part("tim", 0), im = {};
  // 3-6: minutes, seconds; 7, 8: hundredths, as vanilla places them (hours hidden)
  [9, 10].forEach(j => 0);
  const use = {3: null, 4: null, 5: c[0], 6: c[1], 9: c[2], 10: c[3], 7: c[4], 8: c[5]};
  for (const j in use) if (use[j] !== null) im[j] = tm[j].d[0].tex[0].tb[use[j] + ",0"] ?? tm[j].d[0].tex[0].im;
  HSD.draw(tm, {f: 0, t: [0, 17.65, 0], im, hide: new Set([1, 3, 4]), tint: [1, 1, 1, seen]});
  for (const i of people()) {
    const s = sides()[i], col = inTeams() ? SIDE[teamColor(s)] : custom ? CUSTOM[i].map(v => v / 255) : SIDE[i], head = part("stc", 0);
    HSD.draw(part("mrk", 0), {f: WHO[i][0] + .5, t: [AT[i], Y, 0], tint: [...col, .55 * seen]});
    if (!dead[i]) percent(i, seen);
    HSD.draw(head, {f: 0, t: [AT[i], Y, 0], im: {1: KIT.character("s", ...WHO[i])}, hide: new Set(head.map((_, j) => j).filter(j => j > 1)), tint: [1, 1, 1, seen]});
  }
  if (phase === "ready") HSD.draw(part("cnt", 3), {f: Math.min(age, 84)});
  if (phase === "go") HSD.draw(part("cnt", 4), {f: Math.min(age, 40)});
  if (phase === "time") HSD.draw(part("cnt", 0), {f: Math.min(age, 45)});
  if (phase === "game") HSD.draw(part("cnt", 5), {f: Math.min(age, 60)});
  if (phase === "freeze" && from) board();
  HSD.scene(KIT.camera); HSD.setFog(false);
}
// ---- the board. Times in frames from the KO
const IN = 8, CHANGE = 40, STAGGER = 2, LEAVE = 22;   // each card follows the one before it by STAGGER
let OUT = 92, END = OUT + LEAVE;   // the cards leave when the scorer's victory pose has ended (the longest one's, in teams), never before 92
function waitForPose() { const w = people().filter(i => sides()[i] === from.s); OUT = Math.max(92, IN + (people().length - 1) * STAGGER + Math.max(...w.map(i => KIT.fighters[WHO[i][0]].anims[pose(i)].end)) + 6); if (from.warn) OUT = Math.max(OUT, WARN + LONG); END = OUT + LEAVE; }
const soft = u => { u = Math.max(0, Math.min(1, u)); return u * u * (3 - 2 * u); };
// ---- game point's warning, on the card of whoever is there: the challenger screen's own "!" (joint 10) rolls in and
// its words (joint 11) slide in after it, with its own frames, on a strip in its plates' colours. It takes the place of the small "Game point" and stays with the card
const WARN = 62, LONG = 80;   // after the number has come in; the board waits for it to have come in (50) and be read
const STRIP = {2: [.75, .64], 3: [7.5, .56], 4: [10, .42]};   // by the number of cards: its lower edge on the card (in S), its size
const CARDS_UNIT = () => KIT.scenes.pnl.cam.eye[2] * Math.tan(12.5 * Math.PI / 180) / 240;   // a pixel at the cards' depth
function clip([x0, y0, x1, y1], draw) {   // units
  const U = CARDS_UNIT();
  const cv = document.getElementById("c"), sx = cv.width / 640 / U, sy = cv.height / 480 / U;
  gl.enable(gl.SCISSOR_TEST); gl.scissor((320 * U + x0) * sx, (240 * U + y0) * sy, (x1 - x0) * sx, (y1 - y0) * sy); draw(); gl.disable(gl.SCISSOR_TEST);
}
// inside the card's frame, in S: its sides; under two players' the frame's own bottom, whose two feet reach lower and slope up between them
const INSIDE = 6.38, FOOT = .5, FLOOR = .98, ROW = .05, LEFT = .18;   // LEFT: the frame is that much further out on its left
function feet(y) {   // the blue on one of its rows below FLOOR: [from, to] of the right foot
  const u = (y - FOOT) / (FLOOR - FOOT); return [4.5 - .6 * u, INSIDE - .5 * Math.max(0, 1 - 1.4 * u)];
}
function strip(f, x, base, n, S, on) {   // f: frames since it came; x: the card's middle
  const m = part("app", 0), [low, z] = STRIP[n], U = KIT.unit, half = INSIDE * S, h1 = 6.6, y = base + low * S + h1 * z, al = on * soft(f / 8), from = -half - 10 * z;
  const mark = Math.min(1, f / 10), text = Math.max(0, Math.min(1, (f - 20) / 20));
  clip([x - half - LEFT * S, n === 2 ? base : y - h1 * z, x + half, y + h1 * z], () => {
    const top = y + h1 * z, under = n === 2 ? base + FLOOR * S : y - h1 * z, fill = (x0, y0, x1, y1, c) => KIT.rect(320 + x0 / U, 240 - y1 / U, 320 + x1 / U, 240 - y0 / U, [...c.map(v => v / 255), al]), blue = [16, 16, 89];
    const line = n === 2 ? 0 : .55;   // two players': the card's frame is its lower edge
    fill(x - half - LEFT * S, under + line, x + half, top - .55, blue);
    fill(x - half - LEFT * S, top - .25, x + half, top, [183, 85, 0]); fill(x - half - LEFT * S, top - .55, x + half, top - .25, [89, 89, 89]);
    if (line) { fill(x - half - LEFT * S, under, x + half, under + .25, [183, 85, 0]); fill(x - half - LEFT * S, under + .25, x + half, under + .55, [89, 89, 89]); }
    else for (let q = FOOT; q < FLOOR - .001; q += ROW) { const [a, b] = feet(q + ROW / 2); for (const k of [-1, 1]) fill(x + (Math.min(k * a, k * b) - (k < 0 ? LEFT : 0)) * S, base + q * S, x + Math.max(k * a, k * b) * S, base + (q + ROW) * S, blue); }
    HSD.scene(CAM()); HSD.setFog(false);
    const put = (j, dx, dy, g) => HSD.draw(m, {f: g, hd: new Set(m.flatMap((q, i) => i === j ? [] : q.d.map((_, k) => i + "," + k))), jt: {[j]: [x + dx, y + dy, 0]}, js: {[j]: [z, z, 1]}, im: {11: KIT.pictures.gamepoint}, tint: [1, 1, 1, al]});
    put(11, from + (-5.3 * z - from) * text, 0, f); put(10, from + (8.2 * z - from) * mark, 0, f);
  });
}
let CARD = [], poses = [0, 0, 0, 0];
// player i's card out of the results panel: its four joints' parts for column 0, its own pictures and colour
function card(i) {
  const p = part("pnl", 0), keep = {30: [0], 33: [0], 66: [2], 70: [1, 2], 71: [0], 72: [0, 1], 25: [0, 1, 2]};
  const pic = {"33,0": p[33].d[0].tex[0].tb[WHO[i][0] + ",0"], "25,1": KIT.character("s", ...WHO[i]), "25,2": p[25 + i].d[2].tex[0].im};
  return p.map((j, n) => Object.assign({}, j, {d: (keep[n] || []).map(k => { const d = j.d[k], im = pic[n + "," + k]; if (n === 30 && custom && !inTeams()) return Object.assign({}, d, {dif: [...CUSTOM[i], 255], an: null}); return im === undefined ? d : Object.assign({}, d, {tex: [Object.assign({}, d.tex[0], {im, tb: null})]}); })}));
}
// how the cards fill the screen: S their size, H a card's height in the game's units (its own is 12.8), and where on a card
// its parts stand: [x from its middle, y up from its bottom edge, size]. Two players: the game's card, larger. Three and
// four: a taller card, the portrait over the number. num: the digits' height and the widest they may be, in units; word: "Game" inside the wreath, and the widest it may be
const LAY = {
  2: {S: 2.1, H: 12.8, face: [-3.3, 6.7, 1.22], num: [3.05, 6.5, 3.3, 5.3], ring: [3.05, 6.5, 1.02], em: [5.8, 9], word: [3.05, 6.5, 4.7], wreath: [3.05, 4.4, .95], crown: [-3.12, 12.9, 1], gp: [3.05, 2.75, 1, 6], tag: 2},
  3: {S: 1.41, H: 21.8, face: [0, 14.4, 1.75], num: [0, 5, 3.8, 8], ring: [0, 5, 1.1], em: [11, 8], word: [0, 6.1, 5.7], wreath: [0, 4.4, 1.15], crown: [0, 21.6, 1.1], gp: [0, 1.35, .95, 9], tag: 2.7},
  4: {S: 1.06, H: 31, face: [0, 20.4, 2.6], num: [0, 6.9, 5, 10.2], ring: [0, 6.9, 1.36], em: [11.6, 10.5], word: [0, 7.2, 7.2], wreath: [0, 5.9, 1.4], crown: [0, 30.8, 1.25], gp: [0, 1.9, 1.25, 11], tag: 2.8},
};
const ANCHOR = {30: [-20.1, -19.5], 33: [-20.1, -20.1], 66: [-23.1, -11.7], 70: [-17.1, -10.8], 71: [-22.92, -6.78], 72: [-16.65, -12.8], 25: [-20.1, -5.35]};
const BACK = [[84, 1, 11], [1, 60, 89], [6, 78, 1], [64, 128, 128]];
// where the camera stands for each fighter, in its own units: [seen height, x, y] for each animation. It never moves
const FRAME = {
  2: {Lose: [12.07, 0.2, 9.8], Win1: [12.07, 1.2, 9.8], Win2: [12.07, -0.5, 9.5], Win3: [12.07, 1.9, 9.8]}, 9: {Lose: [9.77, -1.7, 12], Win1: [9.77, -2, 11.6], Win2: [9.77, -1.9, 12.4], Win3: [9.77, 1, 12.2]},
  11: {Lose: [10.35, 0, 7.4], Win1: [10.35, 0, 7.2], Win2: [10.35, -0.1, 7.4], Win3: [10.35, 0.2, 6.5]}, 6: {Lose: [9.77, 0.6, 10.6], Win1: [9.77, -0.1, 10.5], Win2: [9.77, -1.3, 11.2], Win3: [9.77, 0.2, 10.4]},
};
const WINS = {2: ["Win3", "Win1", "Win2"], 9: ["Win3", "Win1", "Win2"], 11: ["Win1", "Win2", "Win3"], 6: ["Win3", "Win2", "Win1"]};
const pose = i => WINS[WHO[i][0]][poses[i] % 3];
function face(i, k, won, a, X, Y, z, alpha, port) {   // the fighter in its box: the point's scorer in a victory pose, the others clapping
  const who = WHO[i][0], w = 4.14 * z, h = 6.56 * z, px = v => Math.round(v / KIT.unit * 3), F = KIT.fighters[who]; if (!F) return;
  const anim = won ? pose(i) : "Lose", A = F.anims[anim], [height, x, y] = FRAME[who][anim], c = custom && !inTeams() ? CUSTOM[i].map(v => v * .4) : BACK[[0, 1, 3, 2][port]];
  const t = KIT.fighter("face" + k, who, anim, won ? Math.min(a, A.end) : (a + i * 13) % A.end, px(w), px(h), {back: c.map(v => v / 255), height, x, y});
  HSD.scene(CAM()); HSD.setFog(false);
  const X0 = 320 + (X - w / 2) / KIT.unit, Y0 = 240 - (Y + h / 2) / KIT.unit; KIT.picture(t, X0, Y0, X0 + w / KIT.unit, Y0 + h / KIT.unit, {flip: 1, col: [1, 1, 1, alpha]});
}
const CAM = () => ({cam: Object.assign({}, KIT.scenes.pnl.cam, {p: [25, 1.333333, 0, 0]}), lights: KIT.scenes.pnl.lights, fog: null});
function board() {
  const a0 = age - IN; if (a0 < 0) return;
  const dim = soft(a0 / 10) * (1 - soft((age - OUT) / (END - OUT))), who = people().slice().sort((p, q) => sides()[p] - sides()[q] || p - q), n = who.length, L = LAY[n], S = L.S;   // teammates stand together, whatever their ports
  const GAP = 1.6, breaks = k => who.slice(1, k + 1).filter((p, q) => sides()[p] !== sides()[who[q]]).length, gaps = inTeams() ? k => (breaks(k) - (nSides() - 1) / 2) * GAP : () => 0;   // a little space between teams
  KIT.rect(-10, -10, 650, 490, [0, 0, 0, .55 * dim]);
  HSD.scene(CAM()); HSD.setFog(false);
  const c = age - CHANGE;
  who.forEach((i, k) => {
    CARD[i] = CARD[i] || card(i);
    const a = a0 - k * STAGGER; if (a < 0) return;
    const out = Math.max(0, Math.min(1, (age - OUT - k * STAGGER) / (LEAVE - (n - 1) * STAGGER))), f = Math.min(a, 24) * (1 - out);   // a card closes as it opened, its own frames backwards
    const s = sides()[i], x = (k - (n - 1) / 2) * 13.4 * S + gaps(k), port = inTeams() ? teamColor(s) : i, mine = s === from.s, alpha = 1 - soft(out * 2.5), won = mine && from.game;
    const base = -(L.H + 2) / 2 * S + (from.game ? 18 * KIT.unit : 0);                              // a card's bottom edge; its tag above and name below it
    const at = p => [x + p[0] * S, base + p[1] * S];
    const only = l => new Set([30, 33, 66, 70, 71, 72, 25].filter(j => l !== j).flatMap(j => [0, 1, 2].map(q => j + "," + q)));
    const put = (j, p, al, o) => { if (al <= .002) return; o = o || {}; const z = S * (p[2] || 1), [X, Y] = at(p), A = ANCHOR[j]; HSD.draw(CARD[i], {f: o.f === undefined ? 24 : o.f, t: [X - z * A[0], Y - z * A[1], 0], s: [z, z, 1], df: {"30,0": 1 + port, "71,0": o.own}, jf: {72: o.own}, jr: o.jr, jt: {25: [-20.1, -5.2, 0], 32: [0, -16 + (L.H - 3.8) * (f < 8 ? f / 10 : Math.min(1, .8 + (f - 8) / 20)), 0]}, hd: only(j), tint: [1, 1, 1, al]}); };
    const up = alpha * soft((a - 8) / 8), now = reads(s), gp = gamePoint(s) && !from.game ? c >= 20 || from.gp[s] : from.gp[s] && c < 0;   // game point is called when its number has come in
    put(30, [0, 0], soft(f / 4), {f}); put(33, [0, -.6], alpha * soft(f / 4), {f});      // the card rises and opens
    if (mine && c >= 0) { const [ex, ey] = at(L.num); emblem(i, c, ex, ey, L.em.map(v => v * S), [x - 6.2 * S, base + .6 * S, x + 6.2 * S, base + (L.H - .6) * S], alpha); }   // behind everything on the card
    put(70, L.ring, up);
    const open = soft((a - 6) / 8), z = S * L.face[2], [fx, fy] = at(L.face);
    put(66, L.face, up); face(i, k, mine, a, fx, fy, z, alpha * open, port); put(25, [0, L.H + L.tag], up);                  // then what is on it
    const on = soft((a - 12) / 8) * alpha; if (on <= 0) return;
    // the match's winner: the results screen's crown and wreath, with their own frames there (GmRst pnlsce 71, 72): the wreath
    // comes up from below in 5 frames, the crown is there from the 5th; then both stay as they are
    const word = won && c >= 0; if (word) { put(72, L.wreath, alpha, {own: c}); if (c >= 5) put(71, L.crown, alpha, {own: c}); }
    const [nx, ny] = at(word ? L.word : L.num), size = L.num[2] * S / KIT.unit, w = (word ? L.word[2] : L.num[3]) * S / KIT.unit, X = 320 + nx / KIT.unit, Y = 240 - ny / KIT.unit;
    roll(from.read[s], won ? "Game" : now, c, X, Y, on, size, w);
    if (gp && from.gp[s]) strip(99, x, base, n, S, on); else if (gp && age >= WARN) strip(age - WARN, x, base, n, S, on);   // there already from an earlier point: it stands
  });
  if (from.game && c >= 10) {   // the match: Tournament's own "Victory", white on the 10th frame, then its outline, under the winner or the winning team
    const w = who.map((i, k) => [i, (k - (n - 1) / 2) * 13.4 * S + gaps(k)]).filter(q => sides()[q[0]] === from.s).map(q => q[1]), z = n > 2 ? .56 : .68, half = 14.1 * z, edge = 300 * KIT.unit - half;
    const X = Math.max(-edge, Math.min(edge, w.reduce((p, q) => p + q, 0) / w.length)), Y = -(n > 2 ? 197 : 186) * KIT.unit;
    HSD.draw(part("tou", 0), {f: Math.min(c, 19), t: [X, Y - 2.5 * z, 0], s: [z, z, 1], hide: new Set([1, 2, 3, 5]), tint: [1, 1, 1, dim]});
  }
}
// a number that changes: the old one goes as the first letter of the new one comes in, as the round's number does in Tournament mode
function roll(old, now, c, x, y, on, size, w) {
  if (old === now || c < 0) KIT.sharp(old, x, y, size, {w, alpha: on, plain: 1}); else KIT.sharp(now, x, y, size, {w, alpha: on, plain: 1, enter: c});
}
// Tournament's own mark of a win (fn_801985D4, fn_80198824): the winner's series emblem from three times its size down to its
// place in 10 frames, gold, white on the 10th, gold again. It stays inside its card, and is twice as strong as Tournament's (0.4, not 0.2): there it lies on black
const EMBLEM = {2: 3, 9: 8, 11: 9, 6: 13};   // lbl_803DA0D0.icon_model_map + 1: the emblem's joint
function emblem(i, c, x, y, room, box, al) {
  const p = part("tou", 2)[EMBLEM[WHO[i][0]]].d.flatMap(d => d.mesh.flatMap(g => Array.from(g.pos))), X = p.filter((_, q) => q % 3 === 0), Y = p.filter((_, q) => q % 3 === 1), lo = [Math.min(...X), Math.min(...Y)], hi = [Math.max(...X), Math.max(...Y)];   // by its outline: some stand off their own middle
  const z = Math.min(room[0] / (hi[0] - lo[0]), room[1] / (hi[1] - lo[1]));
  const f = Math.min(c, 19), k = c < 10 ? 3 - .2 * c : 1, cv = document.getElementById("c"), px = v => 320 + v / KIT.unit, py = v => 240 - v / KIT.unit, sx = cv.width / 640, sy = cv.height / 480;
  const [x0, y0, x1, y1] = box; gl.enable(gl.SCISSOR_TEST); gl.scissor(px(x0) * sx, cv.height - py(y0) * sy, (x1 - x0) / KIT.unit * sx, (y1 - y0) / KIT.unit * sy);
  const m = part("tou", 2); HSD.draw(m, {f, t: [x - (lo[0] + hi[0]) / 2 * z * k, y - (lo[1] + hi[1]) / 2 * z * k, 0], s: [z * k, z * k, 1], hide: new Set(m.map((_, j) => j).filter(j => j && j !== EMBLEM[WHO[i][0]])), tint: [1, 1, 1, 2 * al]}); gl.disable(gl.SCISSOR_TEST);
}
// "STAND BY"'s two colours on Tournament's doors (GmTou4p 12, joint 16, frames 60-70, looped)
const CALL = () => { const f = KIT.t % 10, u = f < 5 ? f / 5 : 2 - f / 5; return [.711 + .187 * u, .784 + .166 * u, 1]; };
return {
  ready() {
    const p = new Image(); p.onload = () => { const c = document.createElement("canvas"); c.width = 640; c.height = 480; const x = c.getContext("2d"); x.drawImage(p, 0, 0); window.BGPIX = new Uint8Array(x.getImageData(0, 0, 640, 480).data.buffer); KIT.redraw(); };
    p.src = BG; begin(); say();
  },
  tick() {
    age++;
    if (phase === "ready" && age >= 85) { phase = "go"; age = 0; }
    else if (phase === "go" && age >= 40) { phase = "play"; age = 0; }
    else if (phase === "freeze" && age >= (from ? END : 60)) { if (winner >= 0) { phase = "game"; age = 0; } else fresh("ready"); }
    if (phase === "play" || phase === "go") {
      if (phase === "play" || age > 5) clock--;
      if (clock <= 0) { clock = 0; phase === "play" && timeUp(); }
    }
    say();
  },
  press(b) {
    if (b === "gp") again();
    else if (b === "a") point(0); else if (b === "b") point(1);
    else if (b === "x" && nSides() > 2) point(2); else if (b === "y" && nSides() > 3) point(3);
    else if (b === "right" || b === "left") { set = (set + (b === "right" ? 1 : SETS.length - 1)) % SETS.length; CARD = []; begin(); }
    else if (b === "up") { if (phase === "play") { people().forEach(i => dead[i] = 1); from = null; says = "The last ones out went on the same frame: a let, the point is played again."; phase = "freeze"; age = 0; } }
    else if (b === "down") { if (phase === "play") { ad.fill(0); pts = nSides() === 2 ? [3, 3, 0, 0] : [3, 3, 2, 1]; says = nSides() === 2 ? "Deuce." : "Players 1 and 2 both at 40."; } }
    else if (b === "r") { const h = ad.findIndex(q => q); if (h >= 0) point(others(h)[others(h).length - 1]); else if (phase === "play") says = "No one has the advantage now."; }
    else if (b === "z") { custom = 1 - custom; CARD = []; says = !custom ? "The ports' own colors." : inTeams() ? "Custom colors are on, but teams keep the team colors." : "Custom colors: each player's own."; }
    else if (b === "start") phase === "time" || phase === "game" ? begin() : timeUp();
  },
  draw,
};
// straight to game point: player 1 (or team 1) takes the point that makes it 40
function again() { begin(); pts = nSides() === 2 ? [2, 1, 0, 0] : [2, 1, 0, 2]; phase = "play"; point(0); age = 24; }
function say() { const e = document.getElementById("says"); if (e) { const t = SETS[set][0] + ". " + says; if (e.textContent !== t) e.textContent = t; } }
})();
