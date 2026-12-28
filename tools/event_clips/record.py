#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Records the takes (takes.py) in the real events, with a game library that has recorder.patch, and packs them (README.md).

    record.py <run folder> <iso> <work folder> <clips folder> [take...]

<run folder> has melee_port.exe and the recorder's melee_game.dll. Each take: the menu is walked to its event by script, the
random seed is set as the fight starts, takes.py's controller plays port 1 frame by frame, and Slippi's events go to
<work folder>/<take>.raw. The same take gives the same recording, so one can be changed and made again.
"""
import os, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
from pack import events, pack
from takes import TAKES

BUTTONS = dict(A=0x100, B=0x200, X=0x400, Y=0x800, Z=0x10, R=0x20, L=0x40, S=0x1000, DL=1, DR=2, DD=4, DU=8)
STICKS = ("sx", "sy", "cx", "cy")
OPEN = "100:B 200:DU 250:A 330:DU 380:A "   # to the event menu
# event: the way to it, how many are fought (fighter:CPU:stage, the character select's order; -1 the event's own), and for the
# Characters tab the row and fighter
EVENTS = {
    "lab": ("434:A 478:sy=100~17 508:A 530:START 620:START", "2:9:32", "", 830),
    "wavedash": ("420:R 446:A 490:sy=100~17 520:A 542:START 632:START", "2:-1:32", "", 830),
    "ledgedash": ("420:R 432:DD 454:A 498:sy=100~17 528:A 550:START 640:START", "2:-1:32", "", 830),
    "lcancel": ("420:R 432:DD 440:DD 462:A 506:sy=100~17 536:A 558:START 648:START", "2:-1:32", "", 830),
    "floatcancel": ("440:A 530:START 620:START", "12:9:-1", "0:12", 800),
    "sweet_fox": ("440:A 530:START 620:START", "2:9:32", "0:02", 800),
    "sweet_falco": ("440:A 530:START 620:START", "20:9:32", "0:19", 800),
    "laser_fox": ("440:A 530:START 620:START", "2:-1:31", "1:02", 800),
    "laser_falco": ("440:A 530:START 620:START", "20:-1:31", "1:19", 800),
    "combo": ("420:R 432:R 458:A 502:sy=100~17 532:A 554:START 644:START", "2:9:32", "", 830),
    "techchase": ("420:R 432:R 444:DD 466:A 510:sy=100~17 540:A 562:START 652:START", "2:20:32", "", 830),
    "edgeguard": ("420:R 432:R 444:DD 452:DD 474:A 518:sy=100~17 548:A 570:START 660:START", "2:20:32", "", 830),
    "onshield": ("420:R 432:R 444:DD 452:DD 460:DD 482:A 526:sy=100~17 556:A 578:START 668:START", "2:9:-1", "", 830),
    "powershield": ("420:R 432:R 444:R 470:A 514:sy=100~17 544:A 566:START 656:START", "2:20:-1", "", 830),
    "reversal": ("420:R 432:R 444:R 456:DD 478:A 522:sy=100~17 552:A 574:START 664:START", "2:9:32", "", 830),
    "shielddrop": ("420:R 432:R 444:R 456:DD 464:DD 486:A 530:sy=100~17 560:A 582:START 672:START", "2:9:31", "", 830),
    "grabmash": ("420:R 432:R 444:R 456:DD 464:DD 472:DD 494:A 538:sy=100~17 568:A 590:START 680:START", "2:9:-1", "", 830),
    "sdi": ("420:R 432:R 444:R 456:DD 464:DD 472:DD 480:DD 502:A 546:sy=100~17 576:A 598:START 688:START", "9:2:-1", "", 830),
    "waveshine": ("440:A 530:START 620:START", "12:2:-1", "3:02", 800),
    "slideoff": ("420:R 432:R 444:R 456:DD 464:DD 472:DD 480:DD 488:DD 510:A 554:sy=100~17 584:A 606:START 696:START", "2:9:-1", "", 830),
    "amsah": ("420:R 432:R 444:R 456:DD 464:DD 472:DD 480:DD 488:DD 496:DD 518:A 562:sy=100~17 592:A 614:START 704:START", "2:9:32", "", 830),
    "ledgetech": ("420:R 432:R 444:R 456:DD 464:DD 472:DD 480:DD 488:DD 496:DD 504:DD 526:A 570:sy=100~17 600:A 622:START 712:START", "2:20:3", "", 830),
    "counter": ("440:A 530:START 620:START", "2:9:32", "0:09", 800),
    "sheik": ("440:A 530:START 620:START", "2:19:-1", "0:25", 800),
    "dthrow": ("440:A 530:START 620:START", "12:0:-1", "0:00", 800),
    "eggs": ("420:L 446:A 490:sy=100~17 520:A 542:START 632:START", "2:-1:32", "", 830),
    "slalom": ("420:L 432:DD 454:A 498:sy=100~17 528:A 550:START 640:START", "2:-1:-1", "", 830),
    "shined_fox": ("440:A 530:START 620:START", "2:-1:-1", "2:02", 800),
    "shined_falco": ("440:A 530:START 620:START", "20:-1:-1", "2:19", 800),
    "reaction": ("420:L 432:DD 440:DD 462:A 506:sy=100~17 536:A 558:START 648:START", "2:2:-1", "", 830),
    "underfire": ("420:L 432:DD 440:DD 448:DD 470:A 514:sy=100~17 544:A 566:START 656:START", "2:-1:-1", "", 830),
}


def setup(event):
    way, fight, chars, frames = EVENTS[event]
    script = []
    for step in (OPEN + way).split():
        at, press = step.split(":")
        press, hold = press.split("~") if "~" in press else (press, 3)
        script += ["%s %s" % (at, press), str(int(at) + int(hold))]
    return "\n".join(script) + "\n", fight, chars, frames


def pads(lines):   # the recorder's: frame port buttons sx sy cx cy l r, or @ frame port x y facing
    out = ["-200 0 0 0 0 0 0 0 0"]   # nothing held until the take's first line
    for line in lines:
        if line[0] == "@":
            out.append(line)
            continue
        at, *words = line.split()
        held, v = 0, [0] * 6
        for w in words:
            if "=" in w:
                k, x = w.split("=")
                v[STICKS.index(k)] = int(x)
            else:
                held |= BUTTONS[w]
                if w in "LR":
                    v["LR".index(w) + 4] = 255
        out.append("%s 0 %x %s" % (at, held, " ".join(map(str, v))))
    return "\n".join(out) + "\n"


def record(name, run, iso, work):
    t = TAKES[name]
    script, fight, chars, before = setup(t["event"])
    d = os.path.join(work, name)
    os.makedirs(d + "/card", exist_ok=True)
    open(d + ".script", "w").write(script)
    open(d + ".pads", "w").write(pads(t["pads"]))
    env = dict(os.environ, EVREC_PADS=d + ".pads", EVREC_OUT=d + ".raw", EVREC_FIGHT=fight, EVREC_SEED=str(t["seed"]))
    env.pop("EVREC_EVENT", None)
    if chars:
        env["EVREC_EVENT"] = chars
    r = subprocess.run([os.path.join(run, "melee_port.exe"), "--iso", iso, "--settings-path", d + ".ini", "--log-file", d + ".log",
        "--user-dir", d, "--card-dir", d + "/card", "--shader-cache", os.path.join(work, "shaders"), "--engine", "native", "--hidden", "--fast",
        "--script", d + ".script", "--frames", str(before + 123 + t["frames"][1] + 70)], cwd=run, env=env, capture_output=True, timeout=170)
    return d + ".raw" if r.returncode == 0 and os.path.exists(d + ".raw") else None


def main():
    run, iso, work, clips = map(os.path.abspath, sys.argv[1:5])
    os.makedirs(work, exist_ok=True)
    names = sys.argv[5:] or list(TAKES)

    def one(name):
        raw = record(name, run, iso, work)
        # it has to have played to the take's last frame
        if raw is None or not any(c == 0x3C and int.from_bytes(p[:4], "big", signed=True) >= TAKES[name]["frames"][1] for c, p in events(open(raw, "rb").read())):
            return "%s: not recorded, see %s.log" % (name, name)
        clip = pack(open(raw, "rb").read(), *TAKES[name]["frames"], *TAKES[name]["view"])
        open(os.path.join(clips, name + ".clip"), "wb").write(clip)
        return "%s: %d bytes" % (name, len(clip))
    with ThreadPoolExecutor(4) as e:
        for line in e.map(one, names):
            print(line, flush=True)


if __name__ == "__main__":
    main()
