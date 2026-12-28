// The character select's CPU window: A on a CPU's name tag asks who plays it: Melee's CPU, Phillip, later 20XX's.
// It opens centred on the port it is for. The select, its CPU Level panel, coins and hand are the game's own; the window is
// the Game Mode window's (Tournament's parts). docs/phillip-on-the-select-2026-12-21.md
"use strict";
const MOCKUP = (() => {
const C = KIT.colour, clamp = v => Math.max(0, Math.min(1, v)), ease = u => 1 - (1 - clamp(u)) ** 2, mix = (a, b, u) => a + (b - a) * u;
const RED = [1, .45, .38, 1], SOFT = [.78, .78, .82, 1], INK = [.6, .6, .64, .8];
// a fighter: the select's picture number, where its icon is
const F = {Fox: [2, 128, 161], Marth: [9, 449, 221], Falco: [19, 65, 162], Peach: [12, 320, 102], Bowser: [5, 256, 102], Jigglypuff: [15, 256, 221], Falcon: [0, 513, 102], Samus: [16, 385, 161], Yoshi: [17, 385, 102], Luigi: [7, 192, 102], Sheik: [18, 449, 161]};
// Phillip's own AIs, as his server lists them (2026-10-31; not all of them): fighter, against, delay, version, MB. "human": his
// basic one, from human matches. have: downloaded; get: 0-1 while it downloads
const file = o => Object.assign({have: false, get: -1, fail: false}, o);
const AIS = [];
[["Fox", 18, 21, "Fox v4, Falco v4, Marth v3.1, Peach v3, Jigglypuff v3, Samus v3, Sheik v3, Yoshi v3, Falcon v1, human v3"], ["Fox", 21, 89, "all v6.2, Marth v6.2"],
  ["Marth", 18, 21, "Marth v3, Fox v3.1, Falco v3, Falcon v1, Peach v1, Jigglypuff v3, Samus v1, Sheik v3, Yoshi v3, human v3"], ["Marth", 21, 89, "all v6.2, Fox v6.5"],
  ["Falco", 18, 21, "Falco v4, Fox v4, Marth v3, Falcon v1, Peach v1, Jigglypuff v1, Samus v1, Sheik v1, Yoshi v1, human v3"], ["Falco", 21, 89, "all v6.2"],
  ["Peach", 18, 21, "Fox v3, Marth v3, human v3"], ["Samus", 18, 21, "Marth v1, human v3"], ["Yoshi", 18, 21, "Yoshi v1, Fox v3, Marth v3, Falco v1, Falcon v1, Sheik v4, human v3"],
  ["Luigi", 18, 21, "Falcon v1, human v2"], ["Luigi", 21, 89, "all v6.2, Marth v6"], ["Sheik", 18, 21, "Fox v3, Marth v3, Falco v1, Falcon v1, Peach v1, Jigglypuff v1, Yoshi v1"], ["Sheik", 21, 89, "all v6.2"],
  ["Falcon", 21, 83, "Falcon v6.3, Fox v6.2, Marth v6.3"], ["Jigglypuff", 21, 89, "Fox v6.3"]].forEach(([who, delay, mb, l]) => l.split(", ").forEach((q, i) => {
    const [against, ver] = q.split(" "), human = against === "human";
    AIS.push(file({who, against: human ? "all" : against, delay, ver, mb, self: !human, like: 3 + i % 4, label: human ? who + " basic" : who + " vs " + against})); }));
["Fox vs Marth", "Marth vs Falco", "Marth basic", "Falco basic"].forEach(n => AIS.find(a => a.label === n).have = true);
// ---- the presets. AUTO ("*") is Phillip's own rule from his Twitch bot (slippi_ai/eval_lib.py build_matchup_table)
const LEVELS = ["Super GM", "GM", "Master", "Diamond", "Plat", "Gold", "Silver", "Bronze"].map(name => ({pre: "level", name, f: file({mb: 196, delay: 21, label: name})}));
const BASIC = {pre: "basic", name: "Basic"};
// Melee Unlocked's: own AIs against these, then Phillip's for the matchup, told to play like them, then one
// for anyone ("any", else Phillip's basic one). From MU 1.1.7's catalog.json
const PROS = [["Mang0", "Falco", "Fox Falco Marth Sheik Falcon any", 21], ["Zain", "Marth", "Fox Falco", 21], ["Cody", "Fox", "Fox Marth", 21], ["aMSa", "Yoshi", "Marth", 21],
  ["Wizzrobe", "Falcon", "Fox any", 83], ["RapMonster", "Luigi", "Fox any", 21], ["Jmook", "Sheik", "Fox Falco Marth any", 21]]
  .map(([name, who, l, mb]) => ({pre: "pro", name, who, own: Object.fromEntries(l.split(" ").map(k => [k, file({mb, delay: mb > 50 ? 21 : 18, label: name + (k === "any" ? " vs all" : " vs " + k)})]))}));
PROS[0].own.any.have = true;   // the one AI that comes with the game
const NOT18 = ["Bowser"];   // of the fighters here, the ones the levels don't play
// Auto's order: for the opponent; its ditto one; any that played itself; its basic one. One delay for a fighter: 18 frames, or 21 if it has no other
function auto(who, foe, here) {
  let l = AIS.filter(a => a.who === who && (!here || a.have)); const slow = !AIS.some(a => a.who === who && a.self && a.delay === 18 && a.against !== "all") && AIS.some(a => a.who === who && a.self && a.delay === 21);
  const same = l.filter(a => a.self && a.delay === (slow ? 21 : 18));
  return same.find(a => a.against === foe) || (slow && l.find(a => a.self && a.against === "all")) || same.find(a => a.against === who) || same[0] || l.find(a => !a.self) || (here ? l[0] : null) || null;
}
const basic = who => AIS.find(a => a.who === who && !a.self) || null;
// what a choice wants for this match, and what would play if it started now (null: Melee's CPU)
function wants(ai, who, foe) {
  if (ai === "*") return auto(who, foe);
  if (ai.pre === "level") return NOT18.includes(who) ? null : ai.f;
  if (ai.pre === "basic") return basic(who);
  if (ai.pre === "pro") return ai.who !== who ? null : ai.own[foe] || (ai.own.any ? null : AIS.find(a => a.who === who && a.self && a.delay === 18 && a.against === foe)) || ai.own.any || basic(who);
  return ai.who === who ? ai : null;
}
const now = (ai, who, foe) => { const w = wants(ai, who, foe); return !w || w.have ? w : ai.pre === "level" ? null : auto(who, foe, true); };
const foeOf = i => { const q = ports.find((q, n) => n !== i && q.kind !== 3); return q && q.who; };
const get = f => { if (f && !f.have && f.get < 0) { f.get = 0; f.fail = false; } };
const LIKE = ["Its default", "Player 1", "Player 2", "Player 3"];
// ports: kind 0 HMN, 1 CPU, 3 N/A; by: who plays a CPU: 0 Melee's, 1 Phillip, 2 20XX's; ai: "*" Auto, a preset, or an AI
const port = (kind, who) => ({kind, who, by: 0, ai: "*", like: 0, level: 3, door: kind === 3 ? 0 : 30, panel: 0, shown: 0, rest: 0, was: ""});
const ports = [port(0, "Fox"), Object.assign(port(1, "Marth"), {panel: 10}), port(3, "Falco"), port(3, "Peach")];
const show = {later: false, offline: false};
// the server's list: when it was fetched, and a check under way (ticks left)
const server = {date: "2026-12-21", check: 0, failed: false};
const hand = {port: 1, spot: 2, x: 0, y: 0, hold: false};
// the window: page 0 the CPU's type, 1 Phillip's rows, 2 the presets, 3 the server's AIs, 4 yours. from/to and k: it eases from one page's size
// to the next over 9 frames. draft: what Phillip's page holds until OK
const win = {on: false, u: 0, p: 0, page: 0, sel: 0, k: 9, from: null, to: null, top: 0, first: 0, draft: null, press: [99, 99], pickAt: 1};
const PW = 156, MID = 355, MORE = 212, ROWS = 6, COVER = [.157, .157, .165];

const any = () => AIS.some(a => a.have);
const cx = i => 109 + 140.4 * i;
const options = () => show.later ? 3 : 2;
function box(page) {   // centred on the port's door
  const h = page === 0 ? 26 + options() * 25 : page === 1 ? 158 : 34 + ROWS * 25;
  // the list stays over the port; its window goes on for MORE beside it, to the side with room, for what an AI is
  const more = page >= 2 ? MORE : 0, right = win.p < 2;
  return [cx(win.p) - PW / 2 - (right ? 0 : more), MID - h / 2, cx(win.p) + PW / 2 + (right ? more : 0), MID + h / 2];
}
// the lists, the port's fighter first. The last row stays at the bottom while the others scroll
const mineFirst = l => l.slice().sort((a, b) => (b.who === ports[win.p].who) - (a.who === ports[win.p].who));
const presets = () => { const who = ports[win.p].who; return ["*", ...PROS.filter(a => a.who === who), ...LEVELS, BASIC, ...PROS.filter(a => a.who !== who)]; };
const list = () => win.page === 2 ? [...presets(), "one"] : win.page === 3 ? [...win.shop, "refresh"] : [...mineFirst(AIS.filter(a => a.have)), "more"];
const aiName = a => ({"*": "Auto", one: "Pick one AI", more: "Download more", refresh: "Refresh list"})[a] || a.name || a.label;
const becomes = (ai, who) => ai.who || who;   // the fighter the port has with this choice

// ---- the character select
const menus = {};
// the hand, its P1 kept in port 1's red whichever way it is held (the colour is in its textures' animation)
let red = null;
const redHand = () => red = red || KIT.scenes.css.models.hand.map(j => Object.assign({}, j, {d: j.d.map(d => Object.assign({}, d, {tex: d.tex.map(t => t.an ? Object.assign({}, t, {an: Object.assign({}, t.an, {tr: t.an.tr.map(q => q.t < 12 ? q : Object.assign({}, q, {k: [[0, 1, HSD.ev(q.k, 0), 0]]}))})}) : t)}))}));
// the select's menu with "Phillip" in place of "CPU Level" on the doors in mask, and no words or slider for 20XX's
function menu(mask) {
  return menus[mask] = menus[mask] || KIT.scenes.css.models.menu.map((j, n) => {
    const i = (n - 0x3e) / 6; if (!Number.isInteger(i) || i < 0 || i > 3 || !(mask >> i & 1)) return j;
    return Object.assign({}, j, {d: j.d.map((d, k) => k !== 1 ? d : Object.assign({}, d, {tex: d.tex.map(t => { const o = Object.assign({}, t, {im: KIT.pictures.phillip, an: null}); delete o.tb; delete o.nt; return o; })}))});
  });
}
function select() {
  const css = KIT.scenes.css; HSD.scene(css); HSD.setFog(false);
  HSD.draw(css.models.back, {f: KIT.t % 201});
  const jf = {2: 20}, df = {}, jt = {}, hide = new Set([0x38, 0x39, 0x3a, 0x3b, 0x56]), hd = new Set(); let mask = 0;
  ports.forEach((p, i) => {
    const open = p.kind !== 3, col = p.kind === 0 ? [2, 0, 8, 1][i] : 7, pic = F[p.who][0], s = 0x3d + 6 * i;
    jf[[0x85, 0x8d, 0x95, 0x9d][i]] = p.door; jf[[0xa6, 0xa8, 0xaa, 0xac][i]] = p.kind === 0 ? 1 : p.kind === 1 ? 0 : 2;
    jf[0x29 + i] = col; df[(0x2e + i) + ",0"] = df[(0x2e + i) + ",1"] = col; jf[0x33 + i] = jf[0x2e + i] = pic;
    if (!open && (p.door === 0 || p.door >= 69)) { hide.add(0x33 + i); hide.add(0x2e + i); }
    if (p.panel <= 0) hide.add(s);
    jf[s] = 40 + p.panel;
    if (p.shown === 0) { jf[s + 4] = 40 + p.panel; jt[s + 4] = [1.25 * (p.level - 1), null, null]; hide.add(s + 3); }
    else { hide.add(s + 3); hide.add(s + 4); [2, 3, 4, 5].forEach(k => hd.add((s + 1) + "," + k)); if (p.shown === 1) mask |= 1 << i; else hd.add((s + 1) + ",1"); }
  });
  // the knob's number is its texture frame, its fading in the panel's
  const m = menu(mask), knob = {}; ports.forEach((p, i) => { if (p.shown === 0) { const j = 0x41 + 6 * i; m[j].d.forEach((d, k) => df[j + "," + k] = 40 + p.panel); knob[j] = p.level; } });
  Object.assign(jf, knob);
  HSD.draw(m, {f: 0, jf, df, jt, hide, hd});
  ports.forEach((p, i) => {   // the coins: a port's number and colour; a CPU's CP in grey
    if (p.kind === 3) return; const [, x, y] = F[p.who], same = ports.filter((q, n) => n < i && q.kind !== 3 && q.who === p.who).length;
    HSD.draw(css.models.token, {f: p.kind === 1 ? 16 : i * 4, df: {"3,0": p.kind === 1 ? 160 : i * 40, "3,1": p.kind === 1 ? 160 : i * 40}, t: [(x - 320) / 9.117 + same * 1.6, (240 - y) / 8.327 - same, 1]});
  });
  HSD.draw(redHand(), {f: hand.hold ? 1 : 0, t: [(hand.x - 35 - 320) / 9.117, (240 - hand.y + 5) / 8.327, 2]});
  HSD.scene(KIT.camera); HSD.setFog(false);
  ports.forEach((p, i) => {
    if (p.kind === 3) return;
    KIT.text(i === 0 && p.kind === 0 ? "Ann" : i === 1 && p.kind === 0 ? "Bob" : p.who, 62 + i * 140.4, 403, {w: 94, align: 1, size: [.6, .62]});
    if (p.shown && p.panel > 5) {   // which AI, under the panel's word
      const a = (p.panel - 5) / 5, w = p.shown === 1 && wants(p.ai, p.who, foeOf(i)), busy = w && w.get >= 0, none = p.shown === 1 && !busy && (!w || w.fail) && !now(p.ai, p.who, foeOf(i));
      const s = p.shown === 2 ? "20XX" : busy ? aiName(p.ai) + "  " + Math.floor(w.get * 100) + "/100" : none ? "No AI: Level " + p.level + " CPU" : aiName(p.ai), c = none ? RED : busy ? C.green : p.shown === 2 ? C.white : C.gold;
      KIT.text(s, 57 + i * 140.4, 380 + (10 - p.panel) * 3, {w: 108, align: p.shown === 2 ? 1 : 0, size: [.44, .48], col: [c[0], c[1], c[2], a]});
    }
  });
}

// ---- the window
function arrows(x0, x1, y) {
  const on = i => win.press[i] >= 5 && KIT.t % 30 < 20 ? 1 : 0;
  HSD.draw(KIT.scenes.tour1.models[3], {f: 0, t: [0, 0, .3], jt: {1: [wx(x0), wy(y), 0], 2: [wx(x1), wy(y), 0]}, jf: {1: on(0), 2: on(1)}});
}
function inside(b) {
  const [x, y] = b, p = ports[win.p], rx = x + 6, rw = PW - 12, mid = x + PW / 2;
  const row = (s, ry, at, col) => { KIT.plate(rx, ry, rw, at, {scale: .66}); KIT.text(s, rx + 15, ry, {w: rw - 42, size: [.48, .52], col: col || (at ? C.white : SOFT)}); };
  const line = (s, col) => KIT.text(s, x + 8, b[3] - 11, {w: PW - 16, align: 1, size: [.38, .42], col: col || SOFT});
  if (win.page === 0) ["Melee CPU", "Phillip", "20XX CPU"].slice(0, options()).forEach((s, i) => row(s, y + 36.5 + i * 24.5, win.sel === i));
  else if (win.page === 1) {
    const d = win.draft;
    [["AI", aiName(d.ai)], ["Plays like", d.ai.pre === "pro" ? d.ai.name : LIKE[d.like]]].forEach(([s, v], i) => {
      const ry = y + 51 + i * 42, at = win.sel === i;
      KIT.text(s, rx + 6, ry - 19, {size: [.38, .42], col: at ? C.white : SOFT});
      KIT.plate(rx, ry, rw, at, {scale: .66, value: [22, rw - 34]});
      KIT.text(v, rx + 26, ry, {w: rw - 64, align: 1, size: [.44, .5], col: at ? C.white : SOFT});
      if (at && !(i === 1 && d.ai.pre === "pro")) arrows(rx + 15, rx + rw - 28, ry);
    });
    row("OK", y + 123, win.sel === 2);
    const who = becomes(d.ai, p.who), w = wants(d.ai, who, foeOf(win.p)), mb = w && !w.have ? w.mb + " MB" : "";
    if (!w) line("No AI plays " + who, RED); else if (who !== p.who) line("Changes to " + who, C.gold); else if (mb) line(w.get >= 0 ? "Downloading " + mb : "Downloads " + mb, C.gold);
  } else {
    const l = list(), X = cx(win.p) - PW / 2, R = X + PW, n = l.length - 1, S = ROWS - 1;   // the list's own column, over the port
    const put = (a, i, at) => { const ry = y + 40 + i * 25; KIT.plate(X + 6, ry, PW - 14, at, {scale: .66});
      KIT.text(aiName(a), X + 21, ry, {w: PW - 56, size: [.48, .52], col: win.draft.ai === a ? C.gold : typeof a === "string" || a.pre || a.have ? C.white : [.66, .66, .7, 1]}); };
    for (let i = 0; i < S && win.top + i < n; i++) put(l[win.top + i], i, win.sel === win.top + i);
    KIT.rect(X + 10, y + 40 + S * 25 - 13, R - 12, y + 40 + S * 25 - 12, INK); put(l[n], S + .06, win.sel === n);
    if (n > S) { const t = y + 29, h = S * 25 - 3, a = h * S / n, o = h * win.top / n; KIT.rect(R - 5, t, R - 3, t + h, [.25, .25, .28, 1]); KIT.rect(R - 5, t + o, R - 3, t + o + a, SOFT); }
    details(l[win.sel], win.p < 2 ? R + 6 : b[0] + 10, y + 24, b[3], MORE - 16);
  }
}
// ---- what the AI under the ring is, w wide from x, from y0 to y1
const icon = (who, x, y) => { const t = KIT.character("s", F[who][0], 0); if (t >= 0) KIT.picture(t, x, y - 10, x + 20, y + 10, {z: .2}); };
function bar(a, x, m, w) { const x1 = x + w - 36; KIT.rect(x, m - 4, x1, m + 4, INK, {z: .3}); KIT.rect(x + 1, m - 3, x1 - 1, m + 3, [.05, .05, .07, 1], {z: .3}); KIT.rect(x + 1, m - 3, x + 1 + (x1 - x - 2) * a.get, m + 3, C.green, {z: .3}); KIT.text(Math.floor(a.get * 100) + "/100", x1 + 4, m, {w: 32, align: 2, size: [.36, .42]}); }
function details(a, x, y0, y1, w0) {
  const w = w0, S = [.42, .46], say = (t, y, col) => KIT.text(t, x, y, {w, size: S, col: col || C.white}), rule = y => KIT.rect(x, y, x + w, y + 1, INK);
  const head = (t, who, foe) => { let q = x; [who, foe].forEach(f => { if (f && F[f]) { icon(f, q, y0 + 15); q += 23; } }); KIT.text(t, q + 3, y0 + 15, {w: x + w - q - 3, size: [.52, .56]}); rule(y0 + 28); };
  const facts = rows => rows.forEach(([k, v, col], i) => { const y = y0 + 40 + i * 15.6; KIT.text(k, x, y, {w: 82, size: [.4, .44], col: SOFT}); KIT.text(v, x + 88, y, {w: w - 88, size: [.4, .44], col: col || C.white}); });
  if (a === "*" || a.pre) {
    const who = becomes(a, ports[win.p].who), foe = foeOf(win.p), w = wants(a, who, foe), n = now(a, who, foe);
    if (a.pre === "pro") head(a.name, a.who); else head(aiName(a));
    const text = a === "*" ? ["Phillip's strongest AI for", "each match. It changes with", "who is being fought."] : a.pre === "level" ? ["One AI for every opponent,", "as strong as a " + a.name + " player.", "Plays 18 fighters."]
      : a.pre === "basic" ? ["Learned from human matches", "only. Much weaker than Auto."] : [a.who + " played like " + a.name + ",", "with AIs from Melee", "Unlocked and Phillip."];
    text.forEach((t, i) => say(t, y0 + 39 + i * 15)); rule(y0 + 80);
    say(foe ? who + " against " + foe + ":" : who + ":", y0 + 91, SOFT);
    if (!w) say("No AI plays " + who, y0 + 106, RED);
    else { say(w.label + (w.ver ? ", " + w.ver : ""), y0 + 106, C.gold);
      if (w.get >= 0) bar(w, x, y0 + 121, w0); else if (w.fail) say("Download failed", y0 + 121, RED); else say(w.have ? "Downloaded" : "Downloads by itself, " + w.mb + " MB", y0 + 121, SOFT); }
    rule(y1 - 25);
    say(win.draft.ai === a ? "Chosen" : w && a.who && a.who !== ports[win.p].who ? "A - Use it: port becomes " + a.who : w ? "A - Use it" : "", y1 - 13, C.gold);
    return;
  }
  if (a === "one") {
    head("Pick one AI"); ["The same AI every match,", "whoever is being fought."].forEach((t, i) => say(t, y0 + 41 + i * 16));
    say(AIS.filter(q => q.have).length + " downloaded, " + AIS.length + " on the server", y0 + 82, SOFT); rule(y1 - 25); say("A - Show them", y1 - 13, C.gold); return;
  }
  if (a === "more" || a === "refresh") {
    const left = AIS.filter(q => !q.have).length, own = AIS.filter(q => !q.have && q.who === ports[win.p].who).length;
    head(aiName(a));
    if (server.check) say("Checking the server...", y0 + 42);
    else if (server.failed) { say("Couldn't reach the server.", y0 + 42, RED); say("This is the last list it sent.", y0 + 58); }
    else { say(left ? left + " more on Phillip's server," : "You have every AI there is.", y0 + 42); if (left) say(own ? own + " of them for " + ports[win.p].who + "." : "none of them for " + ports[win.p].who + ".", y0 + 58); }
    say("List from " + server.date, y0 + 82, SOFT); rule(y1 - 25);
    if (!server.check) say(a === "more" ? "A - Show them" : "A - Check for new ones", y1 - 13, C.gold);
    return;
  }
  head(a.label, a.who, a.against);
  facts([["Plays", a.who], ["Against", a.against === "all" ? "Anyone" : a.against], ["Learned from", a.self ? "Playing itself" : "Human matches"], ["Can play like", a.have ? a.like + " players" : "Known once here"],
    ["Delay", a.delay + " frames"], ["Version", a.ver + ", " + a.mb + " MB"]]);
  rule(y1 - 25);
  if (a.get >= 0) bar(a, x, y1 - 13, w);
  else if (a.fail) say("Download failed. A - Try again", y1 - 13, RED);
  else if (!a.have) say("A - Download", y1 - 13, C.gold);
  else if (win.draft.ai === a) say("Chosen", y1 - 13, C.gold);
  else if (a.who !== ports[win.p].who) say("A - Use it: port becomes " + a.who, y1 - 13, C.gold);
  else say("A - Use it", y1 - 13, C.gold);
}
const titles = () => ["CPU TYPE", "PHILLIP", "PRESETS", "DOWNLOAD AIS", "YOUR PHILLIP AIS"][win.page];

function turn(page, sel) { win.oldTitle = titles(); win.old = {page: win.page, sel: win.sel, top: win.top}; win.from = box(win.page); win.page = page; win.to = box(page); win.k = -5; win.sel = sel; }
function listAt() { const l = list(); win.sel = Math.max(0, l.indexOf(win.draft.ai)); win.top = 0; follow(); }
function follow() { const n = list().length - 1, S = ROWS - 1; if (win.sel < n) win.top = Math.max(0, Math.min(n - S, Math.max(win.sel - S + 1, Math.min(win.top, win.sel)))); }
// the server's list as it is on opening it: one that finishes downloading keeps its row
function shop() { turn(3, 0); win.shop = mineFirst(AIS.filter(a => !a.have)); win.top = 0; }
const draft = () => win.draft = {ai: ports[win.p].ai, like: ports[win.p].like};
function open(i, page) {
  win.on = true; win.p = i; win.page = page; win.first = page; win.k = 9; win.to = box(page); draft();
  win.sel = page === 0 ? Math.min(ports[i].by, options() - 1) : 0;
}
function done(by) {
  const p = ports[win.p]; p.by = by;
  if (by === 1) { p.ai = win.draft.ai; p.like = win.draft.like; p.who = becomes(p.ai, p.who); p.rest = 60; p.was = key(win.p); const w = wants(p.ai, p.who, foeOf(win.p)); if (w) w.fail = false; }
  win.on = false;
}
const key = i => ports[i].who + foeOf(i) + aiName(ports[i].ai);
function phillip() { turn(1, 2); }

// ---- the hand: 0 a port's tab, 1 a CPU's level slider, 2 a CPU's name tag
const target = () => hand.spot === 2 ? [cx(hand.port) + 4, 402] : hand.spot ? [cx(hand.port) - 42 + 11.4 * (ports[hand.port].level - 1), 381] : [cx(hand.port) - 36, 266];
function onSelect(b) {
  const p = ports[hand.port];
  if (hand.hold) { if (b === "left") p.level = Math.max(1, p.level - 1); else if (b === "right") p.level = Math.min(9, p.level + 1); else if (b === "a" || b === "b") hand.hold = false; return; }
  if (b === "left" || b === "right") { hand.port = (hand.port + (b === "right" ? 1 : 3)) % 4; const q = ports[hand.port]; if (q.kind !== 1) hand.spot = 0; else if (hand.spot === 1 && q.by !== 0) hand.spot = 2; }
  else if (b === "down") { if (p.kind === 1) hand.spot = hand.spot || p.by !== 0 ? 2 : 1; }
  else if (b === "up") hand.spot = hand.spot === 2 && p.by === 0 ? 1 : 0;
  else if (b === "x") fighter();
  else if (b === "a") {
    if (hand.spot === 1) { hand.hold = true; return; }
    if (hand.spot === 2) { open(hand.port, 0); return; }
    if (p.kind === 0) p.kind = 1;   // HMN, CPU, N/A, HMN: the game's own order
    else if (p.kind === 1) { p.kind = 3; p.door = 40; }
    else { p.kind = 0; p.door = 0; }
  }
}
function fighter() { if (win.on || win.u) return; const p = ports[hand.port], n = Object.keys(F); p.who = n[(n.indexOf(p.who) + 1) % n.length]; if (p.ai.who && p.ai.who !== p.who) p.ai = "*"; }

{ const t = target(); hand.x = t[0]; hand.y = t[1]; }
return {
  ports, win, hand, AIS, LEVELS, PROS, show, fighter, wants, now, foeOf,
  tick() {
    win.u = Math.max(0, Math.min(15, win.u + (win.on ? 1 : -1))); if (win.k < 15) win.k++; win.press[0]++; win.press[1]++;
    const t = target(); hand.x += (t[0] - hand.x) * .3; hand.y += (t[1] - hand.y) * .3;
    [...AIS, ...LEVELS.map(l => l.f), ...PROS.flatMap(q => Object.values(q.own))].forEach(a => { if (a.get >= 0 && show.offline) { a.get = -1; a.fail = true; } if (a.get >= 0) { a.get += 21 / a.mb / 240; if (a.get >= 1) { a.get = -1; a.have = true; } } });
    if (server.check && --server.check === 0) { server.failed = show.offline; if (!show.offline) server.date = "2026-12-21"; }
    // a preset gets the AI it wants by itself, once the fighters have stayed the same for a second
    ports.forEach((p, i) => {
      if (p.kind !== 1 || p.by !== 1 || win.on) return;
      if (key(i) !== p.was) { p.was = key(i); p.rest = 0; } if (p.rest < 60) p.rest++; else { const w = wants(p.ai, p.who, foeOf(i)); if (w && !w.fail) get(w); }
    });
    ports.forEach((p, i) => {
      if (p.kind === 3) { if (p.door >= 40 && p.door < 70) p.door++; if (p.door === 70) p.door = 0; } else if (p.door < 30) p.door++;
      const want = p.kind === 1 && p.shown === p.by;   // another answer: the panel closes, then opens as the new one
      p.panel = Math.max(0, Math.min(10, p.panel + (want ? 1 : -1))); if (p.panel === 0) p.shown = p.by;
    });
  },
  press(b) {
    if (!win.on) { if (win.u === 0) onSelect(b); return; }
    if (win.u < 12 || win.k < 9) return;
    const step = b === "down" ? 1 : b === "up" ? -1 : 0;
    if (win.page === 0) {
      if (step) win.sel = (win.sel + step + options()) % options();
      else if (b === "a" || b === "start") { if (win.sel === 1) phillip(); else done(win.sel); }
      else if (b === "b") win.on = false;
    } else if (win.page === 1) {
      const d = win.draft, mine = [...presets(), ...(typeof d.ai === "object" && !d.ai.pre ? [d.ai] : [])], lr = b === "right" ? 1 : b === "left" ? -1 : 0;
      if (step) win.sel = (win.sel + step + 3) % 3;
      else if (lr && win.sel < 2) { win.press[lr > 0 ? 1 : 0] = 0; if (win.sel === 0) d.ai = mine[(mine.indexOf(d.ai) + lr + mine.length) % mine.length]; else if (d.ai.pre !== "pro") d.like = (d.like + lr + LIKE.length) % LIKE.length; }
      else if (b === "start" || (b === "a" && win.sel === 2)) done(1);
      else if (b === "a" && win.sel === 0) { turn(2, 0); listAt(); }
      else if (b === "a") win.sel = 2;
      else if (b === "b") { if (win.first === 0) turn(0, 1); else win.on = false; }
    } else {
      const l = list(), a = l[win.sel];
      const lr = b === "right" ? ROWS - 1 : b === "left" ? 1 - ROWS : 0;
      if (step) { win.sel = (win.sel + step + l.length) % l.length; follow(); }
      else if (lr) { win.sel = Math.max(0, Math.min(l.length - 1, win.sel + lr)); follow(); }   // a page at a time
      else if (b === "a") {
        if (a === "one") { turn(4, 0); listAt(); }
        else if (a === "more") shop();
        else if (a === "refresh") { if (!server.check) { server.check = 60; server.failed = false; } }
        else if (a === "*" || a.pre || a.have) { win.draft.ai = a; turn(1, 2); }
        else get(a);
      } else if (b === "b") {
        const up = win.page === 3 ? 4 : win.page === 4 ? 2 : 1;   // back to the page it came from, on its last row
        if (up === 1) turn(1, 0); else { turn(up, 0); win.top = 0; win.sel = list().length - 1; follow(); win.top = Math.max(0, list().length - ROWS); }
      }
    }
  },
  draw() {
    select(); if (win.u <= 0) return;
    // everything but the port it is about goes dark
    const l = cx(win.p) - 73, r = cx(win.p) + 69, dim = [0, 0, 0, .66 * clamp(win.u / 9)];
    [[0, 0, 640, 256], [0, 256, l, 452], [r, 256, 640, 452], [0, 452, 640, 480]].forEach(q => KIT.rect(...q, dim));
    HSD.scene(KIT.camera);
    const e = ease(win.k / 9), b = win.k < 9 && win.from ? win.from.map((v, i) => mix(v, win.to[i], e)) : win.to;   // (e is 0 while the old contents go)
    { const h = (b[3] - b[1]) / 2 * Math.min(1, win.u / 9), m = (b[1] + b[3]) / 2; if (h > 4) KIT.rect(b[0] + 3, m - h + 3, b[2] - 3, m + h - 3, [.04, .04, .05, clamp(win.u / 9)]); }   // the fighters' icons don't show through it
    if (KIT.window(...b, win.k < 0 ? win.oldTitle : win.k < 9 ? "" : titles(), win.u, win.k < 9 || win.page < 2 ? "" : win.page === 2 ? "" : win.page === 4 ? AIS.filter(a => a.have).length + " downloaded" : AIS.length + " on the server")) {
      if (win.k >= 9) inside(b); else if (win.k < 0) { const cur = {page: win.page, sel: win.sel, top: win.top}; Object.assign(win, win.old); inside(b); Object.assign(win, cur); }
      const c = Math.max(1 - ease((win.u - 9) / 6), win.k < 0 ? (win.k + 5) / 5 : win.k < 9 ? 1 : win.from ? 1 - ease((win.k - 9) / 6) : 0);   // its contents ease in once it has its size
      if (c > 0) KIT.rect(b[0] + 3, b[1] + 3, b[2] - 3, b[3] - 3, COVER.concat(c), {z: .5});
    }
  },
};
})();
