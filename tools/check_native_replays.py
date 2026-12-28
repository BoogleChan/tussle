"""Play Slippi replays on the Native engine (the Source Port) and check each one against its recording.

Each replay runs headless and unpaced:  melee_port.exe --engine native --replay <file> --headless --fast
The game hands every frame's result back to the host, which compares it bit for bit with what the
original game recorded (action, position, facing, percent, shield, stocks, animation frame) and logs a
"replay check:" summary; the program exits 0 when every compared frame matched and 3 when not. This
script runs that for each replay and writes the verdicts to <out>/summary.txt.

By default it checks the replays that have a state log in old-build/StateLogs (the logged matches the
Source Port must reproduce before it is relied on; docs/goals.md), taken from old-build/replays.

  python tools/check_native_replays.py --iso "D:/path/Melee.iso"
  python tools/check_native_replays.py --iso Melee.iso old-build/replays/Game_20261118T205233.slp
"""
import argparse
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]


def default_replays():
    logs = ROOT / "old-build" / "StateLogs"
    replays = ROOT / "old-build" / "replays"
    found = []
    if logs.is_dir():
        for folder in sorted(p for p in logs.iterdir() if p.is_dir()):
            slp = replays / (folder.name + ".slp")
            if slp.is_file():
                found.append(slp)
    return found


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("replays", nargs="*", type=Path, help="replays to check (default: the logged ones)")
    ap.add_argument("--iso", type=Path, required=True, help="the Melee NTSC 1.02 disc image")
    ap.add_argument("--exe", type=Path, default=ROOT / "build/port/Release/melee_port.exe")
    ap.add_argument("--out", type=Path, default=ROOT / "reports/native-replays")
    ap.add_argument("--timeout", type=float, default=900, help="seconds per replay")
    args = ap.parse_args()

    replays = args.replays or default_replays()
    if not replays:
        ap.error("no replays given and none found in old-build/StateLogs + old-build/replays")
    if not args.exe.is_file():
        ap.error(f"{args.exe} not found (build.bat builds it)")
    if not (args.exe.parent / "melee_game.dll").is_file():
        ap.error(f"melee_game.dll is not beside {args.exe}: the Native engine can't start")
    args.out.mkdir(parents=True, exist_ok=True)

    lines = []
    failures = 0
    for slp in replays:
        name = slp.stem
        work = (args.out / name).resolve()
        shutil.rmtree(work, ignore_errors=True)
        work.mkdir(parents=True)
        log_path = work / "native.log"
        command = [str(args.exe.resolve()), "--iso", str(args.iso.resolve()),
                   "--engine", "native", "--replay", str(slp.resolve()),
                   "--headless", "--fast", "--volume", "0",
                   "--card-dir", str(work / "card"), "--user-dir", str(work / "User"),
                   "--replay-dir", str(work / "replays"), "--log-file", str(log_path)]
        # Builds before 2026-12-18 (late, 28) looked only for SysPlayback with --replay, which only the
        # playback build has: point them at Sys, as the program now does by itself.
        if not (args.exe.parent / "SysPlayback").is_dir() and (args.exe.parent / "Sys").is_dir():
            command += ["--sys-dir", str((args.exe.parent / "Sys").resolve())]
        print(f"{name}: playing on Native...", flush=True)
        try:
            code = subprocess.run(command, cwd=args.exe.parent, timeout=args.timeout).returncode
        except subprocess.TimeoutExpired:
            code = None
        checks = []
        if log_path.is_file():
            checks = [l.strip() for l in log_path.read_text(encoding="utf-8", errors="replace").splitlines()
                      if "replay check:" in l]
        summary = next((c for c in reversed(checks) if "fighter-frames compared" in c), None)
        if code == 0 and summary:
            verdict = "SAME GAME"
        elif code == 3 and summary:
            verdict = "DIFFERENT GAME"
        elif code == 3:
            # The program also exits 3 when it stops on an error (host::die) before the check: say so.
            fatal = []
            if log_path.is_file():
                fatal = [l.strip() for l in log_path.read_text(encoding="utf-8", errors="replace").splitlines()
                         if l.startswith("FATAL") or "failed" in l]
            verdict = "DID NOT PLAY (stopped on an error" + (": " + fatal[-1] if fatal else "") + ")"
        elif code is None:
            verdict = f"TIMED OUT after {args.timeout:.0f} s"
        else:
            verdict = f"DID NOT FINISH (exit code {code})"
        if verdict != "SAME GAME":
            failures += 1
        lines.append(f"{name}: {verdict}")
        if summary:
            lines.append("  " + summary[summary.index("replay check:"):])
        firsts = [c for c in checks if "differs:" in c][:3]
        lines.extend("  " + c[c.index("replay check:"):] for c in firsts)
        lines.append(f"  log: {log_path}")
        print(f"{name}: {verdict}", flush=True)

    text = "\n".join(lines) + "\n"
    (args.out / "summary.txt").write_text(text, encoding="utf-8")
    print()
    print(text)
    print(f"{len(replays) - failures} of {len(replays)} replays played the same game. Summary: {args.out / 'summary.txt'}")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
