// The room's Game Mode window as built (examples/game-mode, docs/game-mode-window-2026-12-21.md) with Ironman as its 17th mode
// and the mode's six settings under Free for all / Teams. Only Ironman can be set here: the others are the game's own.
"use strict";
const MODES = (() => {
const C = KIT.colour, SOFT = [.78, .78, .82, 1], clamp = v => Math.max(0, Math.min(1, v)), ease = u => 1 - (1 - clamp(u)) ** 2, fade = (c, a) => [c[0], c[1], c[2], c[3] * a];
const M = [["Melee", 0, 1, ["A standard Smash battle", "for 1 to 4 players."]], ["Stamina", 3, 14, ["Players fight until", "HPs reach zero."]], ["Super Sudden Death", 4, 15, ["All players start", "with 300% damage."]],
  ["Giant", 7, 17, ["All players are", "giant-sized."]], ["Tiny", 8, 18, ["All players are tiny."]], ["Invisible", 9, 19, ["All players are invisible."]], ["Single-Button", 10, 20, ["The player uses only the", "A Button and the Control", "Stick. Great for beginners."]],
  ["Lightning", 11, 21, ["All players move", "at high speeds."]], ["Slo-Mo", 12, 22, ["All players move", "in slow motion."]], ["Fixed-Camera", 6, 16, ["The camera does not", "zoom or scroll."]],
  ["War", "war", 0, ["Every stock you take", "is added to yours."]], ["Tennis", "tennis", 0, ["The last one standing", "scores a point, as in", "tennis. One game wins."]], ["Tag", "tag", 0, ["Hit someone to tag them."]], ["Turbo", "turbo", 0, ["Every hit can be", "cancelled into a move."]],
  ["Volleyball", "volleyball", 0, ["Hit the ball onto the", "other side. First to 11."]], ["Stadium", "stadium", 0, ["Melee's single-player", "modes as a contest."]], ["Ironman", "ironman", 0, []]];
const SAYS = [["Everyone has a random line", "of fighters. Win, and you go", "on to the next. First through", "their line wins."], ["Everyone has a random line", "of fighters. Lose, and you go", "on to the next. Out of", "fighters, out of the game."]];
const ROWS = 15, IRON = M.length - 1, cfg = LINEUP.cfg;
let on = false, u = 0, sel = IRON, top = 2, where = 0, edit = false, keep = 0, teams = 0, press_ = [99, 99], lit = 0, note = 0;
const OPT = [["Free for all", "Team Battle"], ["Winner advances", "Loser advances"], ["Lines shown", "Lines hidden"], ["Random fighters", "Pick your fighters"],
  Array.from({length: 25}, (_, k) => k === 24 ? "All 25 fighters" : k ? k + 1 + " fighters" : "1 fighter"), ["Full stocks", "Keep stocks"], ["Percent resets", "Keep percent"]];
const get = k => k === 0 ? teams : k === 1 ? cfg.loser : k === 2 ? cfg.hide : k === 3 ? cfg.pick : k === 4 ? cfg.n - 1 : k === 5 ? cfg.stocks : cfg.percent;
const ALL_ = [0, 1, 2, 3, 4, 5, 6];
let draft = ALL_.map(get);
const titles = {};
function model(name, white) {   // the select's title (menu joint 0x24) with a made name in it
  const key = name + white; if (titles[key]) return titles[key];
  const m = KIT.scenes.css.models.menu, up = []; for (let i = 0x24; i >= 0; i = m[i].p) up.unshift(i);
  return titles[key] = up.map((i, n) => Object.assign({}, m[i], {p: n - 1, d: i !== 0x24 ? [] : m[i].d.map((d, k) => Object.assign({}, d, {tex: d.tex.map(t => {
    const o = Object.assign({}, t); if (name && k === 1) { o.im = KIT.pictures[name]; delete o.tb; delete o.nt; o.an = null; }
    if (white) { o.tev = Object.assign({}, t.tev, {k: [255, 255, 255, 255], t0: [255, 255, 255, 255]}); if (o.an) o.an = Object.assign({}, o.an, {tr: o.an.tr.filter(q => q.t < 12)}); } return o; })}))}));
}
function name(mode, tm, at, wide = 1, side = 0) {
  if (wide <= 0) return; let f = M[mode][tm ? 2 : 1]; const made = typeof M[mode][1] === "string" ? M[mode][1] : ""; if (made) f = tm ? 13 : 2;
  const m = model(made, !!at), n = m.length - 1, w = HSD.pose(m, {f}).X[n], S = at ? at[2] * 106 / 130 : 1, px = (x, y) => w[12] + w[0] * x + w[4] * y, X = w[12] + w[0] * 3.55, Y = w[13] - w[5] * .65;
  const edge = side ? px(8.55, 1.7) : px(-1.45, -3), x0 = at ? wx(at[0]) - X * S : 0;
  HSD.draw(m, {f, s: [S * wide, S, 1], t: [x0 + edge * S * (1 - wide), at ? wy(at[1]) - Y * S : 0, at ? .1 : 0]});
}
const WIPE = 9, wipe = {old: [IRON, 0], now: [IRON, 0], k: WIPE, tick(m, t) { if (this.k < WIPE) this.k++; else if (this.now[0] !== m || this.now[1] !== t) { this.old = this.now; this.now = [m, t]; this.k = 1; } }, draw(at) { const k = this.k / WIPE; name(...this.old, at, 1 - k, 0); name(...this.now, at, k, 1); }};
const X0 = 72, Y0 = 46, X1 = 568, Y1 = 402, LX = 88, LY = 76, LW = 244, PITCH = 21.12, SIZE = .576, RX = 354, RW = 198, OY = ALL_.map(k => 252 + 21.4 * k);
const says = m => m === IRON ? [draft[3] ? "Everyone picks their own line" : SAYS[0][0], ...SAYS[draft[1]].slice(1)] : M[m][3];
function arrows(y) { const o = i => edit && press_[i] >= 5 && lit % 30 < 20 ? 1 : 0; HSD.draw(KIT.scenes.tour1.models[3], {f: 0, t: [0, 0, .3], jt: {1: [wx(RX + 21), wy(y), 0], 2: [wx(RX + RW - 33), wy(y), 0]}, jf: {1: o(0), 2: o(1)}}); }
function inside() {
  for (let k = 0; k < ROWS; k++) {
    const i = top + k, y = LY + PITCH * (k + .5), chosen = i === sel; KIT.plate(LX, y, LW, chosen && !where, {scale: SIZE});
    KIT.text(M[i][0], LX + 20, y, {w: 158, size: [.45, .455], col: chosen ? where ? C.gold : C.white : SOFT}); if (i === IRON) KIT.text("Now", LX + LW - 60, y, {w: 34, align: 2, size: [.36, .4], col: C.green});
  }
  const tri = (y, d) => HSD.quads(-1, [[-6, 0], [6, 0], [0, 6 * d]].flatMap(([a, b]) => [KIT.x(LX + LW / 2 + a), KIT.y(y + b), 0, 0, 0]), C.gold); if (top) tri(LY - 1, -1); if (top + ROWS < M.length) tri(LY + PITCH * ROWS + 2, 1);
  wipe.draw([RX + RW / 2, 112, 1.6]);
  KIT.rect(RX, 147, RX + RW, 148.2, [.6, .6, .64, .8]);
  const [om] = wipe.old, [nm] = wipe.now, k = wipe.k / WIPE, words = (m, a) => says(m).forEach((s, i) => KIT.text(s, RX, 164 + i * 19, {w: RW, size: [.43, .47], col: fade(C.white, a)}));
  if (om === nm) words(nm, 1); else if (k < .5) words(om, 1 - 2 * k); else words(nm, 2 * k - 1);
  KIT.rect(RX, 235, RX + RW, 236.2, [.6, .6, .64, .8]);
  OPT.forEach((o, n) => { if (n && sel !== IRON) return; const me = where === n + 1; KIT.plate(RX - 4, OY[n], RW + 8, me, {value: [34, RW - 38], scale: .576}); if (me) arrows(OY[n]); KIT.text(o[draft[n]], RX + 34, OY[n], {w: RW - 80, align: 1, size: [.45, .47], col: me && edit ? C.gold : C.white}); });
}
const snd = k => LINEUP.say && LINEUP.say(k);
function set() {   // the room takes it; a run under way starts over, as a set does when a setting changes
  const lines = l => l.slice(0, 5).join(), was = lines(ALL_.map(get)); teams = draft[0]; cfg.loser = draft[1]; cfg.hide = draft[2]; cfg.pick = draft[3]; cfg.n = draft[4] + 1; cfg.stocks = draft[5]; cfg.percent = draft[6]; if (was !== lines(draft)) LINEUP.fresh();   // (stocks and percent: the run goes on) if (MODES.changed) MODES.changed();
}
return {
  on: () => on || u > 0, reset() { on = false; u = 0; },
  open() { on = true; draft = ALL_.map(get); sel = IRON; top = M.length - ROWS; where = 0; edit = false; wipe.old = wipe.now = [IRON, teams]; wipe.k = WIPE; snd("forward"); },
  tick() { u = Math.max(0, Math.min(15, u + (on ? 1 : -1))); lit++; if (note) note--; wipe.tick(sel, draft[0]); press_[0]++; press_[1]++; },
  press(b) {
    if (!on || u < 12) return; const n = OPT.length;
    if (edit) {
      const k = where - 1, l = OPT[k].length; if (b === "left" || b === "right") { draft[k] = (draft[k] + (b === "right" ? 1 : l - 1)) % l; press_[b === "right" ? 1 : 0] = 0; snd("move"); }
      else if (b === "a" || b === "start") { edit = false; snd("forward"); set(); } else if (b === "b") { draft[k] = keep; edit = false; snd("back"); }
    } else if (b === "b") { on = false; snd("back"); }
    else if (where === 0) {
      if (b === "up" || b === "down") { sel = (sel + (b === "down" ? 1 : M.length - 1)) % M.length; top = Math.max(sel - ROWS + 1, Math.min(top, sel)); snd("move"); }
      else if (b === "right") { where = 1; snd("move"); }
      else if (b === "a" || b === "start") { if (sel === IRON) { set(); on = false; snd("forward"); } else { note = 90; snd("error"); } }
    } else if (b === "left") { where = 0; snd("move"); }
    else if (b === "up" || b === "down") { const m = sel === IRON ? n : 1; where = 1 + (where - 1 + (b === "down" ? 1 : m - 1)) % m; snd("move"); }
    else if (b === "a") { edit = true; lit = 0; keep = draft[where - 1]; snd("forward"); } else if (b === "start") { set(); on = false; snd("forward"); }
  },
  title() { HSD.scene(KIT.scenes.css); HSD.setFog(false); name(IRON, teams, null); },
  draw() {
    if (u <= 0) return; HSD.scene(KIT.camera); HSD.setFog(false); KIT.rect(0, 0, 640, 480, [0, 0, 0, .84 * clamp(u / 9)]);
    if (KIT.window(X0, Y0, X1, Y1, "GAME MODE", u, note ? "Only Ironman here" : "")) { inside(); const c = 1 - ease((u - 9) / 6); if (c > 0) KIT.rect(X0 + 3, Y0 + 24, X1 - 3, Y1 - 3, [.12, .12, .13, c], {z: .5}); }
  },
};
})();
