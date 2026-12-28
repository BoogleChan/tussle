#!/usr/bin/env python3
"""Links a private copy of the Native engine's library with the draw recorder in it, from the last build.bat's
objects (build-sourceport, only read), and puts it in <out> with a copy of the program.

    python build_recorder.py <out folder>            # MinGW's gcc first on PATH

Then record.py plays replays with it. Nothing in release/ or build-sourceport/ is written."""
import os, re, shutil, subprocess, sys
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.abspath(os.path.join(HERE, "../../../../.."))
BUILD = os.path.join(ROOT, "build-sourceport"); REL = os.path.join(ROOT, "release", "slippi-crt-recomp")
out = os.path.abspath(sys.argv[1]); os.makedirs(out, exist_ok=True)
gcc = shutil.which("gcc") or sys.exit("gcc is not on PATH")
text = open(os.path.join(BUILD, "build.ninja"), encoding="utf-8").read()
unesc = lambda s: s.replace("$:", ":").replace("$ ", " ")
block = re.search(r"^build melee_game\.dll .*?: \S+ (.*?)(?: \|.*)?\n((?:  .*\n)+)", text, re.M)
objs = [unesc(o) for o in re.split(r"(?<!\$) ", block.group(1)) if o]
libs = unesc(re.search(r"^  LINK_LIBRARIES = (.*)$", block.group(2), re.M).group(1)).split()
entry = re.search(r"^build (CMakeFiles/melee_game\.dir/shim/mu_entry\.c\.obj): .*\n((?:  .*\n)+)", text, re.M)
var = lambda k: unesc(re.search(r"^  %s = (.*)$" % k, entry.group(2), re.M).group(1)).split()
flags = var("DEFINES") + var("INCLUDES") + var("FLAGS")
src = os.path.join(ROOT, "src", "sourceport", "game", "shim", "mu_entry.c")
SOUND_CALLS = ["-Wl,--wrap=" + f for f in ("HSD_AudioSFXStartParam", "HSD_AudioSFXKeyOff", "HSD_AudioSFXKeyOffTrack", "HSD_AudioSFXKeyOffAll", "HSD_AudioSFXSetPan",
    "HSD_AudioSFXSetVolumeEx", "HSD_AudioSFXSetPitchFid", "HSD_AudioPStreamStartChParam", "AXDriverStop", "HSD_SynthSFXUpdateAllVolume")]
run = lambda c: subprocess.run(c, cwd=BUILD, check=True)
ABI = ["-I" + os.environ["ABI"]] if os.environ.get("ABI") else []   # an older mu_host.h, when the source has moved on from the build
run([gcc, *ABI, *flags, "-Dmu_game_entry=mu_game_entry_real", "-c", src, "-o", out + "/entry.o"])
run([gcc, "-O2", "-w", "-mavx2", "-I" + HERE, *ABI, "-I" + os.path.join(ROOT, "src/port/runtime/abi"), "-c", HERE + "/gx_recorder.c", "-o", out + "/recorder.o"])
run([gcc, *flags, "-w", "-c", HERE + "/tag_trace.c", "-o", out + "/tags.o"])
objs = [o for o in objs if not o.endswith("shim/mu_entry.c.obj")] + [out + "/entry.o", out + "/recorder.o", out + "/tags.o"]
rsp = out + "/link.rsp"
open(rsp, "w").write("\n".join('"%s"' % o.replace("\\", "/") for o in objs) + "\n" + " ".join(libs) + "\n")
run([gcc, "-static-libgcc", "-static-libstdc++", "-Wl,--disable-dynamicbase", "-Wl,--disable-high-entropy-va", "-Wl,--image-base,0x82800000",
     "-Wl,--wrap=mu_trace_native_generator", "-Wl,--wrap=mu_trace_native_quake_request", *SOUND_CALLS, "-shared", "-o", out + "/melee_game.dll", "@" + rsp])
open(out + "/symbols.txt", "w").write(subprocess.run([shutil.which("nm"), "-n", out + "/melee_game.dll"], capture_output=True, text=True, check=True).stdout)   # who asked: effect_starts.py
run([shutil.which("strip"), out + "/melee_game.dll"])
for f in ("melee_port.exe", "dxcompiler.dll", "dxil.dll", "onnxruntime.dll", "melee_game.confn", "melee_game.snapexcl"):
    if os.path.exists(os.path.join(REL, f)): shutil.copy2(os.path.join(REL, f), out)
for d in ("Sys", "deltas"): shutil.copytree(os.path.join(REL, d), out + "/" + d, dirs_exist_ok=True)
print("recorder in", out, os.path.getsize(out + "/melee_game.dll"), "bytes")
