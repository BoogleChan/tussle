"""The mockup's own pictures: the preview list and the page title that letters.py composes from the disc's letters (PNGs
beside the recipe, never committed), and the "Lobby" plate label from the letters of Lottery and Rumble."""
import os
import numpy as np
from PIL import Image
HERE = os.path.dirname(os.path.abspath(__file__))


def extra(open_archive, add):
    out = {}
    for name in ("list", "title"):
        v = np.array(Image.open(os.path.join(HERE, name + ".png")).convert("L"))
        out[name] = add(np.dstack([v] * 4))
    out["lobby"] = add(np.array(Image.open(os.path.join(HERE, "lobby.png")).convert("RGBA")))
    return out
