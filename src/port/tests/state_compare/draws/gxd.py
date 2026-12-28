"""Reads the files gx_draws.h writes (numpy)."""
import numpy as np
DRAW = np.dtype([("frame", "<i4"), ("order", "<u4"), ("pass", "<u4"), ("who", "<u4"), ("prim", "<u4"), ("count", "<u4"), ("direct", "<u4"), ("key", "<u4"),
    ("box", "<f4", 6), ("centre", "<f4", 3), ("proj", "<f4", 7), ("view", "<f4", 6), ("tex_count", "<u4"), ("tex", "<u4", 4), ("tex_size", "<u4", 4),
    ("tex_addr", "<u4", 4), ("tex_mode", "<u4", 4), ("uv", "<f4", (4, 2)), ("gen", "<u4"), ("stage", "<u4", (8, 4)), ("swap", "<u4", 4), ("color", "<u4", 4), ("konst", "<u4", 4), ("blend", "<u4"), ("zmode", "<u4"),
    ("alpha", "<u4"), ("fog", "<u4"), ("amb", "<u4", 2), ("mat", "<u4", 2), ("chan", "<u4", 4), ("light_mask", "<u4"), ("light_color", "<u4", 8),
    ("light_pos", "<f4", (8, 3)), ("light_att", "<f4", (8, 6)), ("vcolor", "<u4")])
def load(path): return np.fromfile(path, DRAW)
