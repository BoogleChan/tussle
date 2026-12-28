#!/usr/bin/env python3
"""Builds the logging player: melee_port_playback.exe, the game translated with Slippi's Playback code
set, which plays a replay frame for frame and (with --state-log) writes the game's state every frame.
The launcher's Y button starts it. Run by build_playback.bat (beside build.bat).

A playback build needs two addresses that only a run of the game can tell: where the game loads its
main code table, and where the Playback code installs the code list a replay carries. So:
  1. translate with the Playback code set and build (the long compile, once);
  2. play a replay headless just long enough for the game to report both addresses (and write the
     replay's code list, gecko_list.bin);
  3. translate again with that list baked in at its address, and build again (a short compile: only
     the functions the codes hook change).
The addresses are kept in build/playback_codes.txt; a later run starts from them.

A replay from another Slippi version carries a different code list. The player says so in its log
(playback.log, "WARNING ... will diverge"); building again with --replay <that replay> fixes it.
"""
import argparse
import os
import re
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]          # the repository
BUILD = ROOT / "build"
GEN = ROOT / "src" / "port" / "generated_playback"
SYS = ROOT / "src" / "port" / "slippi_sys_playback"
STATE = BUILD / "playback_codes.txt"
WORK = BUILD / "playback_bootstrap"
DEFAULT_GCT = 0x8065CC80   # where the normal build's table goes (melee_port.log); a guess for the first pass


def step(text):
    print("\n" + text, flush=True)


def run(cmd, **kw):
    print("> " + " ".join('"%s"' % c if " " in str(c) else str(c) for c in cmd), flush=True)
    r = subprocess.run([str(c) for c in cmd], **kw)
    if r.returncode != 0:
        sys.exit("failed (exit code %d)" % r.returncode)


def settings_value(key):
    ini = ROOT / "settings.ini"
    if ini.exists():
        for line in ini.read_text(encoding="utf-8", errors="replace").splitlines():
            if line.startswith(key + "="):
                return line[len(key) + 1:].strip()
    return ""


def slp_version(path):
    """The Slippi version a replay was made with (its game start event), or ''."""
    try:
        with open(path, "rb") as f:
            head = f.read(4096)
        i = head.index(b"raw[$U#l") + 12
        if head[i] != 0x35:
            return ""
        j = i + 1 + head[i + 1]
        return "%d.%d.%d" % tuple(head[j + 1:j + 4]) if head[j] == 0x36 else ""
    except (OSError, ValueError, IndexError):
        return ""


def pick_replay(given):
    if given:
        p = Path(given)
        if not p.is_file():
            sys.exit("no replay at %s" % p)
        return p
    folder = settings_value("replay_dir") or "replays"
    folder = Path(folder) if Path(folder).is_absolute() else ROOT / folder
    replays = [p for p in folder.glob("*.slp") if p.stat().st_size > 100000]
    if not replays:
        sys.exit("No replay found in %s to learn the code addresses from: pass one with --replay <file.slp>." % folder)
    return max(replays, key=lambda p: p.stat().st_mtime)


def load_state():
    out = {}
    if STATE.exists():
        for line in STATE.read_text().splitlines():
            if "=" in line:
                k, v = line.split("=", 1)
                out[k.strip()] = v.strip()
    return out


def translate(dol, gct_base, extra=None, extra_base=0):
    cmd = [sys.executable, ROOT / "tools" / "recomp" / "recomp.py", "--dol", dol, "--sys-dir", SYS, "--out", GEN,
           "--gct-base", "0x%08X" % gct_base]
    if extra:
        cmd += ["--extra-gct", extra, "--extra-gct-base", "0x%08X" % extra_base]
    run(cmd)


def configure_and_build(cmake, generator, base, size, targets, log):
    run([cmake, "-S", ROOT / "src", "-B", BUILD, "-G", generator, "-A", "x64",
         "-DMELEE_PLAYBACK_GCT_BASE=0x%08X" % base, "-DMELEE_PLAYBACK_GCT_SIZE=%d" % size])
    cmd = [cmake, "--build", BUILD, "--config", "Release", "--parallel", "--target"] + list(targets) + ["--", "/nologo", "/flp:logfile=%s;verbosity=normal;encoding=utf-8" % log]
    run(cmd)


