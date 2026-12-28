#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Pictures of a mockup page at exact frames, without opening it: to look at a change, or beside a recording's frame.

    python tools/melee_mockup/shot.py <mockup folder> <out folder> name="30,down,10,a,60" ...
    python tools/melee_mockup/shot.py <mockup folder> <out folder> --viewer name="tour1,4,20" ...    scene, model, frame

Each picture starts from a fresh page and plays its steps: a number is that many frames, a word is a button (a b x y start
l r up down left right). --size 1280x960 for a sharper one. --js runs each value as the page's own script instead (a page
not made with kit.js). Needs playwright and its Chromium (pip install playwright; playwright install chromium).
"""
import argparse, base64, functools, http.server, json, os, sys, threading
p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
p.add_argument("folder"); p.add_argument("out"); p.add_argument("shots", nargs="+", metavar="name=steps")
p.add_argument("--size", default="640x480"); p.add_argument("--viewer", action="store_true"); p.add_argument("--js", action="store_true")
o = p.parse_args()
try: from playwright.sync_api import sync_playwright
except ImportError: sys.exit("shot.py needs playwright: pip install playwright, then playwright install chromium")


class Quiet(http.server.SimpleHTTPRequestHandler):
    def log_message(self, *a): pass


server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(Quiet, directory=o.folder))
threading.Thread(target=server.serve_forever, daemon=True).start()
w, h = map(int, o.size.split("x"))
os.makedirs(o.out, exist_ok=True)
bad = 0
with sync_playwright() as pw:
    b = pw.chromium.launch(args=["--use-gl=angle", "--use-angle=swiftshader", "--enable-unsafe-swiftshader"])
    for shot in o.shots:
        name, _, steps = shot.partition("=")
        page = b.new_page(viewport={"width": 1300, "height": 1000})
        errors = []
        page.on("pageerror", lambda e: errors.append(str(e)))
        page.goto("http://127.0.0.1:%d/%s" % (server.server_address[1], "viewer.html" if o.viewer else "index.html"))
        if o.js: page.wait_for_function("window.isReady===true"); play = steps
        else:
            page.evaluate("()=>{KIT.paused=true;return KIT.ready}")
            parts = [s.strip() for s in steps.split(",") if s.strip()]
            play = ("SHOW(%s,%s,%s)" % (json.dumps(parts[0]), json.dumps(parts[1]), parts[2]) if o.viewer else
                    "KIT.play(%s)" % ",".join(s if s.isdigit() else json.dumps(s) for s in parts))
        url = page.evaluate("()=>{const c=document.querySelector('canvas');c.width=%d;c.height=%d;%s;%sreturn c.toDataURL('image/png')}" % (w, h, play, "" if o.js else "KIT.redraw();"))
        with open(os.path.join(o.out, name + ".png"), "wb") as f: f.write(base64.b64decode(url.split(",")[1]))
        for e in errors: print(name + ": script error:", e); bad = 1
        page.close()
    b.close()
print("%d picture(s) in %s" % (len(o.shots), o.out))
sys.exit(bad)
