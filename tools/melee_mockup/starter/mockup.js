// A small menu to start from: a list of options with values, and a window that opens on A. Change this file.
"use strict";
const MOCKUP = (() => {
const rows = [["Stocks", ["1", "2", "3", "4"], 3], ["Time limit", ["None", "5:00", "8:00"], 2], ["Player", ["Fox", "Marth", "Jigglypuff"], 0]];
const who = [[2, 0], [9, 0], [15, 0]];   // Fox, Marth, Jigglypuff in the character select's order (pack.py COSTUMES)
let cur = 0, open = false, age = 0, since = 0;
return {
  tick() { since++; age++; },
  press(b) {
    if (open) { if (b === "b" || b === "a") { open = false; since = 0; } return; }
    const r = rows[cur], n = r[1].length;
    if (b === "down") cur = (cur + 1) % rows.length;
    else if (b === "up") cur = (cur + rows.length - 1) % rows.length;
    else if (b === "right") r[2] = (r[2] + 1) % n;
    else if (b === "left") r[2] = (r[2] + n - 1) % n;
    else if (b === "a") { open = true; age = 0; }
  },
  draw() {
    KIT.background();
    KIT.screen(open ? "A window." : "A menu of Melee's own parts.");
    if (KIT.t < 12) return;
    rows.forEach((r, i) => {
      const y = 126 + i * 40;
      KIT.plate(108, y, 424, i === cur && !open, {value: [230, 380]});
      KIT.text(r[0], 124, y);
      KIT.text(r[1][r[2]], 338, y, {w: 150, align: 1});
    });
    if (open) {
      KIT.rect(0, 0, 640, 480, [0, 0, 0, .78]);
      if (KIT.window(170, 110, 470, 400, "PLAYER", age, "1 / 3")) {
        const [c, k] = who[rows[2][2]], p = KIT.character("p", c, k);
        if (p >= 0) KIT.picture(p, 190, 146, 326, 334);
        KIT.cursor(190, 146, 326, 334);
        KIT.picture(KIT.character("s", c, k), 346, 150, 378, 182);
        KIT.text(rows[2][1][rows[2][2]], 346, 210, {w: 110, col: KIT.colour.gold});
      }
      KIT.hints([["B", "Close"]], age);
    } else KIT.hints([["A", "Open"], ["B", "Back"]], since);
  },
};
})();