def learn_addresses(exe, iso, replay, timeout):
    """Plays the replay headless until the game has said where both code lists go."""
    WORK.mkdir(parents=True, exist_ok=True)
    log = WORK / "bootstrap.log"
    listing = WORK / "gecko_list.bin"
    for p in (log, listing):
        if p.exists():
            p.unlink()
    env = dict(os.environ, MELEE_NO_GC_ADAPTER="1")
    cmd = [exe, "--replay", replay, "--headless", "--replay-dir", WORK, "--log-file", log, "--iso", iso]
    print("> " + " ".join(str(c) for c in cmd), flush=True)
    proc = subprocess.Popen([str(c) for c in cmd], cwd=str(ROOT), env=env)
    gct = extra = size = None
    start = time.time()
    try:
        while time.time() - start < timeout:
            time.sleep(1)
            text = log.read_text(encoding="utf-8", errors="replace") if log.exists() else ""
            m = re.search(r"game loads the GCT \(\d+ bytes\) at ([0-9A-Fa-f]{8})", text)
            if m:
                gct = int(m.group(1), 16)
            m = re.search(r"game placed the replay code list at ([0-9A-Fa-f]{8}) \((\d+) bytes\)", text)
            if m:
                extra, size = int(m.group(1), 16), int(m.group(2))
            if gct and extra and listing.exists():
                break
            if proc.poll() is not None:
                break
    finally:
        if proc.poll() is None:
            proc.kill()
            proc.wait()
    if not (gct and extra and listing.exists()):
        sys.exit("The game did not report its code addresses within %d s; see %s." % (timeout, log))
    return gct, extra, listing


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--cmake", required=True)
    ap.add_argument("--generator", required=True)
    ap.add_argument("--iso", required=True)
    ap.add_argument("--replay", help="the replay whose Slippi version the player is built for (default: the newest one)")
    ap.add_argument("--timeout", type=int, default=240)
    args = ap.parse_args()

    dol = BUILD / "main.dol"
    if not dol.exists():
        step("Extracting main.dol from the ISO")
        dol.parent.mkdir(parents=True, exist_ok=True)
        run([sys.executable, ROOT / "tools" / "extract_dol.py", args.iso, dol])
    replay = pick_replay(args.replay)
    version = slp_version(replay)
    print("Learning the code addresses from %s (Slippi %s)" % (replay, version or "unknown"))
    log = ROOT / "build_playback.log"
    exe = BUILD / "port" / "Release" / "melee_port_playback.exe"
    state = load_state()
    gct = int(state.get("gct_base", "0"), 16) or DEFAULT_GCT
    same_version = state.get("slippi") == version and int(state.get("extra_base", "0"), 16) != 0

    if not (same_version and exe.exists() and (GEN / "guest_sources.cmake").exists()):
        step("[1/3] Translating the game with the Playback codes and building it (20 to 40 minutes the first time)")
        translate(dol, gct)
        configure_and_build(args.cmake, args.generator, 0, 0, ["melee_port_playback"], log)
        step("[2/3] Playing the replay headless to learn where the codes go")
        learned_gct, extra, listing = learn_addresses(exe, args.iso, replay, args.timeout)
        print("main code table at %08X, the replay's code list at %08X" % (learned_gct, extra))
        gct = learned_gct
    else:
        step("[1/3] The code addresses are known (build/playback_codes.txt); [2/3] skipped")
        extra = int(state["extra_base"], 16)
        listing = WORK / "gecko_list.bin"
        if not listing.exists():
            learned_gct, extra, listing = learn_addresses(exe, args.iso, replay, args.timeout)
            gct = learned_gct

    step("[3/3] Translating again with the replay's codes in it, and building the game and the player")
    translate(dol, gct, listing, extra)
    size = listing.stat().st_size
    configure_and_build(args.cmake, args.generator, extra, size, ["melee_port", "melee_port_playback"], log)
    STATE.write_text("gct_base=%08X\nextra_base=%08X\nextra_size=%d\nslippi=%s\nreplay=%s\n" % (gct, extra, size, version, replay))
    print("\nDone: %s" % exe)
    print("In the launcher's Replays page, Y plays a replay in it; the state log goes to StateLogs\\<replay name>\\.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
