// The lobby room's Game Mode window, over the character select. Tournament mode's parts (its window, option
// rows, turning ring and value arrows) and the select's own mode titles. docs/melee-mockup-tool.md; mncharsel.c mu_mode_*.
"use strict";
const MOCKUP = (() => {
const C = KIT.colour, clamp = v => Math.max(0, Math.min(1, v)), ease = u => 1 - (1 - clamp(u)) ** 2, mix = (a, b, u) => a + (b - a) * u;
const fade = (c, a) => [c[0], c[1], c[2], c[3] * a];
// name, the title's frame (mnCharSel_803F0A48) for Free for all and Teams or a made title, what it does (SdMenu.usd's own
// words; War's and Tennis's are ours)
const M = [["Melee", 0, 1, ["A standard Smash battle", "for 1 to 4 players."]],
  ["Stamina", 3, 14, ["Players fight until", "HPs reach zero."]],
  ["Super Sudden Death", 4, 15, ["All players start", "with 300% damage."]],
  ["Giant", 7, 17, ["All players are", "giant-sized."]],
  ["Tiny", 8, 18, ["All players are tiny."]],
  ["Invisible", 9, 19, ["All players are invisible."]],
  ["Single-Button", 10, 20, ["The player uses only the", "A Button and the Control", "Stick. Great for beginners."]],
  ["Lightning", 11, 21, ["All players move", "at high speeds."]],
  ["Slo-Mo", 12, 22, ["All players move", "in slow motion."]],
  ["Fixed-Camera", 6, 16, ["The camera does not", "zoom or scroll."]],
  ["War", "war", "war", ["Every stock you take", "is added to yours."]],
  ["Tennis", "tennis", "tennis", ["KOs score points as in", "tennis. After each one,", "everyone starts again."]]];
// the room: mode, teams. The window: open, how far (0-15: it grows to 9, then its content comes), the row, the value
const room = {mode: 0, teams: 0};
let on = false, u = 0, sel = 0, teams = 0, press = [99, 99], wait = 0;
// where: 0 on the modes, 1 on Free for all / Teams, 2 changing it (keep: what B puts back).
let where = 0, keep = 0, lit = 99;
const people = [["Ann", 2, 0], ["Bob", 9, 1], null, null];

// ---- the mode's title: the select's own model (joint 0x24 of its menu), alone. War's and Tennis's names stand in for
// CAMERA's, as mu_name_label does. white: its letters white in place of black (the model's own colour registers)
const titles = {};
function titleModel(name, white) {
  const key = name + white; if (titles[key]) return titles[key];
  const m = KIT.scenes.css.models.menu, up = []; for (let i = 0x24; i >= 0; i = m[i].p) up.unshift(i);
  return titles[key] = up.map((i, n) => Object.assign({}, m[i], {p: n - 1, d: i !== 0x24 ? [] : m[i].d.map((d, k) => Object.assign({}, d, {tex: d.tex.map(t => {
    const o = Object.assign({}, t);
    if (name && k === 1) { o.im = KIT.pictures[name]; delete o.tb; delete o.nt; o.an = null; }
    if (white) { o.tev = Object.assign({}, t.tev, {k: [255, 255, 255, 255], t0: [255, 255, 255, 255]}); if (o.an) o.an = Object.assign({}, o.an, {tr: o.an.tr.filter(q => q.t < 12)}); }
    return o; })}))}));
}
// at: [x, y of its middle, size] on the kit's camera, in the window; without it, where the select has it.
// wide: 0-1, how much of its width it has, held at its left edge (side 0) or its right edge (side 1)
function title(mode, tm, at, wide = 1, side = 0) {
  if (wide <= 0) return;
  let f = M[mode][tm ? 2 : 1]; const made = typeof f === "string" ? f : ""; if (made) f = tm ? 13 : 2;
  const m = titleModel(made, !!at), n = m.length - 1, w = HSD.pose(m, {f}).X[n], o = {f}, S = at ? at[2] * 106 / 130 : 1;
  const px = (x, y) => w[12] + w[0] * x + w[4] * y, cx = w[12] + w[0] * 3.55, cy = w[13] - w[5] * .65;
  const edge = side ? px(8.55, 1.7) : px(-1.45, -3), x0 = at ? wx(at[0]) - cx * S : 0;
  o.s = [S * wide, S, 1]; o.t = [x0 + edge * S * (1 - wide), at ? wy(at[1]) - cy * S : 0, at ? .1 : 0];
  HSD.draw(m, o);
}
// Melee's own change of a menu's title (MnMaAll MenMainPanel_Top, joints 0x54-0x56): in 9 even frames, at full height
// and without fading, the old name is squeezed into its left edge while the new one unrolls beside it. A change asked
// for meanwhile waits for the end, then goes straight to the newest one.
const WIPE = 9;
const wiper = () => ({old: [0, 0], now: [0, 0], k: WIPE,
  reset(m, t) { this.old = this.now = [m, t]; this.k = WIPE; },
  tick(m, t) { if (this.k < WIPE) this.k++; else if (this.now[0] !== m || this.now[1] !== t) { this.old = this.now; this.now = [m, t]; this.k = 1; } },
  draw(at) { const k = this.k / WIPE; title(...this.old, at, 1 - k, 0); title(...this.now, at, k, 1); }});
const inWindow = wiper(), onSelect = wiper();

// ---- the character select, as the room shows it
function select() {
  const css = KIT.scenes.css; HSD.scene(css); HSD.setFog(false);
  HSD.draw(css.models.back, {f: KIT.t % 201});
  const jf = {2: 20}, df = {}, hide = new Set([0x24, 0x3d, 0x43, 0x49, 0x4f, 0x56, 0x38, 0x39, 0x3a, 0x3b]);
  people.forEach((p, i) => {
    jf[[0x85, 0x8d, 0x95, 0x9d][i]] = p ? 40 : 0; jf[[0xa6, 0xa8, 0xaa, 0xac][i]] = p ? 1 : 2;
    const team = i % 2, colour = p ? (room.teams ? [2, 0][team] : [2, 0, 8, 1][i]) : 7;
    jf[0x29 + i] = colour; df[(0x2e + i) + ",0"] = df[(0x2e + i) + ",1"] = colour;
    if (p) { jf[0x33 + i] = p[1] + 30 * p[2]; jf[0x2e + i] = p[1] + 30 * p[2]; if (room.teams) { hide.delete(0x38 + i); jf[0x38 + i] = [2, 0][team]; } }
    else { hide.add(0x33 + i); hide.add(0x2e + i); }
  });
  HSD.draw(css.models.menu, {f: 0, jf, df, hide});
  onSelect.draw();   // the room's title top left
  if (u < 9) HSD.draw(css.models.hand, {f: 0, t: [-31, 21.6, 2]});   // P1's hand on the title: A opens the window
  HSD.scene(KIT.camera); HSD.setFog(false);   // text and pictures are placed on the kit's own camera
  people.forEach((p, i) => { if (p) KIT.text(p[0], 62 + i * 140.4, 403, {w: 94, align: 1, size: [.6, .62]}); });
  KIT.text("4-man survival test!", 208, 52, {w: 290, align: 1, size: [.62, .62]});
}

// the value's arrows: grey; while it is being changed they pulse gold, and the one pressed goes out for 5 frames
function arrows(x0, x1, y) {
  const on = i => where === 2 && press[i] >= 5 && lit % 30 < 20 ? 1 : 0;
  HSD.draw(KIT.scenes.tour1.models[3], {f: 0, t: [0, 0, .3], jt: {1: [wx(x0), wy(y), 0], 2: [wx(x1), wy(y), 0]}, jf: {1: on(0), 2: on(1)}});
}

// ---- the window
const X0 = 72, Y0 = 46, X1 = 568, Y1 = 402, LX = 88, LY = 76, LW = 244, PITCH = 26.4, SIZE = .72, RX = 354, RW = 198;
const rowY = i => LY + PITCH * (i + .5);
function inside() {
  M.forEach((m, i) => {
    const y = rowY(i), chosen = i === sel;
    KIT.plate(LX, y, LW, chosen && where === 0, {scale: SIZE});
    // the chosen mode stays gold while Free for all / Teams has the ring
    KIT.text(m[0], LX + 20, y, {w: 158, size: [.5, .52], col: chosen ? (where ? C.gold : C.white) : [.78, .78, .82, 1]});
    if (i === room.mode) KIT.text("Now", LX + LW - 64, y, {w: 34, align: 2, size: [.38, .44], col: C.green});
  });
  inWindow.draw([RX + RW / 2, 138, 1.9]);   // the mode's title, as the select will show it
  KIT.rect(RX, 194, RX + RW, 195.2, [.6, .6, .64, .8]);
  // what it does: the old words go in the wipe's first half, the new ones come in its second
  const [om] = inWindow.old, [nm] = inWindow.now, k = inWindow.k / WIPE, words = (m, a) => M[m][3].forEach((s, i) => KIT.text(s, RX, 217 + i * 22, {w: RW, size: [.46, .5], col: fade(C.white, a)}));
  if (om === nm) words(nm, 1); else if (k < .5) words(om, 1 - 2 * k); else words(nm, 2 * k - 1);
  KIT.rect(RX, 288, RX + RW, 289.2, [.6, .6, .64, .8]);
  KIT.plate(RX - 4, 326, RW + 8, where > 0, {value: [34, RW - 38]});
  arrows(RX + 21, RX + RW - 33, 326);
  KIT.text(teams ? "Team Battle" : "Free for all", RX + 32, 326, {w: RW - 76, align: 1, size: [.54, .58], col: where === 2 ? C.gold : C.white});
}
function open() { on = true; sel = room.mode; teams = room.teams; inWindow.reset(sel, teams); where = 0; }
const go = w => { where = w; lit = 0; };
// the room takes what the title shows
function set(closing) { room.mode = sel; room.teams = teams; wait = closing ? 12 : 0; }   // wait: until the window has closed
return {
  room, tick() { u = Math.max(0, Math.min(15, u + (on ? 1 : -1))); lit++; if (wait) wait--; else onSelect.tick(room.mode, room.teams); inWindow.tick(sel, teams); press[0]++; press[1]++; },
  press(b) {
    if (!on) { if (b === "a" && u === 0) open(); return; }
    if (u < 12) return;
    if (where === 2) {   // changing Free for all / Team Battle
      if (b === "left" || b === "right") { teams ^= 1; press[b === "right" ? 1 : 0] = 0; }
      else if (b === "a" || b === "start") { set(false); go(1); }
      else if (b === "b") { teams = keep; go(1); }
    } else if (b === "start" || (b === "a" && where === 0)) { set(true); on = false; }
    else if (b === "b") on = false;
    else if (where === 1) { if (b === "left") go(0); else if (b === "a") { keep = teams; go(2); } }
    else if (b === "right") go(1);
    else if (b === "up" || b === "down") { sel = (sel + (b === "down" ? 1 : M.length - 1)) % M.length; }
  },
  draw() {
    select();
    if (u > 0) {
      KIT.rect(0, 0, 640, 480, [0, 0, 0, .84 * clamp(u / 9)]);
      HSD.scene(KIT.camera);
      if (KIT.window(X0, Y0, X1, Y1, "GAME MODE", u, "")) {
        inside();
        const c = 1 - ease((u - 9) / 6);   // what is in it eases in once the window has grown, and out before it shrinks
        if (c > 0) KIT.rect(X0 + 3, Y0 + 24, X1 - 3, Y1 - 3, [.12, .12, .13, c], {z: .5});
      }
    }
  },
};
})();
