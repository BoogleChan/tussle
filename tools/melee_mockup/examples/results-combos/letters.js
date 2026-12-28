// The letters and buttons of the results screen's first mockup (its timeline.js).
"use strict";
const TL = (() => {
const cv = document.createElement("canvas"); cv.width = 1280; cv.height = 960; const c = cv.getContext("2d"); c.scale(2, 2);
const im = s => { const i = new Image(); i.src = s; LOADS.push(i.decode()); return i; };
const {FONT, FONT_PNG} = TLFONT, png = "data:image/png;base64,", fontImg = im(png + FONT_PNG);
FONT["<"] = FONT["<"] || FONT["("];
const FIRST = -123, PC = [[230, 60, 60], [70, 110, 240], [240, 200, 40], [60, 190, 80]];
const NAME = {2: "Fox", 3: "Game & Watch", 4: "Kirby", 5: "Bowser", 9: "Marth", 10: "Mewtwo", 12: "Peach"};
const rgb = (p, a = 1) => `rgba(${p[0]},${p[1]},${p[2]},${a})`, mix3 = (p, q, k) => p.map((v, i) => Math.round(v + (q[i] - v) * k));
const GOLD = [255, 204, 51], VALUE = [255, 214, 90], LABEL = [214, 214, 240], WHITE = [255, 255, 255], DIM = [140, 140, 170];
const MOVE = {1:"item",2:"jab",3:"jab",4:"jab",5:"rapid jab",6:"dash attack",7:"forward tilt",8:"up tilt",9:"down tilt",10:"forward smash",11:"up smash",12:"down smash",13:"neutral air",14:"forward air",15:"back air",16:"up air",17:"down air",18:"neutral B",19:"side B",20:"up B",21:"down B",50:"getup attack",51:"getup attack",52:"pummel",53:"forward throw",54:"back throw",55:"up throw",56:"down throw",61:"ledge attack",62:"ledge attack"};
// ---- text: the game's own font, upright as the results screen's lists are
const tint = {};
function sheet(col) { const k = col.join(); if (tint[k]) return tint[k]; const t = document.createElement("canvas"); t.width = fontImg.width; t.height = fontImg.height; const g = t.getContext("2d"); g.drawImage(fontImg, 0, 0); g.globalCompositeOperation = "source-in"; g.fillStyle = rgb(col); g.fillRect(0, 0, t.width, t.height); return tint[k] = t; }
const width = (s, px) => { let w = 0; for (const ch of s) { const g = FONT[ch]; w += (g ? 34.5 - (g[1] + g[2] - 2) : 13) * px / 32; } return w; };
function text(s, x, y, px, col = WHITE, o = {}) {
  if (o.fit) while (px > 7 && width(s, px) > o.fit) px -= .5;
  if (o.al) x -= width(s, px) * o.al;
  const t = sheet(col), k = px / 32; c.save(); c.globalAlpha *= o.a ?? 1;
  for (const ch of s) { const g = FONT[ch]; if (g) { c.drawImage(t, g[0] % 16 * 32, (g[0] >> 4) * 32, 32, 32, x - (g[1] - 1) * k, y, px, px); x += (34.5 - (g[1] + g[2] - 2)) * k; } else x += 13 * k; }
  c.restore(); return x;
}
const rect = (x0, y0, x1, y1, col, a = 1) => { c.fillStyle = rgb(col, a); c.fillRect(x0, y0, x1 - x0, y1 - y0); };
const rr = (x0, y0, x1, y1, r) => { c.beginPath(); c.roundRect(x0, y0, x1 - x0, y1 - y0, r); };
// ---- the controller's buttons, in the manner of Camera Mode's L and R: the button's shape and colour, its letter on it
const BTN = {Y: [22, [178, 178, 189]], X: [16, [178, 178, 189]], A: [15, [40, 170, 120]], B: [14, [200, 50, 60]], Z: [21, [84, 80, 225]], L: [22, [140, 140, 150]], R: [22, [140, 140, 150]], C: [15, [235, 195, 40]]};
function button(b, x, y) {          // its left end at x, its middle at y; returns its right end
  const q = BTN[b]; if (!q) return text(b, x, y - 7, 13, VALUE);
  const [w, col] = q, m = x + w / 2; c.save(); c.fillStyle = rgb(col); c.strokeStyle = rgb(col); c.lineCap = "round"; c.beginPath();
  if (b === "Y") { c.lineWidth = 11; c.arc(m, y + 7.6, 7.6, Math.PI * 1.26, Math.PI * 1.74); c.stroke(); }
  else if (b === "X") { c.lineWidth = 11; c.arc(m - 7.6, y, 7.6, -Math.PI * .24, Math.PI * .24); c.stroke(); }
  else if (b === "Z") { c.roundRect(x, y - 5.5, w, 11, 5.5); c.fill(); }
  else if (b === "L" || b === "R") { c.moveTo(x, y + 6); c.quadraticCurveTo(x + 2, y - 6.5, m, y - 6.5); c.quadraticCurveTo(x + w - 2, y - 6.5, x + w, y + 6); c.closePath(); c.fill(); }
  else { c.arc(m, y, w / 2, 0, 7); c.fill(); }
  c.restore(); const light = "ABZ".includes(b);
  text(b, m, y - 6.6 + (b === "Y" ? -.6 : b === "L" || b === "R" ? .6 : 0), 12, light ? WHITE : [20, 20, 26], {al: .5}); return x + w;
}
function hints(list, x0, x1, y, a = 1) {   // [buttons, words]...; the last stands at the right end
  c.save(); c.globalAlpha *= a; const one = ([b, s], x) => { for (const q of b.split(" ")) x = button(q, x, y) + (BTN[q] ? 2 : 5); return text(s, x + 2, y - 7.2, 13, [219, 219, 230]); };
  const wide = ([b, s]) => b.split(" ").reduce((w, q) => w + (BTN[q] ? BTN[q][0] : width(q, 13)) + (BTN[q] ? 2 : 5), 4) + width(s, 13);
  const all = list.reduce((w, q) => w + wide(q), 0) + 9 * (list.length - 1), k = Math.min(1, (x1 - x0) / all);   // a long row is drawn smaller
  c.translate(x0, y); c.scale(k, k); x1 = (x1 - x0) / k; x0 = y = 0;
  const l = list.slice(0, -1), z = list[list.length - 1]; let x = x0; const gap = Math.min(15, (x1 - x0 - wide(z) - l.reduce((w, q) => w + wide(q), 0)) / Math.max(1, l.length));
  for (const q of l) { one(q, x); x += wide(q) + gap; } one(z, x1 - wide(z)); c.restore();
}
return {cv, c, text, width, button, hints, rect};
})();
