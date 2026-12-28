"""The colour a draw gives, worked out from its channels and TEV stages for made-up inputs: texture samples (the same for
the same texture on both sides), vertex colours and the amount of light. Two setups that give the same colours for every
input are the same picture. Rasterised colour: material x (ambient + light)."""
import numpy as np
N = 6
_rng = np.random.default_rng(5)
VERTEX = _rng.integers(0, 256, (N, 4)).astype(float); LIGHT = _rng.random((N, 3)); LIGHTA = _rng.random(N)
_tex = {}; _memo = {}
def sample(h):
    if h not in _tex: _tex[h] = np.random.default_rng(int(h)).integers(0, 256, (N, 4)).astype(float)
    return _tex[h]
def rgba(v): v = int(v); return np.array([v >> 24 & 255, v >> 16 & 255, v >> 8 & 255, v & 255], float)
def konst_c(k, K):
    if k < 8: return np.full(3, 255.0 * (8 - k) / 8)
    if 12 <= k < 16: return K[k - 12][:3]
    if k >= 16: return np.full(3, K[(k - 16) & 3][(k - 16) >> 2])
    return np.zeros(3)
def konst_a(k, K):
    if k < 8: return 255.0 * (8 - k) / 8
    return K[(k - 16) & 3][(k - 16) >> 2] if k >= 16 else 0.0
def raster(d):
    out = []
    for i in (0, 1):
        c, a = int(d["chan"][i]), int(d["chan"][2 + i]); M, A = rgba(d["mat"][i]), rgba(d["amb"][i])
        r = np.zeros((N, 4))
        m = VERTEX if c & 1 else M[None]
        amb = VERTEX if c >> 6 & 1 else A[None]
        r[:, :3] = m[:, :3] * (np.minimum(1, amb[:, :3] / 255 + LIGHT * bool(c & 0x783C)) if c >> 1 & 1 else 1)
        m = VERTEX if a & 1 else M[None]
        amb = VERTEX if a >> 6 & 1 else A[None]
        r[:, 3] = m[:, 3] * (np.minimum(1, amb[:, 3] / 255 + LIGHTA * bool(a & 0x783C)) if a >> 1 & 1 else 1)
        out.append(r)
    return out
def colour(d):
    n = int(d["gen"] >> 10 & 15) + 1
    if n > 8: return None
    key = b"".join(np.asarray(d[k]).tobytes() for k in ("gen", "stage", "swap", "color", "konst", "tex", "chan", "mat", "amb"))
    if key in _memo: return _memo[key]
    signed = lambda v: v
    reg = [np.repeat(rgba(d["color"][i])[None], N, 0) for i in range(4)]
    K = [rgba(v) for v in d["konst"]]; ras = raster(d)
    for s in range(n):
        ce, ae, o, ks = (int(v) for v in d["stage"][s])
        t = sample(int(d["tex"][o & 3])) if o >> 6 & 1 else np.full((N, 4), 255.0)
        rc = o >> 7 & 7; r = ras[rc] if rc < 2 else np.zeros((N, 4))
        def swap(v, w):
            q = int(d["swap"][w]); return v[:, [q & 3, q >> 2 & 3, q >> 4 & 3, q >> 6 & 3]] if q else v
        t = swap(t, ae >> 2 & 3); r = swap(r, ae & 3)
        kc, ka = konst_c(ks & 31, K), konst_a(ks >> 5 & 31, K)
        C = [reg[0][:, :3], reg[0][:, 3:], reg[1][:, :3], reg[1][:, 3:], reg[2][:, :3], reg[2][:, 3:], reg[3][:, :3], reg[3][:, 3:],
             t[:, :3], t[:, 3:], r[:, :3], r[:, 3:], np.full((N, 3), 255.0), np.full((N, 3), 127.5), np.repeat(kc[None], N, 0), np.zeros((N, 3))]
        Al = [reg[0][:, 3], reg[1][:, 3], reg[2][:, 3], reg[3][:, 3], t[:, 3], r[:, 3], np.full(N, ka), np.zeros(N)]
        def op(e, a, b, c, dd):
            bias, sub, clamp, scale = e >> 16 & 3, e >> 18 & 1, e >> 19 & 1, e >> 20 & 3
            if bias == 3: v = dd + np.where((a == b) if sub else (a > b), c, 0)   # (a comparison, channel by channel)
            else:
                m = a + (b - a) * c / 255
                v = (dd + (-m if sub else m) + (0, 127.5, -127.5)[bias]) * (1, 2, 4, 0.5)[scale]
            return np.clip(v, 0, 255) if clamp else np.clip(v, -1024, 1023)
        full = lambda v: np.broadcast_to(v, (N, 3))
        vc = op(ce, *(full(C[ce >> k & 15]) for k in (12, 8, 4, 0)))
        va = op(ae, *(Al[ae >> k & 7] for k in (13, 10, 7, 4)))
        reg[ce >> 22 & 3] = np.concatenate([vc, reg[ce >> 22 & 3][:, 3:]], 1)
        q = reg[ae >> 22 & 3].copy(); q[:, 3] = va; reg[ae >> 22 & 3] = q
    out = np.clip(reg[0], 0, 255)
    _memo[key] = out
    return out
