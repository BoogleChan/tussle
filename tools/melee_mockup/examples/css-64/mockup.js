// Data > Cosmetics > Character select: a section with a tab for each style of character select, and its Smash 64 style: the fighter
// itself in the door where Melee has a portrait. Under the coin it stands in its idle and turns, 2 degrees a frame; chosen, it turns
// to the front, 20 a frame, and plays a victory pose, whose last frame holds (Smash 64's own numbers, mnplayersvs.c of its decomp).
// The select, its doors, coins, hands and banner are Melee's own; the menu round it is the launcher's (menu.js).
// docs/css-64-mockup-2026-12-27.md
"use strict";
const MOCKUP = (() => {
const C = KIT.colour, clamp = v => Math.max(0, Math.min(1, v)), smooth = u => { u = clamp(u); return u * u * (3 - 2 * u); }, mix = (a, b, u) => a + (b - a) * u, RAD = Math.PI / 180;
const ROWS = [["Dr. Mario", 21, "Mario", 8, "Luigi", 7, "Bowser", 5, "Peach", 12, "Yoshi", 17, "DK", 1, "C. Falcon", 0, "Ganondorf", 24],
  ["Falco", 19, "Fox", 2, "Ness", 11, "Ice Climbers", 14, "Kirby", 4, "Samus", 16, "Zelda", 18, "Link", 6, "Young Link", 20],
  ["", -1, "Pichu", 23, "Pikachu", 13, "Jigglypuff", 15, "Mewtwo", 10, "Mr. Game & Watch", 3, "Marth", 9, "Roy", 22, "", -1]]
  .map(r => { const o = []; for (let i = 0; i < r.length; i += 2) o.push({name: r[i], pic: r[i + 1]}); return o; });
const COLX = [65, 128, 192, 257, 320, 385, 449, 513, 576], ROWY = [102, 161, 221], PAL = [2, 0, 8, 1], cx = i => 109 + 140.4 * i;
const COSTUMES = [6, 5, 4, 4, 6, 4, 5, 4, 5, 5, 4, 4, 5, 4, 4, 5, 5, 6, 5, 4, 5, 5, 5, 4, 5], NAMES = ["Riley", "Sam", "Quinn"];
let sound = () => {}, seed = 7; const dice = n => { seed = (seed * 1103515245 + 12345) & 0x7fffffff; return (seed >> 8) % n; };

// ---- the settings, and what the select shows
const POSES = ["Random", "Victory 1", "Victory 2", "Victory 3", "Select pose"], ANIMS = ["", "Win1", "Win2", "Win3", "Selected"];
const set = {used: 0, pose: 0};                 // used: the style in use, 0 Melee, 1 Smash 64
const menu = {page: "section", tab: 1, sel: 0, root: 3, u: 0, try: false, note: "", noteT: 0, flash: 99};   // u: 0 the menu, 1 the select over the whole screen
const count = {n: 4};

// ---- the ports. m: the model in the door
const port = i => ({i, on: false, bot: i > 0, x: 0, y: 0, c: 1 + i, r: 1, hold: false, pic: -1, cos: 0, door: 0, wait: 30 + 25 * i, left: 3, qx: 0, qy: 0, m: null});
let ticks = 0, ports = [], banner = 0, leave = 0;
const spot = pic => { for (let r = 0; r < 3; r++) for (let c = 0; c < 9; c++) if (ROWS[r][c].pic === pic) return [c, r]; };
const under = p => p.r < 3 ? ROWS[p.r][p.c].pic : -1, target = p => p.r < 3 ? [COLX[p.c] + 14, ROWY[p.r] + 14] : [cx(p.i) + 12, 330];
function reset() {
  seed = 7; banner = leave = 0; ports = [0, 1, 2, 3].map(port);
  ports.forEach(p => { p.on = p.i < count.n; p.hold = true; p.c = [2, 7, 4, 6][p.i]; p.r = [1, 0, 0, 2][p.i]; const t = target(p); p.x = t[0]; p.y = t[1]; p.door = p.on ? 30 : 0; if (p.on) show(p, under(p)); });
}
const taken = (p, pic, k) => ports.some(q => q !== p && q.on && q.pic === pic && q.cos === k);
function show(p, pic) {   // the fighter under the coin changes: the new one goes on turning from where the last one was
  if (p.pic === pic) return; p.pic = pic; p.cos = 0;
  if (pic < 0) { p.m = null; return; }
  while (p.cos < COSTUMES[pic] - 1 && taken(p, pic, p.cos)) p.cos++;
  p.m = {how: "turn", ang: p.m ? p.m.ang : 0, f: 0, w: 0, u: 1, back: null, anim: null};
}
function place(p) {
  if (!p.hold || p.pic < 0) { sound("error"); return; }
  p.hold = false; p.qx = p.x - 14; p.qy = p.y - 14; sound("put"); sound(String(p.pic));
  p.m.how = "front"; p.m.anim = ANIMS[set.pose || 1 + dice(3)]; p.wait = 200 + dice(160);
}
function lift(p) {
  if (p.hold) return; p.hold = true; sound("take"); const s = spot(p.pic); p.c = s[0]; p.r = s[1];
  if (p.m.how === "win") { p.m.back = {anim: p.m.anim, f: p.m.w}; p.m.u = 0; p.m.f = 0; }
  p.m.how = "turn"; p.wait = 50 + dice(40); p.left = 3 + dice(5);
}
function costume(p, d) { const n = COSTUMES[p.pic] || 1; let k = p.cos; do k = (k + d + n) % n; while (k !== p.cos && taken(p, p.pic, k)); if (k !== p.cos) { p.cos = k; sound("move"); } }
function move(p, b) {
  const dx = b === "right" ? 1 : b === "left" ? -1 : 0;
  if (p.r > 2) { if (b === "up") { p.r = 2; p.c = [1, 3, 5, 7][p.i]; } }
  else if (dx) { do p.c = (p.c + dx + 9) % 9; while (ROWS[p.r][p.c].pic < 0); }
  else if (b === "up") p.r = Math.max(0, p.r - 1);
  else if (p.r < 2) { p.r++; if (p.r === 2) p.c = Math.max(1, Math.min(7, p.c)); }
  else if (!p.bot) p.r = 3;
}
const BLEND = 8, WAIT = pic => KIT.fighters[pic].anims.Wait1 ? "Wait1" : "Wait";
function turnModel(p) {
  const m = p.m; if (!m) return; const F = KIT.fighters[p.pic].anims;
  m.f = (m.f + 1) % F[WAIT(p.pic)].end; if (m.u < 1) m.u = Math.min(1, m.u + 1 / BLEND);
  if (m.how === "turn") m.ang = (m.ang + 2) % 360;
  else if (m.how === "front") { if (m.ang >= .1) m.ang += 20; if (m.ang < .1 || m.ang > 360) { m.ang = 0; m.how = "win"; m.w = 0; m.u = 0; m.back = {anim: WAIT(p.pic), f: m.f}; } }
  else m.w = Math.min(F[m.anim].end - 1, m.w + 1);
  // the camera goes to the pose's middle as the pose comes in, and back again
  const to = m.how === "win" ? 1 : 0; m.cam = m.cam === undefined ? to : Math.max(0, Math.min(1, m.cam + (to ? 1 : -1) / 24));
  if (m.how === "win") m.seen = m.anim;
}
function bot(p) {
  if (--p.wait > 0) return;
  if (!p.hold) { lift(p); return; }
  if (p.left-- <= 0) { place(p); return; }
  move(p, ["left", "right", "right", "up", "down"][dice(5)]); if (dice(4) === 0) costume(p, 1); p.wait = 26 + dice(50);
}

// ---- the select's models (as examples/lobby-ports)
const kept = new Map(), at = (x, y, z) => [(x - 320) / 9.117, (240 - y) / 8.327, z];
function hand(i) {   // joint 3's picture is the port's number and colour: 5 x port
  if (!kept.has(i)) kept.set(i, KIT.scenes.css.models.hand.map((j, n) => n !== 3 ? j : Object.assign({}, j, {d: j.d.map(d => Object.assign({}, d, {tex: d.tex.map(t => t.an ? Object.assign({}, t, {an: Object.assign({}, t.an, {tr: t.an.tr.map(q => Object.assign({}, q, {k: [[0, 1, HSD.ev(q.k, i * 5), 0]]}))})}) : t)}))})));
  return kept.get(i);
}
const coin = (i, x, y, z) => HSD.draw(KIT.scenes.css.models.token, {f: i * 4, df: {"3,0": i * 40, "3,1": i * 40}, t: at(x, y, z || 1)});
// the fighter in a door: drawn see-through into a picture of the portrait's shape, which the door then shows in the portrait's place,
// so its frame, emblem, shutters and name are Melee's. FRAMES (frames.js): each fighter's middle and height, idle and in each pose
// the portrait's own shape on the screen; its name plate covers all below SEEN[1] of it and the frame's top all above SEEN[0]
const W = 129.4, H = 158.2, SEEN = [.05, .73], PART = SEEN[1] - SEEN[0], OFF = .5 - (SEEN[0] + SEEN[1]) / 2;
const FLAT = [[0, 0, 0, 1], [.43, 0, 0, 1], [0, 0, .43, 1], [0, .43, 0, 1]];   // Mr. Game & Watch's four colors, PlGw.dat's own
// Smash 64's light at the feet of a fighter that isn't chosen (mnPlayersVSSpotlightProcUpdate): there on one frame, gone on the next,
// and gone for good once chosen; Donkey Kong's is a third larger. Its picture is in Smash 64's own files: this one is made here
const FLOOR = .668, lit = p => p.m.how === "turn" && ticks % 2 === 0; let light = -1;
function makeLight() {
  const w = 128, h = 64, px = new Uint8Array(w * h * 4);
  for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) { const r = Math.hypot((x + .5) / w * 2 - 1, (y + .5) / h * 2 - 1); px.fill(255, (y * w + x) * 4, (y * w + x) * 4 + 3); px[(y * w + x) * 4 + 3] = 255 * smooth((1 - r) / .75); }
  light = HSD.addTex(w, h, px);
}
function model(p) {
  const m = p.m, key = p.pic === 3 ? "3" : p.cos ? p.pic + "_" + p.cos : String(p.pic), F = FRAMES[p.pic], a = F.Wait, b = F[m.seen] || a, u = smooth(m.cam || 0), win = m.how === "win";
  const anim = win ? m.anim : WAIT(p.pic), f = win ? m.w : m.f, from = m.u < 1 && m.back ? {anim: m.back.anim, f: m.back.f, u: smooth(m.u)} : null;
  const o = {clear: 1, height: mix(a[2], b[2], u), x: mix(a[0], b[0], u), y: mix(a[1], b[1], u), turn: m.ang * RAD, from}; o.y -= OFF * o.height; if (p.pic === 3) o.tint = FLAT[p.cos];
  if (p.pic === 14) { const apart = 3.2 * (1 - u); o.at = [-apart, 0, 0]; o.with = [{name: p.cos ? "25_" + p.cos : "25", at: [apart, 0, 0], from}]; }   // Popo and Nana turn as a pair
  { const h = a[2] * 1.06, w = b[1] - OFF * b[2]; o.height = mix(h, b[2], u); o.y = mix((FLOOR - .5) * h, w, u); }   // idle, everyone stands on one floor, the light's middle
  const big = KIT.fighter("big" + p.i, key, anim, f, 388, 474, o);
  return HSD.target("door" + p.i, 259, 316, [0, 0, 0, 0], () => { HSD.scene(KIT.camera); HSD.setFog(false); gl.disable(gl.DEPTH_TEST); gl.disable(gl.BLEND); 
    if (!lit(p)) { KIT.picture(big, 0, 0, 640, 480); gl.enable(gl.BLEND); return; }
    const half = 320 * (p.pic === 1 || p.pic === 5 || p.pic === 14 ? .98 : .76), y = 480 * (.5 - o.y / o.height), tall = 480 * .075 * (half / 243);
    KIT.picture(light, 320 - half, y - tall, 320 + half, y + tall); gl.enable(gl.BLEND);   // (this picture is upside down) the light first, then the fighter over it, the more solid of the two alphas kept
    const most = gl.getExtension("EXT_blend_minmax"); gl.blendEquationSeparate(gl.FUNC_ADD, most.MAX_EXT); KIT.picture(big, 0, 0, 640, 480); gl.blendEquation(gl.FUNC_ADD); });
}
function select(style) {
  const css = KIT.scenes.css, pics = ports.map(p => style && p.on && p.m && p.door > 0 ? model(p) : -1);   // before the page's own drawing
  HSD.scene(css); HSD.setFog(false); HSD.draw(css.models.back, {f: KIT.t % 201});
  const o = {f: 0, jf: {2: 20}, df: {}, jt: {}, hide: new Set([0x38, 0x39, 0x3a, 0x3b, 0x56]), hd: new Set(), im: {}};
  ports.forEach((p, i) => {
    const tab = [0xa5, 0xa7, 0xa9, 0xab][i]; o.jf[[0x85, 0x8d, 0x95, 0x9d][i]] = p.door; o.jf[tab + 1] = p.on ? 1 : 2;
    o.jf[0x29 + i] = PAL[i]; o.df[(0x2e + i) + ",0"] = o.df[(0x2e + i) + ",1"] = PAL[i]; o.hide.add(0x3d + 6 * i); o.hide.add(0x71 + 5 * i); o.hide.add(0x72 + 5 * i);
    if (p.pic >= 0 && p.door > 0) { o.jf[0x2e + i] = p.pic; o.jf[0x33 + i] = p.pic + 30 * p.cos; if (pics[i] >= 0) o.im[0x33 + i] = pics[i]; } else { o.hide.add(0x33 + i); o.hide.add(0x2e + i); }
  });
  HSD.draw(css.models.menu, o);
  HSD.scene(KIT.camera);
  ports.forEach((p, i) => { if (p.on && p.door > 14) KIT.text(i ? NAMES[i - 1] : "You", cx(i) - 47, 403, {w: 94, align: 1, size: [.6, .62], col: [1, 1, 1, clamp((p.door - 14) / 6)]}); });
  HSD.scene(css);
  ports.forEach(p => { if (p.on && !p.hold) coin(p.i, p.qx, p.qy); });
  ports.slice().reverse().forEach(p => { if (!p.on) return; if (p.hold) coin(p.i, p.x - 14, p.y - 14, 1.5); HSD.draw(hand(p.i), {f: p.hold ? 1 : p.r > 2 ? 0 : 2, t: at(p.x - 35, p.y - 5, 2 + p.i * .01)}); });
  if (banner > 0) HSD.draw(css.models.ready, {f: banner <= 100 ? banner - 1 : 10 + (banner - 101) % 91});
  HSD.scene(KIT.camera);
  if (leave > 0) { KIT.rect(0, 0, 640, 480, [0, 0, 0, leave < 60 ? clamp(leave / 20) : clamp((90 - leave) / 20)]); if (leave > 20 && leave < 66) KIT.text("The stage select comes next", 120, 240, {w: 400, align: 1, size: [.7, .74]}); }
}
const ready = () => { const l = ports.filter(p => p.on); return l.length > 1 && l.every(p => !p.hold); };

// ---- the section's page
const TABS = ["Melee", "Smash 64"];
function rows() {
  if (menu.page === "root") return [{l: "Fighters", arrow: 1, d: "Make skins for the fighters: their colors, and the colors of what they carry and throw."}, {l: "Stages", arrow: 1, d: "Make skins for the stages, a layer at a time. Only you see your stage skins."},
    {l: "Audio", arrow: 1, d: "Add your own music, and choose where each song plays."}, {l: "Character select", v: TABS[set.used], arrow: 1, go: 1, d: "The style of the character select, one tab for each."}];
  const use = {l: "Use this style", v: set.used === menu.tab ? "On" : "Off", use: 1, d: menu.tab ? "On: the fighters stand in the doors, turning while you point at them. Choose one and it faces you and poses." : "On: Melee's own character select, with its portraits."};
  const go = {l: "Try it", arrow: 1, try: 1, d: "The character select in this style, over the whole screen. Nothing you choose there is kept."};
  return menu.tab ? [use, {l: "When chosen", v: POSES[set.pose], lr: 1, d: ["One of the fighter's three victory poses from the results screen, a different one each time.", "The first victory pose, for every fighter.", "The second victory pose, for every fighter.", "The third victory pose, for every fighter.", "A pose named Selected that is on the disc for every fighter, beside the victory poses."][set.pose]}, go] : [use, go];
}
const say = s => { menu.note = s; menu.noteT = 150; }, VIEW = [387, 76, 605, 239.5];
function page() {
  const M = MENU, c = M.c, R = rows(), sec = menu.page === "section"; M.at(KIT.t);
  c.drawImage(M.back, 0, 0, 640, 480); M.title(sec ? "Character select" : "Cosmetics"); M.frame(28, 62, 360, 326, M.BLUE);
  if (sec) {   // the tabs, as Audio's lists have them, on L and R
    M.text("L", 44, 78, 12, M.VALUE, {sk: 0, al: .5}); M.text("R", 344, 78, 12, M.VALUE, {sk: 0, al: .5});
    TABS.forEach((t, i) => { const x0 = 56 + i * 139, x1 = x0 + 136, on = menu.tab === i; M.rr(x0, 73, x1, 95, 5); c.fillStyle = M.rgb(on ? [60, 70, 150] : [24, 26, 48]); c.fill(); M.text(t, (x0 + x1) / 2, 76, 15, on ? M.WHITE : M.DIM, {al: .5, sh: on ? 1 : 0});
      if (set.used === i) { c.beginPath(); c.arc(x0 + 12, 84, 3.5, 0, 7); c.fillStyle = M.rgb(M.VALUE); c.fill(); } });
  }
  R.forEach((r, i) => { const y = (sec ? 108 : 76) + i * 27, on = i === menu.sel, col = on ? M.INK : M.LABEL;
    if (on) M.plate(34, 354, y - 2, 25); M.text(r.l, 54, y, 20, col, {fit: r.v ? 165 : 270, sh: on ? 0 : 1});
    if (r.v) { const x = r.arrow && !on ? 326 : on ? 318 : 346, w = Math.min(120, M.width(r.v, 16)); M.text(r.v, x, y + 2, 16, on ? M.INK : M.VALUE, {al: 1, sh: on ? 0 : 1, fit: 120}); if (on && r.lr) { M.text("<", x - w - 14, y + 4, 12, M.INK, {sh: 0, sk: 0}); M.text(">", x + 4, y + 4, 12, M.INK, {sh: 0, sk: 0}); } }
    if (r.arrow && !on) M.text(">", 334, y + 4, 13, M.VALUE, {sk: 0}); });
  M.frame(376, 62, 616, 268, M.TEAL); if (sec || menu.sel === 3) c.drawImage(gl.canvas, VIEW[0], VIEW[1], VIEW[2] - VIEW[0], VIEW[3] - VIEW[1]);
  M.text(sec ? TABS[menu.tab] + " style" : menu.sel === 3 ? TABS[set.used] + " style" : "That page is as it is today", 496, 244, 12, [190, 240, 240], {al: .5, sk: 0});
  M.frame(18, 344, 622, 470, M.GREY); M.wrap(R[menu.sel].d, 38, 358, 16, 566);
  M.hints(sec ? [["A", "Select"], ["L R", "Style"], ...(R[menu.sel].lr ? [["< >", "Change"]] : []), ["B", "Back"]] : [["A", "Select"], ["B", "Back"]]);
  if (menu.noteT > 0) { c.globalAlpha = Math.min(1, menu.noteT / 20); M.rr(170, 20, 470, 48, 8); c.fillStyle = "rgba(10,9,20,.92)"; c.fill(); c.strokeStyle = M.rgb(M.VALUE); c.lineWidth = 1.5; c.stroke(); M.text(menu.note, 320, 27, 14, M.WHITE, {al: .5, sk: 0, fit: 280}); c.globalAlpha = 1; }
}
function onMenu(b) {
  const R = rows(), r = R[menu.sel], n = R.length;
  if (b === "up" || b === "down") { menu.sel = (menu.sel + (b === "up" ? n - 1 : 1)) % n; sound("move"); }
  else if (menu.page === "root") { if (b === "a") { if (r.go) { menu.page = "section"; menu.tab = set.used; menu.sel = 0; sound("forward"); } else say("That page exists already."); } else if (b === "b") say("Back to Data."); }
  else if (b === "l" || b === "r") { const label = r.l; menu.tab = (menu.tab + 1) % TABS.length; menu.sel = Math.max(0, rows().findIndex(q => q.l === label)); sound("move"); }
  else if (b === "b") { menu.page = "root"; menu.sel = 3; sound("back"); }
  else if (r.lr && (b === "left" || b === "right" || b === "a")) { set.pose = (set.pose + (b === "left" ? POSES.length - 1 : 1)) % POSES.length; sound("move"); }
  else if (r.use && (b === "a" || b === "left" || b === "right")) { set.used = set.used === menu.tab ? 1 - menu.tab : menu.tab; sound("forward"); }
  else if (r.try && (b === "a" || b === "start")) tryIt();
}
function tryIt() { menu.try = true; sound("forward"); const p = ports[0]; p.bot = false; if (!p.hold) lift(p); }
function back() { menu.try = false; sound("back"); const p = ports[0]; p.bot = true; p.wait = 40; if (p.r > 2) move(p, "up"); }
reset(); ports[0].bot = true;
return {
  ports: () => ports, set, menu, count, tryIt, COSTUMES, ROWS, reset() { reset(); ports[0].bot = !menu.try; }, sound(f) { sound = f; },
  players(n) { count.n = n; ports.forEach(p => { const on = p.i < n; if (on === p.on) return; p.on = on; sound(on ? "open" : "shut"); if (on) { p.door = 0; p.hold = true; p.pic = -1; p.m = null; p.wait = 60; } else p.door = 40; }); },
  hear: () => menu.try, 
  tick() {
    ticks++;
    menu.u = Math.max(0, Math.min(1, menu.u + (menu.try ? 1 : -1) / 16)); if (menu.noteT > 0) menu.noteT--;
    if (leave > 0) { if (++leave === 45) { ports.forEach(p => { if (p.on) { const s = sound; sound = () => {}; lift(p); sound = s; } }); } if (leave >= 90) leave = 0; }
    ports.forEach(p => {
      if (p.on) { if (p.door < 30) p.door++; } else if (p.door >= 40) { if (++p.door >= 70) { p.door = 0; p.pic = -1; p.m = null; } }
      if (!p.on) return; if (p.bot && !leave) bot(p);
      const t = target(p); p.x += (t[0] - p.x) * .3; p.y += (t[1] - p.y) * .3;
      if (p.hold) { const near = Math.hypot(t[0] - p.x, t[1] - p.y) < 26; if (near) show(p, under(p)); }
      turnModel(p);
    });
    banner = ready() && !leave ? banner + 1 : 0;
  },
  press(b, who) {
    if (leave) return;
    if (!menu.try) { if (who === 1 && menu.u < .5) onMenu(b); return; }
    const p = ports[(who || 1) - 1]; if (!p || !p.on) return; p.bot = false;
    if (["up", "down", "left", "right"].includes(b)) move(p, b);
    else if (b === "x" || b === "y") { if (p.pic >= 0) costume(p, b === "x" ? 1 : -1); }
    else if (b === "a") { if (p.hold) place(p); else if (under(p) === p.pic) lift(p); }
    else if (b === "start") { if (p.hold) place(p); else if (ready()) { leave = 1; sound("forward"); } else sound("error"); }
    else if (b === "b") { if (!p.hold) lift(p); else if (who === 1) back(); }
  },
  draw() {
    const M = MENU, c = M.c; select(menu.try || menu.u > 0 || menu.page === "section" ? menu.tab : set.used);
    M.cv.style.visibility = menu.u >= 1 ? "hidden" : "visible"; if (menu.u >= 1) return;
    page(); if (menu.u <= 0) return;   // Try it: the preview grows until it is the screen
    const u = smooth(menu.u), q = [0, 0, 640, 480].map((v, i) => mix(VIEW[i], v, u)); c.drawImage(gl.canvas, q[0], q[1], q[2] - q[0], q[3] - q[1]);
  },
  // Tournament's camera, which the kit's text and pictures are placed by (its files aren't in this pack)
  init() { KIT.camera = {cam: {eye: [0, 0, 106], at: [0, 0, 0], near: .1, far: 32768, p: [25, 1.2173, 0, 0]}, lights: [], fog: null}; makeLight(); },
  // the middle (x, y) and height each fighter is seen at, idle and in its poses, measured from its model: for frames.js
  measure(pic) {
    const A = KIT.fighters[pic].anims, w = WAIT(pic), out = {}, all = l => l.reduce((a, b) => a.map((v, k) => k < 3 ? Math.min(v, b[k]) : Math.max(v, b[k]))), two = pic === 14;
    const seen = (n, f) => two ? all([KIT.bounds("14", n, f), KIT.bounds("25", n, f)]) : KIT.bounds(String(pic), n, f), r2 = v => Math.round(v * 100) / 100;
    const i = all([0, .25, .5, .75].map(k => seen(w, Math.floor(A[w].end * k)))), wide = (i[6] + (two ? 3.2 : 0)) * 2 * H / W;
    out.Wait = [0, (i[1] + i[4]) / 2, Math.max((i[4] - i[1]) * 1.06 / PART, wide * .74)];
    for (const n of ANIMS.slice(1)) { const e = A[n].end, b = all([.8, .9, 1].map(k => seen(n, Math.min(e - 1, Math.floor(e * k))))); const most = out.Wait[2] * 1.3, h = Math.min(most, Math.max(out.Wait[2] * .9, (b[4] - b[1]) * 1.06 / PART, (b[3] - b[0]) * .95 * H / W));
      out[n] = [(b[0] + b[3]) / 2, h === most ? Math.min((b[1] + b[4]) / 2, b[1] + h * PART / 2.12) : (b[1] + b[4]) / 2, h]; }
    for (const k in out) out[k] = out[k].map(r2); return out;
  },
};
})();
