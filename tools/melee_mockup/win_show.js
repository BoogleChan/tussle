// The win on the room's select, as the game draws it (mn/mncharsel.c mu_sfx_draw): lights and confetti in the winner's door, a
// dark light in the losers', Success! and Failure over them. All its numbers come from the game's own header, mu_win_show.h
// (win_show.py packs them as KIT.pictures.win): change them there, not here.
// const w = WIN(ports => [x0, y0, x1, y1] of that port's door); w.start([won], [lost]); each tick w.step(sound); w.draw()
"use strict";
const WIN = door => {
const V = () => KIT.pictures.win, ramp = (t, a, b) => t <= a ? 0 : t >= b ? 1 : (t - a) / (b - a);
let t = 0, sides = [[], []]; const lights = new Map();
// a light: the game's 10 x 14 grid of its stops' colours, as a picture
function light(name) {
  if (lights.has(name)) return lights.get(name);
  const [cx, cy, rx, ry] = V()[name + "_AT"], s = V()[name], W = 11, H = 15, d = new Uint8Array(W * H * 4);
  for (let j = 0; j < H; j++) for (let i = 0; i < W; i++) {
    const r = Math.hypot((i / (W - 1) - cx) / rx, (j / (H - 1) - cy) / ry); let k = 0; while (k + 2 < s.length && r > s[k + 1][0]) k++;
    const w = Math.max(0, Math.min(1, (r - s[k][0]) / (s[k + 1][0] - s[k][0])));
    for (let c = 0; c < 4; c++) d[(j * W + i) * 4 + c] = s[k][c + 1] + (s[k + 1][c + 1] - s[k][c + 1]) * w;
  }
  const o = HSD.addTex(W, H, d); lights.set(name, o); return o;
}
const hash = x => { x ^= x >>> 16; x = Math.imul(x, 0x7FEB352D); x ^= x >>> 15; x = Math.imul(x, 0x846CA68B); x ^= x >>> 16; return x >>> 0; };
function shine(name, b, a, add) { const u = .5 / 11, v = .5 / 15; rects(light(name), [[...b, u, v, 1 - u, 1 - v]], [1, 1, 1, a], {rgb: 1, add}); }
function confetti(i, b, fade) {
  const v = V(), k = (b[2] - b[0]) / v.DOOR_W, h = (b[3] - b[1]) / k, first = Math.max(0, Math.trunc((t - v.LIGHT_IN0 - v.FALL) / v.EVERY));
  const last = Math.trunc(Math.min(t - v.LIGHT_IN0, v.LIGHT_OUT1 - v.LIGHT_IN0) / v.EVERY), C = gl.canvas, by = v.COLOURS.map(() => []);
  gl.enable(gl.SCISSOR_TEST); gl.scissor(b[0] * C.width / 640, C.height - b[3] * C.height / 480, (b[2] - b[0]) * C.width / 640, (b[3] - b[1]) * C.height / 480);
  for (let n = first; n <= last; n++) {
    const r = hash(n * 4 + i + 0x5E7), age = t - (v.LIGHT_IN0 + v.EVERY * n), p = age / v.FALL; if (age < 0 || age > v.FALL) continue;
    const dx = (r >>> 8) % (2 * v.SWAY + 1) - v.SWAY, cx = r % 196 + 2 + (p < .5 ? -dx * 2 * p : -dx + 4 * dx * (p - .5)), cy = -12 + (h + 12) * p;
    const z = v.SPIN * p + (r >>> 16) % 628 * .01, c = Math.cos(z), s = Math.sin(z), flip = Math.max(.15, Math.abs(Math.cos(v.FLIP * p + (r >>> 20) % 314 * .01)));
    const q = [[-1, -1], [1, -1], [1, 1], [-1, 1]].map(([x, y]) => { const X = x * v.PIECE[0], Y = y * v.PIECE[1] * flip; return [KIT.x(b[0] + (cx + X * c - Y * s) * k), KIT.y(b[1] + (cy + X * s + Y * c) * k), 0, 0, 0]; });
    const col = v.COLOURS[(r >>> 24) % v.COLOURS.length], dark = .75 + .25 * flip;
    HSD.quads(-1, [q[0], q[1], q[2], q[0], q[2], q[3]].flat(), [...col.slice(0, 3).map(m => m * dark / 255), fade]);
  }
  gl.disable(gl.SCISSOR_TEST);
}
function zoom() {
  const v = V(), to = (a, b, x, y) => a + (b - a) * ramp(t, x, y);
  return t <= v.WORD_LAND ? to(v.ZOOM_IN, v.ZOOM_LAND, v.WORD_IN, v.WORD_LAND) : t <= v.WORD_BACK ? to(v.ZOOM_LAND, v.ZOOM_BACK, v.WORD_LAND, v.WORD_BACK) : to(v.ZOOM_BACK, 1, v.WORD_BACK, v.WORD_REST);
}
return {
  start(won, lost) { sides = [won, lost]; t = 1; }, stop() { t = 0; }, at: () => t, on: i => t > 0 && (i === undefined || sides[0].includes(i) || sides[1].includes(i)),
  drop(i) { sides = sides.map(l => l.filter(k => k !== i)); },   // that port's door is gone
  step(sound) { if (!t) return false; t++; if (t === V().WORD_LAND) sound("cheer"); if (t > V().END) { t = 0; return true; } return false; },   // true: just over
  draw() {
    if (!t) return; const v = V(), a = ramp(t, v.LIGHT_IN0, v.LIGHT_IN1) * (1 - ramp(t, v.LIGHT_OUT0, v.LIGHT_OUT1));
    if (a > 0) { sides[1].forEach(i => shine("DARK", door(i), a)); sides[0].forEach(i => shine("LIT", door(i), a, true)); sides[0].forEach(i => confetti(i, door(i), a)); }
    const w = 1 - ramp(t, v.WORD_OUT0, v.WORD_OUT1); if (t < v.WORD_IN || w <= 0) return;
    sides.forEach((l, s) => l.forEach(i => {
      const b = door(i), k = (b[2] - b[0]) / v.DOOR_W, x = b[0] + 100 * k, y = b[1] + v.WORD_Y[s] * k, W = v.WORD_W[s] / 2 * k * zoom(), H = W * v.SHAPE[s][1] / v.SHAPE[s][0];
      KIT.picture("win" + s, x - W, y - H, x + W, y + H, {col: [1, 1, 1, w]});
    }));
  },
};
};
