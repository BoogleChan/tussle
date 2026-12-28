// An online Training CE event's start: the controls are held for 76 frames while the games line up (Slippi's start of a
// match). A VS match shows READY and GO over that; an event shows this window. Not with one PC alone (solo, or with a guest).
"use strict";
const MOCKUP = (() => {
const HOLD = 76, GROW = 9;
const modes = [["Online, with someone on another PC", 1], ["Solo", 0], ["Solo with a guest on this PC", 0]];
let mode = 0, t = 0, bg = -1;
const say = () => { const e = document.getElementById("says"); if (e) e.textContent = modes[mode][0] + ": " + (modes[mode][1] ? (t < HOLD ? "controls held, frame " + t + " of " + HOLD : "you can move") : "no window, you can move at once"); };
return {
  tick() { t++; say(); },
  press(b) {
    if (b === "right") mode = (mode + 1) % modes.length;
    else if (b === "left") mode = (mode + modes.length - 1) % modes.length;
    else if (b !== "a" && b !== "start") return;
    t = 0; say();
  },
  draw() {
    if (bg < 0 && window.BGPIX) bg = HSD.addTex(640, 480, window.BGPIX);
    if (bg >= 0) KIT.picture(bg, 0, 0, 640, 480);
    if (t < 6) KIT.rect(0, 0, 640, 480, [0, 0, 0, 1 - t / 6]);   // the match fading in
    if (!modes[mode][1] || t >= HOLD + GROW) return;
    const age = t < HOLD ? Math.min(GROW, t) : GROW - (t - HOLD);
    const x0 = 222, x1 = 418, y0 = 168, y1 = 216, yc = (y0 + y1) / 2, h = ((y1 - y0) / 2 - 4) * age / GROW;
    KIT.rect(x0 + 4, yc - h, x1 - 4, yc + h, [.03, .03, .07, .92]);
    if (!KIT.window(x0, y0, x1, y1, "", age)) return;
    const size = [.62, .7], W = KIT.width("Syncing...", size);
    KIT.text("Syncing" + ".".repeat(1 + (t / 12 | 0) % 3), 320 - W / 2, yc, {size});
  },
  begin() {
    const p = new Image();
    p.onload = () => { const c = document.createElement("canvas"); c.width = 640; c.height = 480; const x = c.getContext("2d"); x.drawImage(p, 0, 0); window.BGPIX = new Uint8Array(x.getImageData(0, 0, 640, 480).data.buffer); KIT.redraw && KIT.redraw(); };
    p.src = BG; say();
  },
};
})();
