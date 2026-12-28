"""The updater from end to end, on this computer (needs g++, windres and PowerShell).

    python run.py <scratch folder>

Builds files_test and three stand-in programs, packs releases the way make_release_zip.bat does (Compress-Archive, then
tools/make_update.py), serves them from 127.0.0.1 and lets the program update and restart itself.
"""
import http.server, os, re, shutil, subprocess, sys, threading, time
from pathlib import Path

HERE = Path(__file__).resolve().parent
PORT, TOOL = HERE.parents[1], HERE.parents[3] / "tools/make_update.py"
W = Path(sys.argv[1]).resolve()
SRC = [str(PORT / "runtime" / p) for p in ("online/update_files.cpp", "online/updater.cpp", "online/yg_http.cpp", "cosmetics/png_file.cpp")]
FLAGS = ["g++", "-std=c++17", "-O2", "-static", "-Wall", "-Wextra"]
fails = 0


def check(what, ok):
    global fails
    fails += not ok
    print(("ok    " if ok else "FAIL  ") + what)


def run(*a, **k):
    return subprocess.run([str(x) for x in a], check=True, **k)


class Site(http.server.BaseHTTPRequestHandler):
    folder, asked, damage = None, [], False

    def do_GET(self):
        name = self.path.rsplit("/", 1)[1]
        if self.path.startswith("/latest/"):   # GitHub answers with another address too
            self.send_response(302); self.send_header("Location", "/files/" + name); self.send_header("Content-Length", "0"); self.end_headers(); return
        p = Site.folder / name if Site.folder else None
        if not p or not p.exists():
            self.send_response(404); self.send_header("Content-Length", "0"); self.end_headers(); return
        data, m = p.read_bytes(), re.match(r"bytes=(\d+)-(\d+)$", self.headers.get("Range", ""))
        if m:
            data = data[int(m[1]):int(m[2]) + 1]; Site.asked.append(len(data))
            if Site.damage: data = bytes([data[0] ^ 1]) + data[1:]
        self.send_response(206 if m else 200); self.send_header("Content-Length", str(len(data))); self.end_headers(); self.wfile.write(data)

    def log_message(self, *a): pass


def build(n):
    d = W / f"b{n}"; d.mkdir(parents=True)
    (d / "v.rc").write_text(f"1 VERSIONINFO\nFILEVERSION 0,9,201,{n}\nPRODUCTVERSION 0,9,201,{n}\nBEGIN\nEND\n")
    run("windres", "v.rc", "v.o", cwd=d)
    run(*FLAGS, f"-DFAKE_BUILD={n}", HERE / "fake_program.cpp", *SRC, d / "v.o", "-o", d / "melee_port.exe", "-lwinhttp", "-lcrypt32")


def release(n):
    top = W / f"r{n}" / "slippi-crt-recomp"; (top / "Sys/GameFiles").mkdir(parents=True)
    shutil.copy(W / f"b{n}/melee_port.exe", top)
    (top / "big.dll").write_bytes(os.urandom(5 << 20) if n == 37 else (W / "r37/slippi-crt-recomp/big.dll").read_bytes())
    (top / "melee_game.dll").write_bytes((f"library {n} ".encode() * 300000) + os.urandom(3 << 20))
    (top / "Sys/GameFiles/a.txt").write_text("the same"); (top / f"Sys/only{n}.txt").write_text(f"{n}"); (top / "Sys/empty.txt").write_text("")
    run(sys.executable, TOOL, "list", top, stdout=subprocess.DEVNULL)
    run("powershell", "-NoProfile", "-Command", f"$env:TEMP='{W}'; Compress-Archive -Path '{top}' -DestinationPath '{top.parent}\\slippi-crt-recomp.zip'")
    run(sys.executable, TOOL, "release", top.parent / "slippi-crt-recomp.zip")


def install():
    d = W / "game folder"
    shutil.rmtree(d, ignore_errors=True); shutil.copytree(W / "r37/slippi-crt-recomp", d)
    (d / "settings.ini").write_text("mine")
    return d


def start(d, **env):
    log = d / "run.log"; log.unlink(missing_ok=True)
    subprocess.run([str(d / "melee_port.exe")], cwd=d, env={**os.environ, "UPDATES": f"http://127.0.0.1:{port}/latest/", **env})
    time.sleep(2.5)   # it may have started itself again
    return log.read_text() if log.exists() else ""


def same(d, n):
    r = W / f"r{n}/slippi-crt-recomp"
    want = {p.relative_to(r).as_posix(): p.read_bytes() for p in r.rglob("*") if p.is_file()}
    have = {p.relative_to(d).as_posix(): p.read_bytes() for p in d.rglob("*") if p.is_file() and p.relative_to(d).parts[0] not in ("update", "run.log", "settings.ini")}
    return want == have and (d / "settings.ini").read_text() == "mine"


shutil.rmtree(W, ignore_errors=True); W.mkdir(parents=True)
jobs = [threading.Thread(target=build, args=(n,)) for n in (37, 38, 39)]
for j in jobs: j.start()
run(*FLAGS, HERE / "files_test.cpp", *SRC[:1], SRC[3], "-o", W / "files_test.exe")
check("the file work", subprocess.run([str(W / "files_test.exe")], cwd=W).returncode == 0)
for j in jobs: j.join()
for n in (37, 38, 39): release(n)
server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Site); port = server.server_address[1]
threading.Thread(target=server.serve_forever, daemon=True).start()

d = install()
start(d); check("no release: nothing happens", same(d, 37))
Site.folder = W / "r37"; start(d); check("the same build: nothing is downloaded", same(d, 37) and not Site.asked)
Site.folder = W / "r38"; log = start(d); whole = (W / "r38/slippi-crt-recomp.zip").stat().st_size
check(f"a new build is downloaded, only what changed ({sum(Site.asked) >> 10} of {whole >> 10} KB)", "is ready" in log and same(d, 37) and sum(Site.asked) < whole - (5 << 20))
log = start(d); check("the next start puts it in and starts again as the new build", "[38] started" in log and same(d, 38))
start(d); check("the old files are gone after it ran", not (d / "update/old").exists() and same(d, 38))

d = install(); Site.asked.clear(); start(d, PIECES="2"); part = sum(Site.asked)
check("stopped in the middle: nothing changed", 0 < part and same(d, 37) and not (d / "update/ready.json").exists())
Site.asked.clear(); start(d); log = start(d); check("it goes on where it stopped", same(d, 38))

d = install(); Site.damage = True; log = start(d); start(d); check("damaged bytes are refused", "did not arrive" in log and same(d, 37)); Site.damage = False

d = install(); start(d)
for _ in range(3): log = start(d, CRASH="38")   # put in and started, started, taken back
check("a build that never opens the launcher is taken back", "goes back" in log and "[37] started" in log and same(d, 37))
start(d); start(d); check("and is not tried again", same(d, 37))
Site.folder = W / "r39"; start(d); start(d); check("the build after it is taken", same(d, 39))
print("ALL OK" if not fails else f"{fails} FAILED"); sys.exit(fails != 0)
