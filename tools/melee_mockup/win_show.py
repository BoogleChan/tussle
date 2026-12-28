"""The win on the room's select for a mockup: the numbers of the game's own (src/sourceport/game/include/mu_win_show.h, the one
place they are written) and its pictures, Success! and Failure (IfAll ScInfCnt). In a recipe's extra.py:

    import win_show                                    # tools/melee_mockup is on the path while pack.py runs
    out.update(win_show.extra(open_archive, add))      # KIT.pictures.win, .win0, .win1

and in the page <script src="../../tools/melee_mockup/win_show.js">, copied beside it like kit.js. After a change in the header,
pack the mockup again: the game and every mockup that shows a win then have it."""
import json, os, re

HEADER = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "src", "sourceport", "game", "include", "mu_win_show.h")


def numbers(path=HEADER):
    text = re.sub(r"/\*.*?\*/", "", open(path, encoding="utf-8").read(), flags=re.S)
    out = {}
    for name, value in re.findall(r"(?m)^#define MU_WIN_(\w+)[ \t]+(\S.*?)[ \t]*$", text):
        if name == "SHOW_H": continue
        value = re.sub(r"0[xX][0-9a-fA-F]+", lambda m: str(int(m[0], 16)), value)
        value = re.sub(r"(?<=[\d.])f\b", "", value).replace("{", "[").replace("}", "]")
        out[name] = json.loads(value)   # stops here at anything that isn't plain numbers
    return out


def extra(open_archive, add):
    a = open_archive("IfAll.usd")
    models, out = a.models_of("ScInfCnt_scene_models"), {"win": numbers()}
    for k, which in enumerate((2, 6)):
        pics = [a.imgs[t["im"]]["rgba"] for j in models[which] for d in j["d"] for t in d["tex"] if t["im"] >= 0]
        out["win%d" % k] = add(next(p for p in pics if p.shape[1] >= 300))
        out["win"].setdefault("SHAPE", []).append([int(v) for v in next(p for p in pics if p.shape[1] >= 300).shape[1::-1]])
    return out
