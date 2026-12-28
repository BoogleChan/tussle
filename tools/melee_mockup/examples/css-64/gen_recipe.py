# makes recipe.json: every fighter in every costume, by the character select's own numbers (which are the pictures'), Popo and Nana apart
import json, os
O = {"Ca":"Nr Gy Re Wh Gr Bu","Dk":"Nr Bk Re Bu Gr","Fx":"Nr Or La Gr","Gw":"Nr","Kb":"Nr Ye Bu Re Gr Wh","Kp":"Nr Re Bu Bk","Lk":"Nr Re Bu Bk Wh","Lg":"Nr Wh Aq Pi","Mr":"Nr Ye Bk Bu Gr","Ms":"Nr Re Gr Bk Wh","Mt":"Nr Re Bu Gr","Ns":"Nr Ye Bu Gr","Pe":"Nr Ye Wh Bu Gr","Pk":"Nr Re Bu Gr","Pp":"Nr Gr Or Re","Pr":"Nr Re Bu Gr Ye","Ss":"Nr Pi Bk Gr La","Ys":"Nr Re Bu Ye Pi Aq","Zd":"Nr Re Bu Gr Wh","Fc":"Nr Re Bu Gr","Cl":"Nr Re Bu Wh Bk","Dr":"Nr Re Bu Gr Bk","Fe":"Nr Re Bu Gr Ye","Pc":"Nr Re Bu Gr","Gn":"Nr Re Bu Gr La","Nn":"Nr Ye Aq Wh"}
# the parts each shows from the start (fighter_model.cpp default_parts): others stay unseen
PARTS = {"Lk": [0, 1, 2], "Cl": [0, 1, 2], "Kb": [0], "Pp": [0, 1], "Nn": [0, 1], "Pk": [0, 1], "Ms": [0, 1], "Zd": [0, 1], "Fe": [0, 1], "Pe": [0, 1, 2, 4, 6], "Gw": [0, 2, 3]}
here = os.path.dirname(os.path.abspath(__file__))
f = {}
for c, (code, l) in enumerate(O.items()):
    for n, costume in enumerate(l.split()):
        parts = {str(p): 0 for p in PARTS.get(code, [0])}
        if code == "Pe" and n == 1: parts = {"0": 0, "2": 0, "4": 0, "5": 0}
        if code == "Pc" and n: parts[str(n)] = 0
        q = {"code": code, "costume": costume, "parts": parts}
        if n: q["of"] = str(c)
        else: q.update(match=["Wait1", "Wait"], results=["Win1", "Win2", "Win3", "Selected"])
        f["%d_%d" % (c, n) if n else str(c)] = q
css = {"file": "MnSlChr.usd", "table": "MnSelectChrDataTable", "camera": "0x0", "lights": ["0x4", "0x8"], "fog": "0xC", "at": {"back": "0x10", "hand": "0x20", "token": "0x30", "menu": "0x40", "ready": "0x50"}}
json.dump({"scenes": {"css": css}, "font": True, "characters": True, "fighters": f}, open(os.path.join(here, "recipe.json"), "w"), indent=1)
